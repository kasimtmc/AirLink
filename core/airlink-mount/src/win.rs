//! One account's drive on Windows, with the Cloud Files API (as OneDrive's): a sync root folder
//! whose files and folders are placeholders, filled as programs read them.
//!
//! - Folders are listed as they are first opened (FETCH_PLACEHOLDERS).
//! - A file's data is fetched only for the ranges read (FETCH_DATA; partial hydration), and given
//!   back as the file closes unless the user chose to keep it on the device ("Always keep on this
//!   device"): nothing of the drive stays on the disk otherwise.
//! - Deleting and renaming in a folder are passed on to the drive (NOTIFY_DELETE / NOTIFY_RENAME);
//!   moving to another folder is refused (the drive's API here has no move).
//! - New and changed files and new folders are seen by watching the folder, sent up a moment after
//!   they settle, and marked in sync.
//!
//! The callbacks only take what they need and hand the work to AirLink's runtime: the filter
//! waits for CfExecute, not for the callback to return.

use std::collections::HashMap;
use std::ffi::c_void;
use std::os::windows::ffi::{OsStrExt, OsStringExt};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use airlink_cloud::{Cloud, Entry, Progress};
use anyhow::{Context, Result, anyhow, bail};
use windows::Win32::Foundation::{CloseHandle, HANDLE, NTSTATUS};
use windows::Win32::Storage::CloudFilters::*;
use windows::Win32::Storage::FileSystem::{
    CreateFileW, FILE_BASIC_INFO, FILE_FLAG_BACKUP_SEMANTICS, FILE_LIST_DIRECTORY, FILE_NOTIFY_CHANGE_DIR_NAME,
    FILE_NOTIFY_CHANGE_FILE_NAME, FILE_NOTIFY_CHANGE_LAST_WRITE, FILE_NOTIFY_CHANGE_SIZE, FILE_NOTIFY_INFORMATION,
    FILE_SHARE_DELETE, FILE_SHARE_READ, FILE_SHARE_WRITE, FILE_ATTRIBUTE_DIRECTORY, FILE_ATTRIBUTE_NORMAL,
    FILE_GENERIC_READ, FILE_WRITE_ATTRIBUTES, OPEN_EXISTING, ReadDirectoryChangesW,
};
use windows::core::{GUID, PCWSTR};

use crate::parse_time;

const STATUS_SUCCESS: NTSTATUS = NTSTATUS(0);
const STATUS_UNSUCCESSFUL: NTSTATUS = NTSTATUS(0xC000_0001_u32 as i32);
const STATUS_ACCESS_DENIED: NTSTATUS = NTSTATUS(0xC000_0022_u32 as i32);

/// AirLink's id as a Cloud Files provider.
const PROVIDER_ID: GUID = GUID::from_u128(0x6a1f3c2e_8b4d_4e71_9c35_a1b2c3d4e5f6);

/// How much one transfer of a file's data takes at most.
const CHUNK: u64 = 4 << 20;

fn wide(s: impl AsRef<std::ffi::OsStr>) -> Vec<u16> {
    s.as_ref().encode_wide().chain(std::iter::once(0)).collect()
}

/// A drive's entry as a placeholder's identity (what the filter hands back in every callback).
fn identity(e: &Entry) -> Vec<u8> {
    let small = Entry { thumb: String::new(), ..e.clone() };
    serde_json::to_vec(&small).unwrap_or_default()
}

fn entry_of(ptr: *const c_void, len: u32) -> Option<Entry> {
    if ptr.is_null() || len == 0 {
        return None;
    }
    let bytes = unsafe { std::slice::from_raw_parts(ptr as *const u8, len as usize) };
    serde_json::from_slice(bytes).ok()
}

/// A time as Windows has it in FILE_BASIC_INFO (100 ns since 1601).
fn filetime(t: SystemTime) -> i64 {
    const EPOCH_DIFF: i64 = 11_644_473_600; // 1601 to 1970, seconds
    let since = t.duration_since(UNIX_EPOCH).unwrap_or_default();
    (since.as_secs() as i64 + EPOCH_DIFF) * 10_000_000 + since.subsec_nanos() as i64 / 100
}

fn metadata(e: &Entry) -> CF_FS_METADATA {
    let t = filetime(parse_time(&e.modified).unwrap_or_else(SystemTime::now));
    CF_FS_METADATA {
        BasicInfo: FILE_BASIC_INFO {
            CreationTime: t,
            LastAccessTime: t,
            LastWriteTime: t,
            ChangeTime: t,
            FileAttributes: if e.folder { FILE_ATTRIBUTE_DIRECTORY.0 } else { FILE_ATTRIBUTE_NORMAL.0 },
        },
        FileSize: if e.folder { 0 } else { e.size as i64 },
    }
}

