//! One account's drive as a FUSE filesystem. The kernel's requests come on fuser's threads; the
//! drive's calls run on AirLink's runtime (`block_on` from those threads, which aren't its own).
//! The node table is behind one mutex that is never held across a call to the drive.

use std::collections::HashMap;
use std::ffi::OsStr;
use std::fs::{File, OpenOptions};
use std::os::unix::fs::FileExt;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use airlink_cloud::{Cloud, Entry, Progress};
use anyhow::{Context, Result, anyhow};
use fuser::{
    Config, Errno, FileAttr, FileHandle, FileType, Filesystem, FopenFlags, Generation, INodeNo,
    LockOwner, MountOption, OpenAccMode, OpenFlags, RenameFlags, ReplyAttr, ReplyCreate, ReplyData,
    ReplyDirectory, ReplyEmpty, ReplyEntry, ReplyOpen, ReplyStatfs, ReplyWrite, Request, TimeOrNow,
    WriteFlags,
};

/// How long a folder's listing (and what the kernel caches of names and sizes) is taken as it is.
const FRESH: Duration = Duration::from_secs(20);
const TTL: Duration = Duration::from_secs(5);
const ROOT: u64 = 1;

pub(crate) fn mount(
    cloud: Arc<Cloud>,
    rt: tokio::runtime::Handle,
    account: &str,
    path: &Path,
    label: &str,
) -> Result<fuser::BackgroundSession> {
    let cache = cache_dir()?.join(sanitize(account));
    let _ = std::fs::remove_dir_all(&cache);
    std::fs::create_dir_all(&cache)?;
    let previews = crate::thumbs::Previews::new(cloud.clone(), rt.clone(), account);
    let drive = Drive {
        cloud,
        rt,
        account: account.to_owned(),
        cache,
        uid: unsafe { libc::getuid() },
        gid: unsafe { libc::getgid() },
        next_fh: AtomicU64::new(1),
        inner: Mutex::new(Inner::new()),
        quota: Mutex::new(None),
        mounted_at: SystemTime::now(),
        root: path.to_owned(),
        previews,
    };
    let mut config = Config::default();
    config.mount_options = vec![
        MountOption::FSName(format!("airlink:{label}")),
        MountOption::Subtype("airlink".into()),
        MountOption::NoDev,
        MountOption::NoSuid,
        MountOption::NoExec,
    ];
    // (a file being fetched doesn't hold up browsing the rest)
    config.n_threads = Some(4);
    fuser::spawn_mount(drive, path, &config)
        .with_context(|| format!("{} bağlanamadı", path.display()))
}

fn cache_dir() -> Result<PathBuf> {
    let base = std::env::var_os("XDG_CACHE_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".cache")))
        .ok_or_else(|| anyhow!("no cache folder"))?;
    Ok(base.join("airlink").join("drives"))
}

fn sanitize(s: &str) -> String {
    s.chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '-' || c == '.' {
                c
            } else {
                '_'
            }
        })
        .collect()
}

struct Node {
    parent: u64,
    name: String,            // as the file manager sees it (unique in its folder)
    entry: Entry,            // the drive's (an id "" for a new file not sent yet)
    listed: Option<Instant>, // a folder's: when its children were last fetched
    children: Vec<u64>,
}

struct Open {
    ino: u64,
    local: PathBuf, // the copy here, named as the file (an upload takes the name from it)
    file: File,
    dirty: bool,
    /// Read only: the parts of the drive's file read so far, fetched as they are read (into a
    /// sparse file); None: the whole file is here (opened to write, or a Google document).
    parts: Option<Parts>,
}

/// What a file opened to read holds of the drive's file.
struct Parts {
    entry: Entry,
    have: Vec<(u64, u64)>, // fetched ranges, sorted, not touching
    last_end: u64,         // where the last read ended: one starting there reads on
    chunk: u64,            // how much the next fetch takes (grows while reads go on in order)
}

const FIRST_CHUNK: u64 = 256 << 10;
const MAX_CHUNK: u64 = 16 << 20;

impl Parts {
    /// The ranges of `from..to` not fetched yet.
    fn missing(&self, from: u64, to: u64) -> Vec<(u64, u64)> {
        let mut out = Vec::new();
        let mut at = from;
        for &(a, b) in &self.have {
            if b <= at {
                continue;
            }
            if a >= to {
                break;
            }
            if a > at {
                out.push((at, a.min(to)));
            }
            at = at.max(b);
            if at >= to {
                break;
            }
        }
        if at < to {
            out.push((at, to));
        }
        out
    }

    fn add(&mut self, from: u64, to: u64) {
        self.have.push((from, to));
        self.have.sort_unstable();
        let mut merged: Vec<(u64, u64)> = Vec::with_capacity(self.have.len());
        for &(a, b) in &self.have {
            match merged.last_mut() {
                Some(last) if a <= last.1 => last.1 = last.1.max(b),
                _ => merged.push((a, b)),
            }
        }
        self.have = merged;
    }
}

