//! Cloud drives (airlink-cloud) mounted as folders the file manager shows, as a drive of its own.
//!
//! Linux: a FUSE filesystem per account under `$XDG_RUNTIME_DIR/airlink/drives/<name>`, with a
//! place of its own in Dolphin's and GNOME Files' sidebars (KDE's user-places.xbel, GTK's
//! bookmarks) while it is mounted. Which accounts are mounted is kept in
//! `<data dir>/cloud/mounts.json` and mounted again as AirLink starts.
//!
//! Files are fetched whole into a cache as they are opened and sent back whole as they are closed
//! after a change (the providers' APIs have no partial writes). Elsewhere none of it: `supported()`
//! is false.

use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

use airlink_cloud::Cloud;
use anyhow::{Result, bail};

#[cfg(target_os = "linux")]
mod fs;
#[cfg(target_os = "linux")]
mod places;
#[cfg(target_os = "linux")]
mod thumbs;

/// Whether drives can be mounted here (Linux, with FUSE).
pub fn supported() -> bool {
    #[cfg(target_os = "linux")]
    {
        Path::new("/dev/fuse").exists()
            && [
                "/usr/bin/fusermount3",
                "/bin/fusermount3",
                "/usr/bin/fusermount",
                "/bin/fusermount",
            ]
            .iter()
            .any(|p| Path::new(p).exists())
    }
    #[cfg(not(target_os = "linux"))]
    {
        false
    }
}

/// The mounted drives of one AirLink.
pub struct Mounts {
    cloud: Arc<Cloud>,
    rt: tokio::runtime::Handle,
    state_file: PathBuf,
    live: Mutex<Vec<Live>>,
}

struct Live {
    account: String,
    path: PathBuf,
    #[cfg(target_os = "linux")]
    _session: fuser::BackgroundSession,
}

impl Mounts {
    pub fn new(cloud: Arc<Cloud>, rt: tokio::runtime::Handle, data_dir: &Path) -> Mounts {
        Mounts {
            cloud,
            rt,
            state_file: data_dir.join("cloud").join("mounts.json"),
            live: Mutex::new(Vec::new()),
        }
    }

    /// The mounted accounts and where: (account id, folder).
    pub fn mounted(&self) -> Vec<(String, PathBuf)> {
        self.live
            .lock()
            .unwrap()
            .iter()
            .map(|l| (l.account.clone(), l.path.clone()))
            .collect()
    }

    /// Mounts the accounts mounted when AirLink last ran (those still connected).
    pub fn restore(&self) {
        let wanted: Vec<String> = std::fs::read(&self.state_file)
            .ok()
            .and_then(|b| serde_json_list(&b))
            .unwrap_or_default();
        let accounts = self.cloud.accounts();
        for account in wanted {
            if accounts.iter().any(|a| a.id == account)
                && let Err(e) = self.mount(&account)
            {
                tracing::warn!("mounting {account} again failed: {e:#}");
            }
        }
    }

    /// Mounts an account's drive; returns its folder (the one it has if it is mounted already).
    pub fn mount(&self, account: &str) -> Result<PathBuf> {
        if let Some(l) = self
            .live
            .lock()
            .unwrap()
            .iter()
            .find(|l| l.account == account)
        {
            return Ok(l.path.clone());
        }
        if !supported() {
            bail!("bu sistemde sürücü bağlanamıyor (FUSE yok)");
        }
        let Some(info) = self.cloud.accounts().into_iter().find(|a| a.id == account) else {
            bail!("hesap bulunamadı: {account}");
        };
        #[cfg(target_os = "linux")]
        {
            let label = label(&info);
            let path = mount_dir()?.join(&label);
            prepare(&path)?;
            let session = fs::mount(self.cloud.clone(), self.rt.clone(), account, &path, &label)?;
            places::add(&path, &label, account);
            self.live.lock().unwrap().push(Live {
                account: account.to_owned(),
                path: path.clone(),
                _session: session,
            });
            self.save();
            Ok(path)
        }
        #[cfg(not(target_os = "linux"))]
        {
            let _ = info;
            bail!("bu sistemde sürücü bağlanamıyor")
        }
    }