/// A name Windows takes: its forbidden characters as lookalikes, no trailing dot or space.
fn windows_name(name: &str) -> String {
    let mut out: String = name
        .chars()
        .map(|c| match c {
            '/' => '∕',
            '\\' => '⧵',
            ':' => '꞉',
            '*' => '∗',
            '?' => '？',
            '"' => '＂',
            '<' => '‹',
            '>' => '›',
            '|' => '∣',
            c if (c as u32) < 32 => '_',
            c => c,
        })
        .collect();
    while out.ends_with('.') || out.ends_with(' ') {
        out.pop();
    }
    if out.is_empty() { "_".into() } else { out }
}

/// What the callbacks and the watcher share.
struct Shared {
    cloud: Arc<Cloud>,
    rt: tokio::runtime::Handle,
    account: String,
    root: PathBuf,
    key: Mutex<CF_CONNECTION_KEY>,
    stop: AtomicBool,
}

/// A connected sync root; dropping it disconnects (the files stay, unavailable until AirLink runs).
pub(crate) struct Session {
    shared: Arc<Shared>,
    context: *const Shared, // the callbacks' context: one count of `shared`, given back on drop
}

unsafe impl Send for Session {}

impl Drop for Session {
    fn drop(&mut self) {
        self.shared.stop.store(true, Ordering::SeqCst);
        let key = *self.shared.key.lock().unwrap();
        unsafe {
            let _ = CfDisconnectSyncRoot(key);
            drop(Arc::from_raw(self.context));
        }
    }
}

/// Registers (or updates) the sync root and connects to it.
pub(crate) fn mount(cloud: Arc<Cloud>, rt: tokio::runtime::Handle, account: &str, path: &Path, label: &str) -> Result<Session> {
    std::fs::create_dir_all(path).with_context(|| format!("{} oluşturulamadı", path.display()))?;
    let root = Entry { folder: true, ..Default::default() };
    let root_id = identity(&root);
    let (name, version, wpath) = (wide(format!("AirLink: {label}")), wide(env!("CARGO_PKG_VERSION")), wide(path));
    let sync_identity = account.as_bytes();
    let registration = CF_SYNC_REGISTRATION {
        StructSize: std::mem::size_of::<CF_SYNC_REGISTRATION>() as u32,
        ProviderName: PCWSTR(name.as_ptr()),
        ProviderVersion: PCWSTR(version.as_ptr()),
        SyncRootIdentity: sync_identity.as_ptr() as *const c_void,
        SyncRootIdentityLength: sync_identity.len() as u32,
        FileIdentity: root_id.as_ptr() as *const c_void,
        FileIdentityLength: root_id.len() as u32,
        ProviderId: PROVIDER_ID,
    };
    let policies = CF_SYNC_POLICIES {
        StructSize: std::mem::size_of::<CF_SYNC_POLICIES>() as u32,
        Hydration: CF_HYDRATION_POLICY { Primary: CF_HYDRATION_POLICY_PARTIAL, Modifier: CF_HYDRATION_POLICY_MODIFIER_NONE },
        Population: CF_POPULATION_POLICY { Primary: CF_POPULATION_POLICY_PARTIAL, Modifier: CF_POPULATION_POLICY_MODIFIER_NONE },
        InSync: CF_INSYNC_POLICY_TRACK_ALL,
        HardLink: CF_HARDLINK_POLICY_NONE,
        PlaceholderManagement: CF_PLACEHOLDER_MANAGEMENT_POLICY_DEFAULT,
    };
    // (a new one; one left from an AirLink that ran before is updated)
    unsafe {
        CfRegisterSyncRoot(PCWSTR(wpath.as_ptr()), &registration, &policies, CF_REGISTER_FLAG_NONE)
            .or_else(|_| CfRegisterSyncRoot(PCWSTR(wpath.as_ptr()), &registration, &policies, CF_REGISTER_FLAG_UPDATE))
            .context("eşitleme kökü kaydedilemedi")?;
    }
    let shared = Arc::new(Shared {
        cloud,
        rt,
        account: account.to_owned(),
        root: path.to_owned(),
        key: Mutex::new(CF_CONNECTION_KEY::default()),
        stop: AtomicBool::new(false),
    });
    let callbacks = [
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_FETCH_PLACEHOLDERS, Callback: Some(on_fetch_placeholders) },
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_FETCH_DATA, Callback: Some(on_fetch_data) },
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_NOTIFY_DELETE, Callback: Some(on_delete) },
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_NOTIFY_RENAME, Callback: Some(on_rename) },
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_NOTIFY_FILE_CLOSE_COMPLETION, Callback: Some(on_closed) },
        CF_CALLBACK_REGISTRATION { Type: CF_CALLBACK_TYPE_NONE, Callback: None },
    ];
    let context = Arc::into_raw(shared.clone());
    let key = unsafe {
        CfConnectSyncRoot(
            PCWSTR(wpath.as_ptr()),
            callbacks.as_ptr(),
            Some(context as *const c_void),
            CF_CONNECT_FLAG_REQUIRE_PROCESS_INFO | CF_CONNECT_FLAG_REQUIRE_FULL_FILE_PATH,
        )
    };
    let key = match key {
        Ok(k) => k,
        Err(e) => {
            unsafe { drop(Arc::from_raw(context)) };
            return Err(anyhow!(e).context("eşitleme köküne bağlanılamadı"));
        }
    };
    *shared.key.lock().unwrap() = key;
    let watcher = shared.clone();
    std::thread::Builder::new().name("airlink-drive-watch".into()).spawn(move || watch(watcher))?;
    Ok(Session { shared, context })
}