struct Inner {
    nodes: HashMap<u64, Node>,
    next_ino: u64,
    open: HashMap<u64, Open>,
}

impl Inner {
    fn new() -> Inner {
        let root = Node {
            parent: ROOT,
            name: String::new(),
            entry: Entry {
                folder: true,
                ..Default::default()
            },
            listed: None,
            children: Vec::new(),
        };
        Inner {
            nodes: HashMap::from([(ROOT, root)]),
            next_ino: ROOT + 1,
            open: HashMap::new(),
        }
    }

    fn child(&self, parent: u64, name: &str) -> Option<u64> {
        self.nodes
            .get(&parent)?
            .children
            .iter()
            .copied()
            .find(|c| self.nodes.get(c).is_some_and(|n| n.name == name))
    }

    fn add(&mut self, parent: u64, name: String, entry: Entry) -> u64 {
        let ino = self.next_ino;
        self.next_ino += 1;
        self.nodes.insert(
            ino,
            Node {
                parent,
                name,
                entry,
                listed: None,
                children: Vec::new(),
            },
        );
        if let Some(p) = self.nodes.get_mut(&parent) {
            p.children.push(ino);
        }
        ino
    }

    fn remove(&mut self, ino: u64) {
        if let Some(node) = self.nodes.remove(&ino) {
            if let Some(p) = self.nodes.get_mut(&node.parent) {
                p.children.retain(|c| *c != ino);
            }
            for c in node.children {
                self.remove(c);
            }
        }
    }

    /// A fresh listing of `parent`: entries kept by id keep their inode (open files, the kernel's
    /// cache); names repeated in a folder (Google Drive allows them) get " (2)" and on; a "/" in a
    /// name (Google Drive's too) shows as "∕".
    fn set_listing(&mut self, parent: u64, entries: Vec<Entry>) {
        let old: Vec<u64> = self
            .nodes
            .get(&parent)
            .map(|n| n.children.clone())
            .unwrap_or_default();
        let mut by_id: HashMap<String, u64> = HashMap::new();
        let mut keep_unsent = Vec::new();
        for c in &old {
            if let Some(n) = self.nodes.get(c) {
                if n.entry.id.is_empty() {
                    keep_unsent.push(*c); // created here, not uploaded yet
                } else {
                    by_id.insert(n.entry.id.clone(), *c);
                }
            }
        }
        let mut taken: HashMap<String, u32> = HashMap::new();
        let mut children = Vec::new();
        // (Google's items with no file form, a shortcut say, have nothing to open)
        for entry in entries.into_iter().filter(|e| e.folder || e.downloadable()) {
            let base = entry.name.replace('/', "∕");
            let count = taken.entry(base.clone()).or_insert(0);
            *count += 1;
            let name = if *count == 1 {
                base
            } else {
                numbered(&base, *count)
            };
            if let Some(ino) = by_id.remove(&entry.id) {
                if let Some(n) = self.nodes.get_mut(&ino) {
                    n.name = name;
                    n.entry = entry;
                }
                children.push(ino);
            } else {
                let ino = self.next_ino;
                self.next_ino += 1;
                self.nodes.insert(
                    ino,
                    Node {
                        parent,
                        name,
                        entry,
                        listed: None,
                        children: Vec::new(),
                    },
                );
                children.push(ino);
            }
        }
        children.extend(keep_unsent);
        let open: Vec<u64> = self.open.values().map(|o| o.ino).collect();
        for (_, gone) in by_id {
            if !open.contains(&gone) {
                self.remove(gone);
            }
        }
        if let Some(p) = self.nodes.get_mut(&parent) {
            p.children = children;
            p.listed = Some(Instant::now());
        }
    }
}

fn numbered(name: &str, n: u32) -> String {
    match name.rfind('.') {
        Some(dot) if dot > 0 => format!("{} ({n}){}", &name[..dot], &name[dot..]),
        _ => format!("{name} ({n})"),
    }
}

struct Drive {
    cloud: Arc<Cloud>,
    rt: tokio::runtime::Handle,
    account: String,
    cache: PathBuf,
    uid: u32,
    gid: u32,
    next_fh: AtomicU64,
    inner: Mutex<Inner>,
    quota: Mutex<Option<(Instant, airlink_cloud::Quota)>>,
    mounted_at: SystemTime,
    root: PathBuf, // where it is mounted
    previews: Arc<crate::thumbs::Previews>,
}

fn eio(e: anyhow::Error) -> Errno {
    tracing::warn!("cloud drive: {e:#}");
    Errno::EIO
}

impl Drive {
    fn attr(&self, ino: u64, node: &Node, size_override: Option<u64>) -> FileAttr {
        let e = &node.entry;
        // (the root and the like have no time: when it was mounted)
        let time = parse_time(&e.modified).unwrap_or(self.mounted_at);
        let size = size_override.unwrap_or(e.size);
        FileAttr {
            ino: INodeNo(ino),
            size,
            blocks: size.div_ceil(512),
            atime: time,
            mtime: time,
            ctime: time,
            crtime: time,
            kind: if e.folder {
                FileType::Directory
            } else {
                FileType::RegularFile
            },
            perm: if e.folder { 0o755 } else { 0o644 },
            nlink: if e.folder { 2 } else { 1 },
            uid: self.uid,
            gid: self.gid,
            rdev: 0,
            blksize: 4096,
            flags: 0,
        }
    }

