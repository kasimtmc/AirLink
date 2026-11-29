//! Previews of a mounted drive's pictures and videos for the file managers, without fetching the
//! files: the drive's own small pictures, written into the freedesktop thumbnail cache
//! (`~/.cache/thumbnails/{normal,large,x-large}`, named by the MD5 of the file's URI and stamped
//! with its time and size), where Dolphin, GNOME Files and the rest look before they make one.
//! Their own thumbnailers get no file (`fs::background_reader`), so a file the drive has no
//! picture of shows its icon.
//!
//! A folder's pictures are asked for as it is listed; a thumbnailer opening a file waits for its
//! picture a few seconds, so what the file manager asks for next finds it there.

use std::collections::HashSet;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Condvar, Mutex};
use std::time::Duration;

use airlink_cloud::{Cloud, Entry};
use anyhow::{Context, Result};

/// Files worth a preview, by extension.
pub(crate) fn previewable(name: &str) -> bool {
    let ext = name
        .rsplit_once('.')
        .map(|(_, e)| e.to_ascii_lowercase())
        .unwrap_or_default();
    matches!(
        ext.as_str(),
        "jpg"
            | "jpeg"
            | "png"
            | "gif"
            | "webp"
            | "bmp"
            | "tif"
            | "tiff"
            | "heic"
            | "heif"
            | "avif"
            | "mp4"
            | "m4v"
            | "mov"
            | "mkv"
            | "webm"
            | "avi"
            | "3gp"
            | "wmv"
            | "mpg"
            | "mpeg"
            | "pdf"
    )
}

/// A file to make a preview of: where it is here, the drive's entry, its time as stat(2) shows it.
pub(crate) struct Wanted {
    pub path: PathBuf,
    pub entry: Entry,
    pub mtime: u64,
}

pub(crate) struct Previews {
    cloud: Arc<Cloud>,
    rt: tokio::runtime::Handle,
    account: String,
    /// URIs being made, and those tried this mount (made, or the drive has none).
    state: Mutex<(HashSet<String>, HashSet<String>)>,
    done: Condvar,
    at_once: Arc<tokio::sync::Semaphore>,
}

impl Previews {
    pub(crate) fn new(
        cloud: Arc<Cloud>,
        rt: tokio::runtime::Handle,
        account: &str,
    ) -> Arc<Previews> {
        Arc::new(Previews {
            cloud,
            rt,
            account: account.to_owned(),
            state: Mutex::new((HashSet::new(), HashSet::new())),
            done: Condvar::new(),
            at_once: Arc::new(tokio::sync::Semaphore::new(6)),
        })
    }

    /// Asks for the previews of a folder's files, in the background (only the drive's small
    /// pictures are fetched).
    pub(crate) fn request(self: &Arc<Self>, files: Vec<Wanted>) {
        for w in files {
            let uri = file_uri(&w.path);
            {
                let mut s = self.state.lock().unwrap();
                if s.0.contains(&uri) || s.1.contains(&uri) {
                    continue;
                }
                if cached(&uri, w.mtime) {
                    s.1.insert(uri);
                    continue;
                }
                s.0.insert(uri.clone());
            }
            let me = self.clone();
            self.rt.spawn(async move {
                let _turn = me.at_once.clone().acquire_owned().await;
                if let Err(e) = me.make(&uri, &w).await {
                    tracing::debug!("no preview of {}: {e:#}", w.entry.name);
                }
                let mut s = me.state.lock().unwrap();
                s.0.remove(&uri);
                s.1.insert(uri);
                me.done.notify_all();
            });
        }
    }

    /// Waits (a few seconds at most) for a file's preview being made.
    pub(crate) fn wait(&self, path: &Path) {
        let uri = file_uri(path);
        let s = self.state.lock().unwrap();
        let _ = self
            .done
            .wait_timeout_while(s, Duration::from_secs(6), |s| s.0.contains(&uri));
    }

    async fn make(&self, uri: &str, w: &Wanted) -> Result<()> {
        let Some(bytes) = self.cloud.drive_thumbnail(&self.account, &w.entry).await? else {
            return Ok(()); // (the drive has none: the file manager shows the icon)
        };
        let (uri, mtime, size) = (uri.to_owned(), w.mtime, w.entry.size);
        tokio::task::spawn_blocking(move || write_previews(&bytes, &uri, mtime, size)).await?
    }
}