/// Takes the sync root away: disconnected, unregistered and its folder deleted (see
/// `first_unsent` first).
pub(crate) fn forget(session: Session, path: &Path) {
    drop(session);
    unsafe {
        let _ = CfUnregisterSyncRoot(PCWSTR(wide(path).as_ptr()));
    }
    let _ = std::fs::remove_dir_all(path);
}

/// The first file or folder under `dir` that isn't an in-sync placeholder (not sent up yet).
pub(crate) fn first_unsent(dir: &Path) -> Option<PathBuf> {
    for item in std::fs::read_dir(dir).ok()?.flatten() {
        let path = item.path();
        match placeholder(&path) {
            Some(info) if info.in_sync => {}
            _ => return Some(path),
        }
        if item.file_type().is_ok_and(|t| t.is_dir())
            && let Some(p) = first_unsent(&path)
        {
            return Some(p);
        }
    }
    None
}

// ---- Answering the filter -------------------------------------------------------------------

struct Request {
    key: CF_CONNECTION_KEY,
    transfer: i64,
    request: i64,
}

impl Request {
    fn from(info: &CF_CALLBACK_INFO) -> Request {
        Request { key: info.ConnectionKey, transfer: info.TransferKey, request: info.RequestKey }
    }

    fn execute(&self, kind: CF_OPERATION_TYPE, params: &mut CF_OPERATION_PARAMETERS) -> windows::core::Result<()> {
        let info = CF_OPERATION_INFO {
            StructSize: std::mem::size_of::<CF_OPERATION_INFO>() as u32,
            Type: kind,
            ConnectionKey: self.key,
            TransferKey: self.transfer,
            CorrelationVector: std::ptr::null(),
            SyncStatus: std::ptr::null(),
            RequestKey: self.request,
        };
        params.ParamSize = std::mem::size_of::<CF_OPERATION_PARAMETERS>() as u32;
        unsafe { CfExecute(&info, params) }
    }

    fn transfer_data(&self, status: NTSTATUS, buffer: *const c_void, offset: i64, length: i64) -> windows::core::Result<()> {
        let mut p = CF_OPERATION_PARAMETERS::default();
        p.Anonymous.TransferData = CF_OPERATION_PARAMETERS_0_0 {
            Flags: CF_OPERATION_TRANSFER_DATA_FLAG_NONE,
            CompletionStatus: status,
            Buffer: buffer,
            Offset: offset,
            Length: length,
        };
        self.execute(CF_OPERATION_TYPE_TRANSFER_DATA, &mut p)
    }
}

unsafe fn shared_of(info: &CF_CALLBACK_INFO) -> Arc<Shared> {
    let ptr = info.CallbackContext as *const Shared;
    unsafe {
        Arc::increment_strong_count(ptr);
        Arc::from_raw(ptr)
    }
}

fn path_of(info: &CF_CALLBACK_INFO) -> PathBuf {
    pcwstr_path(info.NormalizedPath)
}

fn pcwstr_path(p: PCWSTR) -> PathBuf {
    if p.is_null() {
        return PathBuf::new();
    }
    PathBuf::from(std::ffi::OsString::from_wide(unsafe { p.as_wide() }))
}

/// The process asking, for the log (and to leave the search indexer out).
fn process_of(info: &CF_CALLBACK_INFO) -> String {
    if info.ProcessInfo.is_null() {
        return String::new();
    }
    let p = unsafe { &*info.ProcessInfo };
    pcwstr_path(p.ImagePath).file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
}