    /// The node's attributes, with the size of its open, changed copy where there is one.
    fn attr_of(&self, ino: u64) -> Option<FileAttr> {
        let inner = self.inner.lock().unwrap();
        let node = inner.nodes.get(&ino)?;
        let local = inner
            .open
            .values()
            .find(|o| o.ino == ino && o.dirty)
            .and_then(|o| o.file.metadata().ok())
            .map(|m| m.len());
        Some(self.attr(ino, node, local))
    }

    /// Fetches a folder's listing unless a fresh one is at hand.
    fn ensure_listed(&self, folder: u64) -> Result<(), Errno> {
        let id = {
            let inner = self.inner.lock().unwrap();
            let node = inner.nodes.get(&folder).ok_or(Errno::ENOENT)?;
            if !node.entry.folder {
                return Err(Errno::ENOTDIR);
            }
            if node.listed.is_some_and(|t| t.elapsed() < FRESH) {
                return Ok(());
            }
            node.entry.id.clone()
        };
        let entries = self
            .rt
            .block_on(self.cloud.list(&self.account, &id))
            .map_err(eio)?;
        let wanted = {
            let mut inner = self.inner.lock().unwrap();
            inner.set_listing(folder, entries);
            let base = self.path_of(&inner, folder);
            let children = inner
                .nodes
                .get(&folder)
                .map(|n| n.children.clone())
                .unwrap_or_default();
            children
                .iter()
                .filter_map(|c| inner.nodes.get(c))
                .filter(|n| !n.entry.folder && crate::thumbs::previewable(&n.name))
                .map(|n| crate::thumbs::Wanted {
                    path: base.join(&n.name),
                    entry: n.entry.clone(),
                    mtime: self.mtime_secs(&n.entry),
                })
                .collect::<Vec<_>>()
        };
        // The drive's own pictures of its pictures and videos, for the file manager's previews.
        self.previews.request(wanted);
        Ok(())
    }

    /// A node's path here (the mount point and the names down to it).
    fn path_of(&self, inner: &Inner, mut ino: u64) -> PathBuf {
        let mut names = Vec::new();
        while ino != ROOT {
            let Some(n) = inner.nodes.get(&ino) else {
                break;
            };
            names.push(n.name.clone());
            ino = n.parent;
        }
        let mut path = self.root.clone();
        for name in names.iter().rev() {
            path.push(name);
        }
        path
    }