    /// Unmounts an account's drive (nothing if it isn't mounted).
    pub fn unmount(&self, account: &str) -> Result<()> {
        let taken = {
            let mut live = self.live.lock().unwrap();
            live.iter()
                .position(|l| l.account == account)
                .map(|i| live.remove(i))
        };
        if let Some(l) = taken {
            #[cfg(target_os = "linux")]
            places::remove(account);
            let path = l.path.clone();
            drop(l); // (the session's end unmounts it)
            let _ = std::fs::remove_dir(&path);
        }
        self.save();
        Ok(())
    }

    /// Unmounts them all without forgetting them (AirLink quitting): they come back as it starts.
    pub fn shutdown(&self) {
        let all: Vec<Live> = std::mem::take(&mut *self.live.lock().unwrap());
        for l in all {
            #[cfg(target_os = "linux")]
            places::remove(&l.account);
            let path = l.path.clone();
            drop(l);
            let _ = std::fs::remove_dir(&path);
        }
    }

    fn save(&self) {
        let ids: Vec<String> = self
            .live
            .lock()
            .unwrap()
            .iter()
            .map(|l| l.account.clone())
            .collect();
        let text = format!(
            "[{}]",
            ids.iter()
                .map(|i| format!("\"{}\"", i.replace('\\', "\\\\").replace('"', "\\\"")))
                .collect::<Vec<_>>()
                .join(",")
        );
        if let Some(dir) = self.state_file.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let _ = std::fs::write(&self.state_file, text);
    }
}

/// A JSON array of strings (mounts.json), without pulling serde in for it.
fn serde_json_list(bytes: &[u8]) -> Option<Vec<String>> {
    let text = std::str::from_utf8(bytes).ok()?.trim();
    let inner = text.strip_prefix('[')?.strip_suffix(']')?;
    let mut out = Vec::new();
    let mut chars = inner.chars().peekable();
    loop {
        while matches!(chars.peek(), Some(c) if c.is_whitespace() || *c == ',') {
            chars.next();
        }
        match chars.next() {
            None => break,
            Some('"') => {
                let mut s = String::new();
                loop {
                    match chars.next()? {
                        '\\' => s.push(chars.next()?),
                        '"' => break,
                        c => s.push(c),
                    }
                }
                out.push(s);
            }
            Some(_) => return None,
        }
    }
    Some(out)
}

/// The drive's name in the file manager: "OneDrive (ali@example.com)".
#[cfg(target_os = "linux")]
fn label(a: &airlink_cloud::Account) -> String {
    let who = if a.email.is_empty() {
        &a.name
    } else {
        &a.email
    };
    let raw = if who.is_empty() {
        a.provider.title().to_owned()
    } else {
        format!("{} ({who})", a.provider.title())
    };
    raw.replace(['/', '\0'], "_")
}

#[cfg(target_os = "linux")]
fn mount_dir() -> Result<PathBuf> {
    let base = std::env::var_os("XDG_RUNTIME_DIR")
        .map(PathBuf::from)
        .filter(|p| p.is_dir())
        .unwrap_or_else(|| {
            std::env::temp_dir().join(format!("airlink-{}", unsafe { libc::getuid() }))
        });
    let dir = base.join("airlink").join("drives");
    std::fs::create_dir_all(&dir)?;
    Ok(dir)
}

/// An empty folder to mount on: one left mounted by an AirLink that ended without unmounting
/// ("Transport endpoint is not connected") is unmounted first.
#[cfg(target_os = "linux")]
fn prepare(path: &Path) -> Result<()> {
    if let Err(e) = std::fs::metadata(path)
        && e.raw_os_error() == Some(libc::ENOTCONN)
    {
        for tool in ["fusermount3", "fusermount"] {
            if std::process::Command::new(tool)
                .arg("-uz")
                .arg(path)
                .status()
                .is_ok_and(|s| s.success())
            {
                break;
            }
        }
    }
    std::fs::create_dir_all(path)?;
    if std::fs::read_dir(path)?.next().is_some() {
        bail!("{} boş değil", path.display());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mounts_file_round_trip() {
        assert_eq!(serde_json_list(b"[]"), Some(vec![]));
        assert_eq!(
            serde_json_list(br#"["onedrive:1", "gdrive:a\"b"]"#),
            Some(vec!["onedrive:1".to_owned(), "gdrive:a\"b".to_owned()])
        );
        assert_eq!(serde_json_list(b"{}"), None);
    }
}