unsafe extern "system" fn on_fetch_placeholders(info: *const CF_CALLBACK_INFO, _params: *const CF_CALLBACK_PARAMETERS) {
    let info = unsafe { &*info };
    let shared = unsafe { shared_of(info) };
    let req = Request::from(info);
    let folder = entry_of(info.FileIdentity, info.FileIdentityLength).unwrap_or(Entry { folder: true, ..Default::default() });
    let rt = shared.rt.clone();
    rt.spawn_blocking(move || {
        let listed = shared.rt.block_on(shared.cloud.list(&shared.account, &folder.id));
        let mut p = CF_OPERATION_PARAMETERS::default();
        // (kept alive until CfExecute has taken them)
        let mut names: Vec<Vec<u16>> = Vec::new();
        let mut ids: Vec<Vec<u8>> = Vec::new();
        let mut items: Vec<CF_PLACEHOLDER_CREATE_INFO> = Vec::new();
        match listed {
            Ok(entries) => {
                let mut taken: HashMap<String, u32> = HashMap::new();
                // (Google's documents can't be read in parts, its shortcuts not at all)
                for e in entries.into_iter().filter(|e| e.folder || (e.kind.is_empty() && e.downloadable())) {
                    let base = windows_name(&e.name);
                    let n = taken.entry(base.to_lowercase()).or_insert(0);
                    *n += 1;
                    let name = if *n == 1 { base } else { numbered(&base, *n) };
                    names.push(wide(&name));
                    ids.push(identity(&e));
                    items.push(CF_PLACEHOLDER_CREATE_INFO {
                        RelativeFileName: PCWSTR::null(),
                        FsMetadata: metadata(&e),
                        FileIdentity: std::ptr::null(),
                        FileIdentityLength: 0,
                        Flags: CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC,
                        ..Default::default()
                    });
                }
                for (i, item) in items.iter_mut().enumerate() {
                    item.RelativeFileName = PCWSTR(names[i].as_ptr());
                    item.FileIdentity = ids[i].as_ptr() as *const c_void;
                    item.FileIdentityLength = ids[i].len() as u32;
                }
                p.Anonymous.TransferPlaceholders = CF_OPERATION_PARAMETERS_0_4 {
                    Flags: CF_OPERATION_TRANSFER_PLACEHOLDERS_FLAG_DISABLE_ON_DEMAND_POPULATION,
                    CompletionStatus: STATUS_SUCCESS,
                    PlaceholderTotalCount: items.len() as i64,
                    PlaceholderArray: if items.is_empty() { std::ptr::null_mut() } else { items.as_mut_ptr() },
                    PlaceholderCount: items.len() as u32,
                    EntriesProcessed: 0,
                };
            }
            Err(e) => {
                tracing::warn!("cloud drive: listing {:?} failed: {e:#}", folder.name);
                p.Anonymous.TransferPlaceholders = CF_OPERATION_PARAMETERS_0_4 {
                    Flags: CF_OPERATION_TRANSFER_PLACEHOLDERS_FLAG_NONE,
                    CompletionStatus: STATUS_UNSUCCESSFUL,
                    ..Default::default()
                };
            }
        }
        if let Err(e) = req.execute(CF_OPERATION_TYPE_TRANSFER_PLACEHOLDERS, &mut p) {
            tracing::warn!("cloud drive: placing the listing failed: {e}");
        }
    });
}

fn numbered(name: &str, n: u32) -> String {
    match name.rfind('.') {
        Some(dot) if dot > 0 => format!("{} ({n}){}", &name[..dot], &name[dot..]),
        _ => format!("{name} ({n})"),
    }
}

unsafe extern "system" fn on_fetch_data(info: *const CF_CALLBACK_INFO, params: *const CF_CALLBACK_PARAMETERS) {
    let info = unsafe { &*info };
    let fetch = unsafe { (*params).Anonymous.FetchData };
    let shared = unsafe { shared_of(info) };
    let req = Request::from(info);
    let (offset, length) = (fetch.RequiredFileOffset as u64, fetch.RequiredLength as u64);
    let who = process_of(info);
    let Some(entry) = entry_of(info.FileIdentity, info.FileIdentityLength) else {
        let _ = req.transfer_data(STATUS_UNSUCCESSFUL, std::ptr::null(), offset as i64, length as i64);
        return;
    };
    // The search indexer reads every file it is let at: it gets none.
    if who.eq_ignore_ascii_case("SearchProtocolHost.exe") || who.eq_ignore_ascii_case("SearchIndexer.exe") {
        let _ = req.transfer_data(STATUS_ACCESS_DENIED, std::ptr::null(), offset as i64, length as i64);
        return;
    }
    tracing::debug!("cloud drive: {who} reads {} at {offset}+{length}", entry.name);
    let rt = shared.rt.clone();
    rt.spawn_blocking(move || {
        let size = entry.size;
        // (whole 4 KiB pages, but no further than the file goes)
        let end = (offset + length).div_ceil(4096).saturating_mul(4096).min(size);
        let mut at = offset;
        while at < end {
            let want = CHUNK.min(end - at);
            match shared.rt.block_on(shared.cloud.read_range(&shared.account, &entry, at, want)) {
                Ok(bytes) if !bytes.is_empty() => {
                    if let Err(e) = req.transfer_data(STATUS_SUCCESS, bytes.as_ptr() as *const c_void, at as i64, bytes.len() as i64) {
                        tracing::warn!("cloud drive: handing over {} failed: {e}", entry.name);
                        return;
                    }
                    at += bytes.len() as u64;
                }
                other => {
                    if let Err(e) = other {
                        tracing::warn!("cloud drive: reading {} failed: {e:#}", entry.name);
                    }
                    let _ = req.transfer_data(STATUS_UNSUCCESSFUL, std::ptr::null(), at as i64, (end - at) as i64);
                    return;
                }
            }
        }
    });
}