    /// The time stat(2) shows for an entry, in seconds (a preview is stamped with it).
    fn mtime_secs(&self, e: &Entry) -> u64 {
        parse_time(&e.modified)
            .unwrap_or(self.mounted_at)
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0)
    }

    fn stale(&self, folder: u64) {
        if let Some(n) = self.inner.lock().unwrap().nodes.get_mut(&folder) {
            n.listed = None;
        }
    }

    fn folder_id(&self, ino: u64) -> Result<String, Errno> {
        let inner = self.inner.lock().unwrap();
        let n = inner.nodes.get(&ino).ok_or(Errno::ENOENT)?;
        if !n.entry.folder {
            return Err(Errno::ENOTDIR);
        }
        Ok(n.entry.id.clone())
    }

    /// A new open file's cached copy: `cache/<fh>/<name>`.
    fn local_path(&self, fh: u64, name: &str) -> Result<PathBuf, Errno> {
        let dir = self.cache.join(fh.to_string());
        std::fs::create_dir_all(&dir).map_err(|e| eio(e.into()))?;
        Ok(dir.join(name.replace('∕', "_")))
    }

    /// Sends an open file's changed copy to the drive. An existing file is replaced without a
    /// moment where it's missing: the new one goes up first (under another name, as the drive
    /// keeps names), then the old one goes to the recycle bin and the new one takes its name.
    fn upload(&self, fh: u64) -> Result<(), Errno> {
        let (ino, local) = {
            let mut inner = self.inner.lock().unwrap();
            let Some(open) = inner.open.get_mut(&fh) else {
                return Ok(());
            };
            if !open.dirty {
                return Ok(());
            }
            let _ = open.file.sync_all();
            (open.ino, open.local.clone())
        };
        let (parent, old, name) = {
            let inner = self.inner.lock().unwrap();
            let node = inner.nodes.get(&ino).ok_or(Errno::ENOENT)?;
            (node.parent, node.entry.clone(), node.entry.name.clone())
        };
        let folder = self.folder_id(parent)?;
        let quiet: Progress = Arc::new(|_, _| {});
        let mut new = self
            .rt
            .block_on(self.cloud.upload(&self.account, &folder, &local, quiet))
            .map_err(eio)?;
        if !old.id.is_empty() && old.id != new.id {
            self.rt
                .block_on(self.cloud.delete(&self.account, &old.id))
                .map_err(eio)?;
        }
        if new.name != name && !name.is_empty() {
            new = self
                .rt
                .block_on(self.cloud.rename(&self.account, &new.id, &name))
                .map_err(eio)?;
        }
        {
            let mut inner = self.inner.lock().unwrap();
            if let Some(n) = inner.nodes.get_mut(&ino) {
                n.entry = new;
            }
            if let Some(open) = inner.open.get_mut(&fh) {
                open.dirty = false; // (only once it is up: a failed one is tried again as it closes)
            }
        }
        self.stale(parent);
        Ok(())
    }

    /// The drive's whole file at `local` (opened to change it, or a Google document, which is
    /// only exported whole).
    fn fetch_whole(&self, entry: &Entry, local: &Path) -> Result<(), Errno> {
        let dir = local.parent().unwrap().join("fetch");
        std::fs::create_dir_all(&dir).map_err(|e| eio(e.into()))?;
        let quiet: Progress = Arc::new(|_, _| {});
        let got = self
            .rt
            .block_on(self.cloud.download(&self.account, entry, &dir, quiet));
        let moved = got
            .map_err(eio)
            .and_then(|got| std::fs::rename(&got, local).map_err(|e| eio(e.into())));
        let _ = std::fs::remove_dir_all(&dir);
        moved
    }

    /// Opens a file. Reading, nothing is fetched yet: each read fetches only what it reads.
    /// Writing, the whole file is fetched into the handle's own copy (or none: truncated, or new),
    /// sent up as it closes.
    fn open_file(&self, ino: u64, truncate: bool, write: bool) -> Result<u64, Errno> {
        let entry = {
            let inner = self.inner.lock().unwrap();
            let n = inner.nodes.get(&ino).ok_or(Errno::ENOENT)?;
            if n.entry.folder {
                return Err(Errno::EISDIR);
            }
            n.entry.clone()
        };
        let fh = self.next_fh.fetch_add(1, Ordering::Relaxed);
        let unsent = entry.id.is_empty();
        let local = self.local_path(fh, &entry.name)?;
        let ranged = !write && !truncate && !unsent && entry.kind.is_empty();
        if !ranged && !truncate && !unsent {
            self.fetch_whole(&entry, &local)?;
        }
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(truncate)
            .open(&local)
            .map_err(|e| eio(e.into()))?;
        let parts = ranged.then(|| Parts {
            entry,
            have: Vec::new(),
            last_end: 0,
            chunk: FIRST_CHUNK,
        });
        self.inner.lock().unwrap().open.insert(
            fh,
            Open {
                ino,
                local,
                file,
                dirty: truncate || unsent,
                parts,
            },
        );
        Ok(fh)
    }

    /// For a file opened to read: fetches the parts of `offset..offset + size` it doesn't hold
    /// yet. Reads going on in order fetch more at a time (up to 16 MiB); a jump starts small again.
    fn fill(&self, fh: u64, offset: u64, size: u64) -> Result<(), Errno> {
        let (entry, file, wanted) = {
            let mut inner = self.inner.lock().unwrap();
            let open = inner.open.get_mut(&fh).ok_or(Errno::EBADF)?;
            let Some(parts) = open.parts.as_mut() else {
                return Ok(());
            };
            let end = (offset + size).min(parts.entry.size);
            if offset >= end {
                return Ok(());
            }
            parts.chunk = if offset == parts.last_end && offset > 0 {
                (parts.chunk * 2).min(MAX_CHUNK)
            } else {
                FIRST_CHUNK
            };
            parts.last_end = end;
            let chunk = parts.chunk;
            let total = parts.entry.size;
            let wanted: Vec<(u64, u64)> = parts
                .missing(offset, end)
                .into_iter()
                .map(|(a, b)| (a, b.max((a + chunk).min(total))))
                .collect();
            if wanted.is_empty() {
                return Ok(());
            }
            (
                parts.entry.clone(),
                open.file.try_clone().map_err(|e| eio(e.into()))?,
                wanted,
            )
        };
        for (a, b) in wanted {
            let bytes = self
                .rt
                .block_on(self.cloud.read_range(&self.account, &entry, a, b - a))
                .map_err(eio)?;
            file.write_all_at(&bytes, a).map_err(|e| eio(e.into()))?;
            let got = a + bytes.len() as u64;
            if let Some(parts) = self
                .inner
                .lock()
                .unwrap()
                .open
                .get_mut(&fh)
                .and_then(|o| o.parts.as_mut())
            {
                parts.add(a, got);
            }
            if got < b {
                break; // (the file ended sooner than listed)
            }
        }
        Ok(())
    }

    fn close(&self, fh: u64) {
        let Some(open) = self.inner.lock().unwrap().open.remove(&fh) else {
            return;
        };
        if open.dirty {
            // It couldn't be sent: the copy stays, so the change isn't lost.
            tracing::warn!(
                "cloud drive: a changed file wasn't sent; kept at {}",
                open.local.display()
            );
            return;
        }
        // (what was read goes as the file closes: nothing of the drive stays on this disk)
        if let Some(dir) = open.local.parent() {
            let _ = std::fs::remove_dir_all(dir);
        }
    }

    fn lookup_child(&self, parent: u64, name: &OsStr) -> Result<u64, Errno> {
        let name = name.to_str().ok_or(Errno::ENOENT)?;
        self.ensure_listed(parent)?;
        self.inner
            .lock()
            .unwrap()
            .child(parent, name)
            .ok_or(Errno::ENOENT)
    }
}