/// The file's URI as the file managers write it (Qt's and GLib's agree): bytes other than the
/// unreserved ones, the path's sub-delimiters and "/:@" %-escaped, in capitals.
pub(crate) fn file_uri(path: &Path) -> String {
    use std::os::unix::ffi::OsStrExt;
    let mut uri = String::from("file://");
    for &b in path.as_os_str().as_bytes() {
        if b.is_ascii_alphanumeric() || b"-._~!$&'()*+,;=:@/".contains(&b) {
            uri.push(b as char);
        } else {
            uri.push_str(&format!("%{b:02X}"));
        }
    }
    uri
}

fn cache_root() -> Option<PathBuf> {
    std::env::var_os("XDG_CACHE_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".cache")))
        .map(|c| c.join("thumbnails"))
}

/// The sizes the file managers ask for (the spec's folders and their longest sides).
const SIZES: [(&str, u32); 3] = [("normal", 128), ("large", 256), ("x-large", 512)];

fn thumb_path(dir: &str, uri: &str) -> Option<PathBuf> {
    Some(
        cache_root()?
            .join(dir)
            .join(format!("{:x}.png", md5::compute(uri.as_bytes()))),
    )
}

/// Whether a preview for this URI and time is in the cache already.
fn cached(uri: &str, mtime: u64) -> bool {
    let Some(path) = thumb_path("large", uri) else {
        return false;
    };
    let Ok(file) = std::fs::File::open(path) else {
        return false;
    };
    let Ok(reader) = png::Decoder::new(std::io::BufReader::new(file)).read_info() else {
        return false;
    };
    reader
        .info()
        .uncompressed_latin1_text
        .iter()
        .any(|t| t.keyword == "Thumb::MTime" && t.text == mtime.to_string())
}

fn write_previews(bytes: &[u8], uri: &str, mtime: u64, size: u64) -> Result<()> {
    let picture = image::load_from_memory(bytes).context("the drive's picture")?;
    for (dir, side) in SIZES {
        let Some(path) = thumb_path(dir, uri) else {
            continue;
        };
        let fitted = if picture.width().max(picture.height()) > side {
            picture.thumbnail(side, side)
        } else {
            picture.clone()
        };
        let rgba = fitted.to_rgba8();
        let folder = path.parent().unwrap();
        std::fs::create_dir_all(folder)?;
        {
            use std::os::unix::fs::PermissionsExt;
            let _ = std::fs::set_permissions(folder, std::fs::Permissions::from_mode(0o700));
        }
        let tmp = path.with_extension(format!("airlink-{}", std::process::id()));
        {
            let file = std::fs::File::create(&tmp)?;
            let mut enc =
                png::Encoder::new(std::io::BufWriter::new(file), rgba.width(), rgba.height());
            enc.set_color(png::ColorType::Rgba);
            enc.set_depth(png::BitDepth::Eight);
            enc.add_text_chunk("Thumb::URI".into(), uri.into())?;
            enc.add_text_chunk("Thumb::MTime".into(), mtime.to_string())?;
            enc.add_text_chunk("Thumb::Size".into(), size.to_string())?;
            enc.add_text_chunk("Software".into(), "AirLink".into())?;
            let mut w = enc.write_header()?;
            w.write_image_data(rgba.as_raw())?;
            w.finish()?;
        }
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(&tmp, std::fs::Permissions::from_mode(0o600))?;
        }
        std::fs::rename(&tmp, &path)?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn uris_as_file_managers_write_them() {
        assert_eq!(
            file_uri(Path::new(
                "/run/user/1000/airlink/drives/Google Drive (a@b.c)/Ağaç 1.jpg"
            )),
            "file:///run/user/1000/airlink/drives/Google%20Drive%20(a@b.c)/A%C4%9Fa%C3%A7%201.jpg"
        );
    }

    #[test]
    fn previews_written_and_found() {
        let dir = tempfile::tempdir().unwrap();
        // SAFETY: tests in this module run on their own; nothing else reads XDG_CACHE_HOME here.
        unsafe { std::env::set_var("XDG_CACHE_HOME", dir.path()) };
        let mut jpeg = Vec::new();
        image::DynamicImage::new_rgb8(400, 300)
            .write_to(
                &mut std::io::Cursor::new(&mut jpeg),
                image::ImageFormat::Jpeg,
            )
            .unwrap();
        let uri = "file:///x/a.jpg";
        assert!(!cached(uri, 5));
        write_previews(&jpeg, uri, 5, 123).unwrap();
        assert!(cached(uri, 5));
        assert!(!cached(uri, 6));
        let normal = image::open(thumb_path("normal", uri).unwrap()).unwrap();
        assert_eq!((normal.width(), normal.height()), (128, 96));
        let xl = image::open(thumb_path("x-large", uri).unwrap()).unwrap();
        assert_eq!((xl.width(), xl.height()), (400, 300));
    }
}