unsafe extern "system" fn on_delete(info: *const CF_CALLBACK_INFO, _params: *const CF_CALLBACK_PARAMETERS) {
    let info = unsafe { &*info };
    let shared = unsafe { shared_of(info) };
    let req = Request::from(info);
    let entry = entry_of(info.FileIdentity, info.FileIdentityLength);
    let rt = shared.rt.clone();
    rt.spawn_blocking(move || {
        let status = match entry.filter(|e| !e.id.is_empty()) {
            Some(e) => match shared.rt.block_on(shared.cloud.delete(&shared.account, &e.id)) {
                Ok(()) => STATUS_SUCCESS,
                Err(err) => {
                    tracing::warn!("cloud drive: deleting {} failed: {err:#}", e.name);
                    STATUS_UNSUCCESSFUL
                }
            },
            None => STATUS_SUCCESS, // (not on the drive: nothing to delete there)
        };
        let mut p = CF_OPERATION_PARAMETERS::default();
        p.Anonymous.AckDelete = CF_OPERATION_PARAMETERS_0_7 { Flags: CF_OPERATION_ACK_DELETE_FLAG_NONE, CompletionStatus: status };
        let _ = req.execute(CF_OPERATION_TYPE_ACK_DELETE, &mut p);
    });
}

unsafe extern "system" fn on_rename(info: *const CF_CALLBACK_INFO, params: *const CF_CALLBACK_PARAMETERS) {
    let info = unsafe { &*info };
    let rename = unsafe { (*params).Anonymous.Rename };
    let shared = unsafe { shared_of(info) };
    let req = Request::from(info);
    let entry = entry_of(info.FileIdentity, info.FileIdentityLength);
    let (from, to) = (path_of(info), pcwstr_path(rename.TargetPath));
    let both_in = (rename.Flags.0 & CF_CALLBACK_RENAME_FLAG_SOURCE_IN_SCOPE.0) != 0
        && (rename.Flags.0 & CF_CALLBACK_RENAME_FLAG_TARGET_IN_SCOPE.0) != 0;
    let rt = shared.rt.clone();
    rt.spawn_blocking(move || {
        let ack = |status: NTSTATUS| {
            let mut p = CF_OPERATION_PARAMETERS::default();
            p.Anonymous.AckRename = CF_OPERATION_PARAMETERS_0_6 { Flags: CF_OPERATION_ACK_RENAME_FLAG_NONE, CompletionStatus: status };
            let _ = req.execute(CF_OPERATION_TYPE_ACK_RENAME, &mut p);
        };
        let Some(e) = entry.filter(|e| !e.id.is_empty()) else { return ack(STATUS_SUCCESS) };
        // Only a new name in the same folder: the drive's API here has no move (the file manager
        // copies and deletes instead).
        if !both_in || from.parent() != to.parent() {
            return ack(STATUS_ACCESS_DENIED);
        }
        let name = to.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        match shared.rt.block_on(shared.cloud.rename(&shared.account, &e.id, &name)) {
            Ok(renamed) => {
                ack(STATUS_SUCCESS);
                // (Dropbox's ids change with names: the placeholder learns its new one)
                let target = drive_path(&shared, &to);
                std::thread::sleep(Duration::from_millis(500));
                if let Err(err) = update_identity(&target, &renamed) {
                    tracing::debug!("cloud drive: new identity for {}: {err:#}", name);
                }
            }
            Err(err) => {
                tracing::warn!("cloud drive: renaming {} failed: {err:#}", e.name);
                ack(STATUS_UNSUCCESSFUL);
            }
        }
    });
}