impl Filesystem for Drive {
    fn lookup(&self, _req: &Request, parent: INodeNo, name: &OsStr, reply: ReplyEntry) {
        match self
            .lookup_child(parent.0, name)
            .and_then(|ino| self.attr_of(ino).ok_or(Errno::ENOENT))
        {
            Ok(attr) => reply.entry(&TTL, &attr, Generation(0)),
            Err(e) => reply.error(e),
        }
    }

    fn getattr(&self, _req: &Request, ino: INodeNo, _fh: Option<FileHandle>, reply: ReplyAttr) {
        match self.attr_of(ino.0) {
            Some(attr) => reply.attr(&TTL, &attr),
            None => reply.error(Errno::ENOENT),
        }
    }

    fn setattr(
        &self,
        _req: &Request,
        ino: INodeNo,
        _mode: Option<u32>,
        _uid: Option<u32>,
        _gid: Option<u32>,
        size: Option<u64>,
        _atime: Option<TimeOrNow>,
        _mtime: Option<TimeOrNow>,
        _ctime: Option<SystemTime>,
        fh: Option<FileHandle>,
        _crtime: Option<SystemTime>,
        _chgtime: Option<SystemTime>,
        _bkuptime: Option<SystemTime>,
        _flags: Option<fuser::BsdFileFlags>,
        _kill_suid_gid: bool,
        reply: ReplyAttr,
    ) {
        if let Some(size) = size {
            // Through an open handle, or (truncate(2) by path) a handle of its own, sent as it closes.
            let (fh, own) = match fh {
                Some(f) => (f.0, false),
                None => match self.open_file(ino.0, size == 0, true) {
                    Ok(f) => (f, true),
                    Err(e) => return reply.error(e),
                },
            };
            let done = {
                let mut inner = self.inner.lock().unwrap();
                match inner.open.get_mut(&fh) {
                    Some(o) => {
                        o.dirty = true;
                        o.file.set_len(size).map_err(|e| eio(e.into()))
                    }
                    None => Err(Errno::EBADF),
                }
            };
            if own {
                let sent = self.upload(fh);
                self.close(fh);
                if let Err(e) = sent {
                    return reply.error(e);
                }
            }
            if let Err(e) = done {
                return reply.error(e);
            }
        }
        // (times and modes: the drive keeps its own)
        match self.attr_of(ino.0) {
            Some(attr) => reply.attr(&TTL, &attr),
            None => reply.error(Errno::ENOENT),
        }
    }

    fn mkdir(
        &self,
        _req: &Request,
        parent: INodeNo,
        name: &OsStr,
        _mode: u32,
        _umask: u32,
        _owner: fuser::Owner,
        reply: ReplyEntry,
    ) {
        let Some(name) = name.to_str() else {
            return reply.error(Errno::EINVAL);
        };
        let folder = match self.folder_id(parent.0) {
            Ok(f) => f,
            Err(e) => return reply.error(e),
        };
        match self
            .rt
            .block_on(self.cloud.create_folder(&self.account, &folder, name))
        {
            Ok(entry) => {
                let ino = {
                    let mut inner = self.inner.lock().unwrap();
                    let ino = inner.add(parent.0, name.to_owned(), entry);
                    if let Some(n) = inner.nodes.get_mut(&ino) {
                        n.listed = Some(Instant::now()); // (new and empty)
                    }
                    ino
                };
                match self.attr_of(ino) {
                    Some(attr) => reply.entry(&TTL, &attr, Generation(0)),
                    None => reply.error(Errno::EIO),
                }
            }
            Err(e) => reply.error(eio(e)),
        }
    }

    fn unlink(&self, _req: &Request, parent: INodeNo, name: &OsStr, reply: ReplyEmpty) {
        self.remove_entry(parent.0, name, false, reply);
    }

    fn rmdir(&self, _req: &Request, parent: INodeNo, name: &OsStr, reply: ReplyEmpty) {
        self.remove_entry(parent.0, name, true, reply);
    }

