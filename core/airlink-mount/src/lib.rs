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
#[cfg(windows)]
mod win;

/// Whether drives can be mounted here (Linux, with FUSE; Windows 10 1709 and later, with the
/// Cloud Files API).
pub fn supported() -> bool {
    #[cfg(target_os = "linux")]
    {
        Path::new("/dev/fuse").exists()
            && ["/usr/bin/fusermount3", "/bin/fusermount3", "/usr/bin/fusermount", "/bin/fusermount"]
                .iter()
                .any(|p| Path::new(p).exists())
    }
    #[cfg(windows)]
    {
        let system = std::env::var_os("SystemRoot").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(r"C:\Windows"));
        system.join("System32").join("cldapi.dll").exists()
    }
    #[cfg(not(any(target_os = "linux", windows)))]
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
    #[cfg(windows)]
    session: win::Session,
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
        #[cfg(windows)]
        {
            let label = label(&info);
            let path = mount_dir()?.join(&label);
            let session = win::mount(self.cloud.clone(), self.rt.clone(), account, &path, &label)?;
            win::add_to_pane(&path, &label, account);
            self.live.lock().unwrap().push(Live { account: account.to_owned(), path: path.clone(), session });
            self.save();
            Ok(path)
        }
        #[cfg(not(any(target_os = "linux", windows)))]
        {
            let _ = info;
            bail!("bu sistemde sürücü bağlanamıyor")
        }
    }

    /// Unmounts an account's drive (nothing if it isn't mounted). Windows: its folder goes too,
    /// refused while something in it hasn't been sent up yet.
    pub fn unmount(&self, account: &str) -> Result<()> {
        #[cfg(windows)]
        if let Some(path) = self.live.lock().unwrap().iter().find(|l| l.account == account).map(|l| l.path.clone())
            && let Some(unsent) = win::first_unsent(&path)
        {
            bail!("gönderilmemiş bir değişiklik var: {}", unsent.display());
        }
        let taken = {
            let mut live = self.live.lock().unwrap();
            live.iter().position(|l| l.account == account).map(|i| live.remove(i))
        };
        if let Some(l) = taken {
            #[cfg(target_os = "linux")]
            {
                places::remove(account);
                let path = l.path.clone();
                drop(l); // (the session's end unmounts it)
                let _ = std::fs::remove_dir(&path);
            }
            #[cfg(windows)]
            {
                win::remove_from_pane(account);
                win::forget(l.session, &l.path);
            }
        }
        self.save();
        Ok(())
    }

    /// Unmounts them all without forgetting them (AirLink quitting): they come back as it starts.
    /// (Windows: the folder and its place in Explorer stay; its files wait for AirLink.)
    pub fn shutdown(&self) {
        let all: Vec<Live> = std::mem::take(&mut *self.live.lock().unwrap());
        for l in all {
            #[cfg(target_os = "linux")]
            {
                places::remove(&l.account);
                let path = l.path.clone();
                drop(l);
                let _ = std::fs::remove_dir(&path);
            }
            #[cfg(not(target_os = "linux"))]
            drop(l);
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

/// RFC 3339 ("2026-11-29T12:34:56Z", with fractions or an offset) as a time.
pub(crate) fn parse_time(s: &str) -> Option<std::time::SystemTime> {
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
        .map(|s| std::time::UNIX_EPOCH + std::time::Duration::from_secs(s))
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
#[cfg(any(target_os = "linux", windows))]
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

/// Windows: the sync roots are in the user's folder, as OneDrive's (Cloud Files needs NTFS).
#[cfg(windows)]
fn mount_dir() -> Result<PathBuf> {
    let home = std::env::var_os("USERPROFILE").map(PathBuf::from).ok_or_else(|| anyhow::anyhow!("no user folder"))?;
    let dir = home.join("AirLink");
    std::fs::create_dir_all(&dir)?;
    Ok(dir)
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