unsafe extern "system" fn on_closed(info: *const CF_CALLBACK_INFO, _params: *const CF_CALLBACK_PARAMETERS) {
    let info = unsafe { &*info };
    let shared = unsafe { shared_of(info) };
    let path = drive_path(&shared, &path_of(info));
    let rt = shared.rt.clone();
    // A moment later (the program may open it again at once), its data goes back to the drive.
    rt.spawn_blocking(move || {
        std::thread::sleep(Duration::from_secs(3));
        give_back(&path);
    });
}

/// A path the filter gives (from the volume's root, "\Users\...") as one to open.
fn drive_path(shared: &Shared, normalized: &Path) -> PathBuf {
    if normalized.is_absolute() && normalized.components().next().is_some_and(|c| matches!(c, std::path::Component::Prefix(_))) {
        return normalized.to_owned();
    }
    // the sync root's drive letter in front
    let drive: PathBuf = shared.root.components().take(1).collect();
    let mut p = drive.into_os_string();
    p.push(normalized.as_os_str());
    PathBuf::from(p)
}

// ---- Placeholders on disk -------------------------------------------------------------------

struct Placeholder {
    in_sync: bool,
    pinned: bool,
    entry: Option<Entry>,
}

fn open(path: &Path, write: bool) -> Option<HANDLE> {
    let access = if write { FILE_GENERIC_READ.0 | FILE_WRITE_ATTRIBUTES.0 } else { FILE_GENERIC_READ.0 };
    unsafe {
        CreateFileW(
            PCWSTR(wide(path).as_ptr()),
            access,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            None,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            None,
        )
        .ok()
    }
}

/// A file's placeholder state; None: not a placeholder (new here) or not there.
fn placeholder(path: &Path) -> Option<Placeholder> {
    let handle = open(path, false)?;
    let mut buf = vec![0u8; 4096 + 64];
    let got = unsafe {
        CfGetPlaceholderInfo(handle, CF_PLACEHOLDER_INFO_BASIC, buf.as_mut_ptr() as *mut c_void, buf.len() as u32, None)
    };
    unsafe {
        let _ = CloseHandle(handle);
    }
    got.ok()?;
    let info = unsafe { &*(buf.as_ptr() as *const CF_PLACEHOLDER_BASIC_INFO) };
    let id_ptr = unsafe { buf.as_ptr().add(std::mem::offset_of!(CF_PLACEHOLDER_BASIC_INFO, FileIdentity)) };
    Some(Placeholder {
        in_sync: info.InSyncState == CF_IN_SYNC_STATE_IN_SYNC,
        pinned: info.PinState == CF_PIN_STATE_PINNED,
        entry: entry_of(id_ptr as *const c_void, info.FileIdentityLength),
    })
}

fn update_identity(path: &Path, e: &Entry) -> Result<()> {
    let handle = open(path, true).ok_or_else(|| anyhow!("can't open {}", path.display()))?;
    let id = identity(e);
    let meta = metadata(e);
    let res = unsafe {
        CfUpdatePlaceholder(handle, Some(&meta), Some(id.as_ptr() as *const c_void), id.len() as u32, None, CF_UPDATE_FLAG_MARK_IN_SYNC, None, None)
    };
    unsafe {
        let _ = CloseHandle(handle);
    }
    res.map_err(|e| anyhow!(e))
}

/// Gives a closed file's data back to the drive (the placeholder stays), unless it is to be kept
/// on this device, or isn't sent up yet, or is open again.
fn give_back(path: &Path) {
    let Some(info) = placeholder(path) else { return };
    if info.pinned || !info.in_sync || info.entry.as_ref().is_none_or(|e| e.folder) {
        return;
    }
    let wpath = wide(path);
    let Ok(protected) = (unsafe { CfOpenFileWithOplock(PCWSTR(wpath.as_ptr()), CF_OPEN_FILE_FLAG_EXCLUSIVE | CF_OPEN_FILE_FLAG_WRITE_ACCESS) }) else {
        return; // (open elsewhere: next time it closes)
    };
    unsafe {
        let handle = CfGetWin32HandleFromProtectedHandle(protected);
        if let Err(e) = CfDehydratePlaceholder(handle, 0, -1, CF_DEHYDRATE_FLAG_NONE, None) {
            tracing::debug!("cloud drive: giving back {}: {e}", path.display());
        }
        CfCloseHandle(protected);
    }
}

// ---- New and changed files ------------------------------------------------------------------