    fn rename(
        &self,
        _req: &Request,
        parent: INodeNo,
        name: &OsStr,
        newparent: INodeNo,
        newname: &OsStr,
        _flags: RenameFlags,
        _owner: Option<fuser::Owner>,
        reply: ReplyEmpty,
    ) {
        // Moving to another folder: the file manager copies and deletes instead.
        if parent != newparent {
            return reply.error(Errno::EXDEV);
        }
        let Some(new) = newname.to_str() else {
            return reply.error(Errno::EINVAL);
        };
        let ino = match self.lookup_child(parent.0, name) {
            Ok(i) => i,
            Err(e) => return reply.error(e),
        };
        // A file already under the new name goes first (rename(2) replaces it).
        if let Some(old) = self
            .inner
            .lock()
            .unwrap()
            .child(parent.0, new)
            .filter(|o| *o != ino)
        {
            let id = self
                .inner
                .lock()
                .unwrap()
                .nodes
                .get(&old)
                .map(|n| n.entry.id.clone())
                .unwrap_or_default();
            if !id.is_empty()
                && let Err(e) = self.rt.block_on(self.cloud.delete(&self.account, &id))
            {
                return reply.error(eio(e));
            }
            self.inner.lock().unwrap().remove(old);
        }
        let id = self
            .inner
            .lock()
            .unwrap()
            .nodes
            .get(&ino)
            .map(|n| n.entry.id.clone())
            .unwrap_or_default();
        if id.is_empty() {
            // (not sent yet: it goes up under the new name)
            if let Some(n) = self.inner.lock().unwrap().nodes.get_mut(&ino) {
                n.name = new.to_owned();
                n.entry.name = new.to_owned();
            }
            return reply.ok();
        }
        match self.rt.block_on(self.cloud.rename(&self.account, &id, new)) {
            Ok(entry) => {
                if let Some(n) = self.inner.lock().unwrap().nodes.get_mut(&ino) {
                    n.name = new.to_owned();
                    n.entry = entry;
                }
                self.stale(parent.0);
                reply.ok();
            }
            Err(e) => reply.error(eio(e)),
        }
    }

    fn open(
        &self,
        req: &Request,
        ino: INodeNo,
        flags: OpenFlags,
        _kill_suid_gid: bool,
        reply: ReplyOpen,
    ) {
        // Previews and search indexes would fetch every file the user only looks at.
        if flags.acc_mode() == OpenAccMode::O_RDONLY && background_reader(req.pid()) {
            // (the drive's own picture of it, if it's on its way, goes into the cache first: the
            // file manager finds it there)
            let path = {
                let inner = self.inner.lock().unwrap();
                self.path_of(&inner, ino.0)
            };
            self.previews.wait(&path);
            return reply.error(Errno::EACCES);
        }
        let truncate = flags.0 & libc::O_TRUNC != 0 && flags.acc_mode() != OpenAccMode::O_RDONLY;
        let kind = self
            .inner
            .lock()
            .unwrap()
            .nodes
            .get(&ino.0)
            .map(|n| n.entry.kind.clone())
            .unwrap_or_default();
        match self.open_file(ino.0, truncate, flags.acc_mode() != OpenAccMode::O_RDONLY) {
            // Google's own documents: their exported size isn't the listed one.
            Ok(fh) => reply.opened(
                FileHandle(fh),
                if kind.is_empty() {
                    FopenFlags::empty()
                } else {
                    FopenFlags::FOPEN_DIRECT_IO
                },
            ),
            Err(e) => reply.error(e),
        }
    }

    fn read(
        &self,
        _req: &Request,
        _ino: INodeNo,
        fh: FileHandle,
        offset: u64,
        size: u32,
        _flags: OpenFlags,
        _lock_owner: Option<LockOwner>,
        reply: ReplyData,
    ) {
        if let Err(e) = self.fill(fh.0, offset, size as u64) {
            return reply.error(e);
        }
        let inner = self.inner.lock().unwrap();
        let Some(open) = inner.open.get(&fh.0) else {
            return reply.error(Errno::EBADF);
        };
        // (a file read in parts: no further than the drive's file goes)
        let size = match &open.parts {
            Some(p) => (size as u64).min(p.entry.size.saturating_sub(offset)) as u32,
            None => size,
        };
        let mut buf = vec![0u8; size as usize];
        let mut got = 0;
        while got < buf.len() {
            match open.file.read_at(&mut buf[got..], offset + got as u64) {
                Ok(0) => break,
                Ok(n) => got += n,
                Err(e) => return reply.error(eio(e.into())),
            }
        }
        reply.data(&buf[..got]);
    }

    fn write(
        &self,
        _req: &Request,
        _ino: INodeNo,
        fh: FileHandle,
        offset: u64,
        data: &[u8],
        _write_flags: WriteFlags,
        _flags: OpenFlags,
        _lock_owner: Option<LockOwner>,
        reply: ReplyWrite,
    ) {
        let mut inner = self.inner.lock().unwrap();
        let Some(open) = inner.open.get_mut(&fh.0) else {
            return reply.error(Errno::EBADF);
        };
        match open.file.write_all_at(data, offset) {
            Ok(()) => {
                open.dirty = true;
                reply.written(data.len() as u32);
            }
            Err(e) => reply.error(eio(e.into())),
        }
    }

    fn flush(
        &self,
        _req: &Request,
        _ino: INodeNo,
        fh: FileHandle,
        _lock_owner: LockOwner,
        reply: ReplyEmpty,
    ) {
        // (close(2) sees an upload's failure here)
        match self.upload(fh.0) {
            Ok(()) => reply.ok(),
            Err(e) => reply.error(e),
        }
    }

    fn fsync(
        &self,
        _req: &Request,
        _ino: INodeNo,
        fh: FileHandle,
        _datasync: bool,
        reply: ReplyEmpty,
    ) {
        match self.upload(fh.0) {
            Ok(()) => reply.ok(),
            Err(e) => reply.error(e),
        }
    }

    fn release(
        &self,
        _req: &Request,
        _ino: INodeNo,
        fh: FileHandle,
        _flags: OpenFlags,
        _lock_owner: Option<LockOwner>,
        _flush: bool,
        reply: ReplyEmpty,
    ) {
        let sent = self.upload(fh.0);
        self.close(fh.0);
        match sent {
            Ok(()) => reply.ok(),
            Err(e) => reply.error(e),
        }
    }

    fn readdir(
        &self,
        _req: &Request,
        ino: INodeNo,
        _fh: FileHandle,
        offset: u64,
        mut reply: ReplyDirectory,
    ) {
        if let Err(e) = self.ensure_listed(ino.0) {
            return reply.error(e);
        }
        let entries: Vec<(u64, FileType, String)> = {
            let inner = self.inner.lock().unwrap();
            let Some(node) = inner.nodes.get(&ino.0) else {
                return reply.error(Errno::ENOENT);
            };
            let mut list = vec![
                (ino.0, FileType::Directory, ".".to_owned()),
                (node.parent, FileType::Directory, "..".to_owned()),
            ];
            for c in &node.children {
                if let Some(n) = inner.nodes.get(c) {
                    let kind = if n.entry.folder {
                        FileType::Directory
                    } else {
                        FileType::RegularFile
                    };
                    list.push((*c, kind, n.name.clone()));
                }
            }
            list
        };
        for (i, (child, kind, name)) in entries.into_iter().enumerate().skip(offset as usize) {
            if reply.add(INodeNo(child), (i + 1) as u64, kind, &name) {
                break;
            }
        }
        reply.ok();
    }

    fn statfs(&self, _req: &Request, _ino: INodeNo, reply: ReplyStatfs) {
        let cached = *self.quota.lock().unwrap();
        let quota = match cached {
            Some((at, q)) if at.elapsed() < Duration::from_secs(60) => Some(q),
            _ => {
                let q = self.rt.block_on(self.cloud.quota(&self.account)).ok();
                if let Some(q) = q {
                    *self.quota.lock().unwrap() = Some((Instant::now(), q));
                }
                q
            }
        };
        const BLOCK: u64 = 4096;
        let (total, free) = match quota {
            Some(q) if q.total > 0 => (q.total / BLOCK, q.total.saturating_sub(q.used) / BLOCK),
            _ => (1 << 30, 1 << 30), // (unknown: plenty)
        };
        reply.statfs(total, free, free, 0, 0, BLOCK as u32, 255, BLOCK as u32);
    }

    fn create(
        &self,
        _req: &Request,
        parent: INodeNo,
        name: &OsStr,
        _mode: u32,
        _umask: u32,
        _flags: i32,
        _kill_suid_gid: bool,
        _owner: fuser::Owner,
        reply: ReplyCreate,
    ) {
        let Some(name) = name.to_str() else {
            return reply.error(Errno::EINVAL);
        };
        if let Err(e) = self.folder_id(parent.0) {
            return reply.error(e);
        }
        // A file of its own here until it closes: then it goes up.
        let entry = Entry {
            name: name.to_owned(),
            ..Default::default()
        };
        let ino = self
            .inner
            .lock()
            .unwrap()
            .add(parent.0, name.to_owned(), entry);
        match self.open_file(ino, true, true) {
            Ok(fh) => match self.attr_of(ino) {
                Some(attr) => reply.created(
                    &TTL,
                    &attr,
                    Generation(0),
                    FileHandle(fh),
                    FopenFlags::empty(),
                ),
                None => reply.error(Errno::EIO),
            },
            Err(e) => {
                self.inner.lock().unwrap().remove(ino);
                reply.error(e)
            }
        }
    }
}

impl Drive {
    fn remove_entry(&self, parent: u64, name: &OsStr, folder: bool, reply: ReplyEmpty) {
        let ino = match self.lookup_child(parent, name) {
            Ok(i) => i,
            Err(e) => return reply.error(e),
        };
        let (id, is_folder, empty) = {
            let inner = self.inner.lock().unwrap();
            let Some(n) = inner.nodes.get(&ino) else {
                return reply.error(Errno::ENOENT);
            };
            (n.entry.id.clone(), n.entry.folder, n.children.is_empty())
        };
        if folder != is_folder {
            return reply.error(if folder {
                Errno::ENOTDIR
            } else {
                Errno::EISDIR
            });
        }
        if folder {
            // rmdir(2) only takes an empty folder (the file manager empties it first).
            if let Err(e) = self.ensure_listed(ino) {
                return reply.error(e);
            }
            let empty_now = self
                .inner
                .lock()
                .unwrap()
                .nodes
                .get(&ino)
                .is_some_and(|n| n.children.is_empty());
            if !(empty || empty_now) {
                return reply.error(Errno::ENOTEMPTY);
            }
        }
        if !id.is_empty()
            && let Err(e) = self.rt.block_on(self.cloud.delete(&self.account, &id))
        {
            return reply.error(eio(e));
        }
        self.inner.lock().unwrap().remove(ino);
        reply.ok();
    }
}