/// Watches the sync root; what changed is looked at once it has settled for a moment.
fn watch(shared: Arc<Shared>) {
    let Some(dir) = (unsafe {
        CreateFileW(
            PCWSTR(wide(&shared.root).as_ptr()),
            FILE_LIST_DIRECTORY.0,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            None,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            None,
        )
        .ok()
    }) else {
        tracing::warn!("cloud drive: can't watch {}", shared.root.display());
        return;
    };
    let pending: Arc<Mutex<HashMap<PathBuf, Instant>>> = Arc::default();
    // The settled ones, every second, on a thread of their own.
    {
        let (pending, shared) = (pending.clone(), shared.clone());
        std::thread::spawn(move || {
            while !shared.stop.load(Ordering::SeqCst) {
                std::thread::sleep(Duration::from_secs(1));
                let ready: Vec<PathBuf> = {
                    let mut p = pending.lock().unwrap();
                    let ready: Vec<PathBuf> =
                        p.iter().filter(|(_, at)| at.elapsed() >= Duration::from_secs(2)).map(|(k, _)| k.clone()).collect();
                    for r in &ready {
                        p.remove(r);
                    }
                    ready
                };
                // folders first (a file in a new folder needs the folder on the drive)
                let mut ready = ready;
                ready.sort_by_key(|p| p.components().count());
                for path in ready {
                    if let Err(e) = settle(&shared, &path) {
                        tracing::warn!("cloud drive: sending {} failed: {e:#}", path.display());
                        // tried again later (the file may be in use)
                        pending.lock().unwrap().insert(path, Instant::now() + Duration::from_secs(10));
                    }
                }
            }
        });
    }
    let mut buf = vec![0u8; 64 * 1024];
    while !shared.stop.load(Ordering::SeqCst) {
        let mut got = 0u32;
        let ok = unsafe {
            ReadDirectoryChangesW(
                dir,
                buf.as_mut_ptr() as *mut c_void,
                buf.len() as u32,
                true,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                Some(&mut got),
                None,
                None,
            )
        };
        if ok.is_err() {
            break;
        }
        let mut at = 0usize;
        while (got as usize) > at {
            let n = unsafe { &*(buf.as_ptr().add(at) as *const FILE_NOTIFY_INFORMATION) };
            let name = unsafe { std::slice::from_raw_parts(n.FileName.as_ptr(), n.FileNameLength as usize / 2) };
            let path = shared.root.join(std::ffi::OsString::from_wide(name));
            pending.lock().unwrap().insert(path, Instant::now());
            if n.NextEntryOffset == 0 {
                break;
            }
            at += n.NextEntryOffset as usize;
        }
    }
    unsafe {
        let _ = CloseHandle(dir);
    }
}

/// Sends a new or changed file or folder up and marks it in sync.
fn settle(shared: &Shared, path: &Path) -> Result<()> {
    let Ok(meta) = std::fs::metadata(path) else { return Ok(()) }; // (gone again)
    let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    // Office's and the like's temporary files stay here.
    if name.starts_with("~$") || name.ends_with(".tmp") || name.eq_ignore_ascii_case("desktop.ini") {
        return Ok(());
    }
    let state = placeholder(path);
    if state.as_ref().is_some_and(|s| s.in_sync) {
        return Ok(()); // (placed by the drive, or sent already)
    }
    let parent = path.parent().ok_or_else(|| anyhow!("no folder"))?;
    let folder = if parent == shared.root {
        String::new()
    } else {
        match placeholder(parent).and_then(|p| p.entry) {
            Some(e) => e.id,
            None => bail!("its folder isn't on the drive yet"),
        }
    };
    let quiet: Progress = Arc::new(|_, _| {});
    let (rt, cloud, account) = (&shared.rt, &shared.cloud, &shared.account);
    let sent = if meta.is_dir() {
        if state.is_some() {
            return Ok(()); // (a folder changed: its files say what)
        }
        rt.block_on(cloud.create_folder(account, &folder, &name))?
    } else {
        let old = state.and_then(|s| s.entry).filter(|e| !e.id.is_empty());
        let mut new = rt.block_on(cloud.upload(account, &folder, path, quiet))?;
        if let Some(old) = &old
            && old.id != new.id
        {
            rt.block_on(cloud.delete(account, &old.id))?;
        }
        if new.name != name {
            new = rt.block_on(cloud.rename(account, &new.id, &name))?;
        }
        new
    };
    let handle = open(path, true).ok_or_else(|| anyhow!("can't open it"))?;
    let id = identity(&sent);
    let res = unsafe {
        if placeholder(path).is_some() {
            CfUpdatePlaceholder(handle, None, Some(id.as_ptr() as *const c_void), id.len() as u32, None, CF_UPDATE_FLAG_MARK_IN_SYNC, None, None)
        } else {
            let flags = if meta.is_dir() {
                CF_CONVERT_FLAG_MARK_IN_SYNC | CF_CONVERT_FLAG_ALWAYS_FULL
            } else {
                CF_CONVERT_FLAG_MARK_IN_SYNC
            };
            CfConvertToPlaceholder(handle, Some(id.as_ptr() as *const c_void), id.len() as u32, flags, None, None)
        }
    };
    unsafe {
        let _ = CloseHandle(handle);
    }
    res.map_err(|e| anyhow!(e))?;
    if !meta.is_dir() {
        give_back(path);
    }
    Ok(())
}