/// Whether a process reads files on its own, not for the user: the desktops' thumbnailers (KDE's
/// thumbnail worker, GNOME's and Xfce's) and file indexers (Baloo, Tracker / LocalSearch). They
/// get no file, so browsing a drive fetches nothing; the user's own programs read as they wish.
fn background_reader(pid: u32) -> bool {
    let Ok(raw) = std::fs::read(format!("/proc/{pid}/cmdline")) else {
        return false;
    };
    let cmd = String::from_utf8_lossy(&raw).to_lowercase();
    [
        "thumbnail",
        "tumbler",
        "baloo",
        "tracker-extract",
        "tracker-miner",
        "localsearch",
    ]
    .iter()
    .any(|p| cmd.contains(p))
}

/// RFC 3339 ("2026-11-29T12:34:56Z", with fractions or an offset) as a time.
fn parse_time(s: &str) -> Option<SystemTime> {
    let b = s.as_bytes();
    if b.len() < 19 {
        return None;
    }
    let num = |r: std::ops::Range<usize>| s.get(r)?.parse::<i64>().ok();
    let (y, mo, d) = (num(0..4)?, num(5..7)?, num(8..10)?);
    let (h, mi, se) = (num(11..13)?, num(14..16)?, num(17..19)?);
    // days from 1970-01-01 (Howard Hinnant's days_from_civil)
    let y2 = if mo <= 2 { y - 1 } else { y };
    let era = y2.div_euclid(400);
    let yoe = y2 - era * 400;
    let doy = (153 * (mo + if mo > 2 { -3 } else { 9 }) + 2) / 5 + d - 1;
    let doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    let days = era * 146097 + doe - 719468;
    let mut secs = days * 86400 + h * 3600 + mi * 60 + se;
    // an offset after the seconds (and their fraction)
    let rest = &s[19..];
    let rest = rest.trim_start_matches(|c: char| c == '.' || c.is_ascii_digit());
    if let Some(sign) = rest.chars().next().filter(|c| *c == '+' || *c == '-') {
        let oh: i64 = rest.get(1..3)?.parse().ok()?;
        let om: i64 = rest.get(4..6).and_then(|m| m.parse().ok()).unwrap_or(0);
        let off = oh * 3600 + om * 60;
        secs -= if sign == '+' { off } else { -off };
    }
    u64::try_from(secs)
        .ok()
        .map(|s| UNIX_EPOCH + Duration::from_secs(s))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn times() {
        let t = |s| parse_time(s).map(|t| t.duration_since(UNIX_EPOCH).unwrap().as_secs());
        assert_eq!(t("1970-01-01T00:00:00Z"), Some(0));
        assert_eq!(t("2026-11-29T12:00:00Z"), Some(1795953600));
        assert_eq!(t("2026-11-29T12:00:00.123Z"), Some(1795953600));
        assert_eq!(t("2026-11-29T15:00:00+03:00"), Some(1795953600));
        assert_eq!(t(""), None);
    }

    #[test]
    fn parts_missing_and_merged() {
        let mut p = Parts {
            entry: Entry::default(),
            have: Vec::new(),
            last_end: 0,
            chunk: FIRST_CHUNK,
        };
        assert_eq!(p.missing(0, 100), [(0, 100)]);
        p.add(10, 20);
        p.add(40, 50);
        assert_eq!(p.missing(0, 100), [(0, 10), (20, 40), (50, 100)]);
        assert_eq!(p.missing(12, 18), []);
        p.add(20, 40);
        assert_eq!(p.have, [(10, 50)]);
        assert_eq!(p.missing(5, 60), [(5, 10), (50, 60)]);
    }

    #[test]
    fn repeated_names_numbered() {
        let mut inner = Inner::new();
        let e = |id: &str, name: &str| Entry {
            id: id.into(),
            name: name.into(),
            ..Default::default()
        };
        inner.set_listing(ROOT, vec![e("a", "x.txt"), e("b", "x.txt"), e("c", "a/b")]);
        let names: Vec<String> = inner.nodes[&ROOT]
            .children
            .iter()
            .map(|c| inner.nodes[c].name.clone())
            .collect();
        assert_eq!(names, ["x.txt", "x (2).txt", "a∕b"]);
        // the same ids keep their inodes
        let before = inner.child(ROOT, "x.txt");
        inner.set_listing(ROOT, vec![e("a", "x.txt")]);
        assert_eq!(inner.child(ROOT, "x.txt"), before);
        assert_eq!(inner.nodes[&ROOT].children.len(), 1);
    }
}