// ---- Explorer's navigation pane --------------------------------------------------------------

/// A GUID of the account's own (the same each time: it is how the entry is found again).
fn pane_guid(account: &str) -> String {
    let d = md5::compute(format!("airlink-drive:{account}").as_bytes()).0;
    format!(
        "{{{:02X}{:02X}{:02X}{:02X}-{:02X}{:02X}-4{:01X}{:02X}-{:02X}{:02X}-{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}}}",
        d[0], d[1], d[2], d[3], d[4], d[5], d[6] & 0x0f, d[7], (d[8] & 0x3f) | 0x80, d[9], d[10], d[11], d[12], d[13], d[14], d[15]
    )
}

fn reg(args: &[&str]) -> bool {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    std::process::Command::new("reg").args(args).creation_flags(CREATE_NO_WINDOW).status().is_ok_and(|s| s.success())
}

/// The drive in Explorer's navigation pane (as OneDrive is): a shell folder of the current user's
/// pointing at the sync root.
pub(crate) fn add_to_pane(path: &Path, label: &str, account: &str) {
    let guid = pane_guid(account);
    let clsid = format!(r"HKCU\Software\Classes\CLSID\{guid}");
    let target = path.to_string_lossy();
    let icon = std::env::current_exe().map(|p| format!("{},0", p.display())).unwrap_or_default();
    let ok = reg(&["add", &clsid, "/ve", "/d", label, "/f"])
        && reg(&["add", &format!(r"{clsid}\DefaultIcon"), "/ve", "/d", &icon, "/f"])
        && reg(&["add", &clsid, "/v", "System.IsPinnedToNameSpaceTree", "/t", "REG_DWORD", "/d", "1", "/f"])
        && reg(&["add", &clsid, "/v", "SortOrderIndex", "/t", "REG_DWORD", "/d", "66", "/f"])
        && reg(&["add", &format!(r"{clsid}\InProcServer32"), "/ve", "/t", "REG_EXPAND_SZ", "/d", r"%SystemRoot%\system32\shell32.dll", "/f"])
        && reg(&["add", &format!(r"{clsid}\Instance"), "/v", "CLSID", "/d", "{0E5AAE11-A475-4c5b-AB00-C66DE400274E}", "/f"])
        && reg(&["add", &format!(r"{clsid}\Instance\InitPropertyBag"), "/v", "Attributes", "/t", "REG_DWORD", "/d", "17", "/f"])
        && reg(&["add", &format!(r"{clsid}\Instance\InitPropertyBag"), "/v", "TargetFolderPath", "/d", &target, "/f"])
        && reg(&["add", &format!(r"{clsid}\ShellFolder"), "/v", "FolderValueFlags", "/t", "REG_DWORD", "/d", "40", "/f"])
        && reg(&["add", &format!(r"{clsid}\ShellFolder"), "/v", "Attributes", "/t", "REG_DWORD", "/d", "4034920525", "/f"])
        && reg(&["add", &format!(r"HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace\{guid}"), "/ve", "/d", label, "/f"])
        && reg(&["add", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel", "/v", &guid, "/t", "REG_DWORD", "/d", "1", "/f"]);
    if !ok {
        tracing::warn!("cloud drive: Explorer's navigation pane entry wasn't added");
    }
    refresh_shell();
}

pub(crate) fn remove_from_pane(account: &str) {
    let guid = pane_guid(account);
    reg(&["delete", &format!(r"HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace\{guid}"), "/f"]);
    reg(&["delete", r"HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel", "/v", &guid, "/f"]);
    reg(&["delete", &format!(r"HKCU\Software\Classes\CLSID\{guid}"), "/f"]);
    refresh_shell();
}

fn refresh_shell() {
    use windows::Win32::UI::Shell::{SHCNE_ASSOCCHANGED, SHCNF_IDLIST, SHChangeNotify};
    unsafe { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, None, None) };
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_and_guids() {
        assert_eq!(windows_name("a/b:c?.  "), "a∕b꞉c？");
        assert_eq!(pane_guid("gdrive:1"), pane_guid("gdrive:1"));
        assert_ne!(pane_guid("gdrive:1"), pane_guid("gdrive:2"));
        assert_eq!(pane_guid("x").len(), 38);
    }
}
