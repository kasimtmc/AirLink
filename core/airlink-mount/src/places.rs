//! A mounted drive's place in the file managers' sidebars, and its removal: KDE's
//! `~/.local/share/user-places.xbel` (Dolphin, KDE's file dialogs; they watch the file) and GTK's
//! `~/.config/gtk-3.0/bookmarks` (GNOME Files, GTK's dialogs). Each of AirLink's is marked with the
//! account, so only those are ever taken out.

use std::path::{Path, PathBuf};

fn data_home() -> Option<PathBuf> {
    std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".local/share")))
}

fn config_home() -> Option<PathBuf> {
    std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
}

/// file:// URL of a path, its bytes outside the unreserved set %-escaped.
fn file_url(path: &Path) -> String {
    use std::os::unix::ffi::OsStrExt;
    let mut url = String::from("file://");
    for &b in path.as_os_str().as_bytes() {
        if b.is_ascii_alphanumeric() || b"/-._~".contains(&b) {
            url.push(b as char);
        } else {
            url.push_str(&format!("%{b:02X}"));
        }
    }
    url
}

fn xml_escape(s: &str) -> String {
    s.replace('&', "&amp;")
        .replace('<', "&lt;")
        .replace('>', "&gt;")
        .replace('"', "&quot;")
}

fn marker(account: &str) -> String {
    format!("airlink-drive:{}", xml_escape(account))
}

/// Writes a file through a temporary one beside it, so a reader never sees half of it.
fn replace(path: &Path, text: &str) -> std::io::Result<()> {
    let tmp = path.with_extension("airlink-tmp");
    std::fs::write(&tmp, text)?;
    std::fs::rename(&tmp, path)
}

pub(crate) fn add(path: &Path, label: &str, account: &str) {
    remove(account); // (one left from an AirLink that ended without taking it out)
    if let Some(dir) = data_home() {
        let file = dir.join("user-places.xbel");
        if let Err(e) = add_kde(&file, path, label, account) {
            tracing::warn!("adding the drive to {}: {e}", file.display());
        }
    }
    if let Some(dir) = config_home() {
        let file = dir.join("gtk-3.0").join("bookmarks");
        let line = format!("{} {label}\n", file_url(path));
        let mut text = std::fs::read_to_string(&file).unwrap_or_default();
        if !text.is_empty() && !text.ends_with('\n') {
            text.push('\n');
        }
        text.push_str(&line);
        let _ = std::fs::create_dir_all(file.parent().unwrap());
        if let Err(e) = replace(&file, &text) {
            tracing::warn!("adding the drive to {}: {e}", file.display());
        }
        remember_gtk(account, &line);
    }
}

fn add_kde(file: &Path, path: &Path, label: &str, account: &str) -> std::io::Result<()> {
    let block = format!(
        concat!(
            " <bookmark href=\"{url}\">\n",
            "  <title>{title}</title>\n",
            "  <info>\n",
            "   <metadata owner=\"http://freedesktop.org\">\n",
            "    <bookmark:icon name=\"folder-cloud\"/>\n",
            "   </metadata>\n",
            "   <metadata owner=\"http://www.kde.org\">\n",
            "    <ID>{id}</ID>\n",
            "    <isSystemItem>false</isSystemItem>\n",
            "   </metadata>\n",
            "  </info>\n",
            " </bookmark>\n"
        ),
        url = xml_escape(&file_url(path)),
        title = xml_escape(label),
        id = marker(account),
    );
    let text = match std::fs::read_to_string(file) {
        Ok(t) if t.contains("</xbel>") => {
            let at = t.rfind("</xbel>").unwrap();
            format!("{}{}{}", &t[..at], block, &t[at..])
        }
        // No places file yet: KDE writes its defaults next to this as it first opens it.
        _ => format!(
            concat!(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n",
                "<!DOCTYPE xbel>\n",
                "<xbel xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\" ",
                "xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\" ",
                "xmlns:kdepriv=\"http://www.kde.org/kdepriv\">\n{}</xbel>\n"
            ),
            block
        ),
    };
    if let Some(dir) = file.parent() {
        std::fs::create_dir_all(dir)?;
    }
    replace(file, &text)
}

pub(crate) fn remove(account: &str) {
    if let Some(dir) = data_home() {
        let file = dir.join("user-places.xbel");
        if let Ok(text) = std::fs::read_to_string(&file)
            && let Some(out) = without_kde(&text, &marker(account))
            && let Err(e) = replace(&file, &out)
        {
            tracing::warn!("removing the drive from {}: {e}", file.display());
        }
    }
    if let Some(dir) = config_home() {
        let file = dir.join("gtk-3.0").join("bookmarks");
        if let Some(line) = forget_gtk(account)
            && let Ok(text) = std::fs::read_to_string(&file)
            && text.contains(&line)
        {
            let _ = replace(&file, &text.replacen(&line, "", 1));
        }
    }
}

/// The places file without the bookmark holding `id` (None: it has none).
fn without_kde(text: &str, id: &str) -> Option<String> {
    let at = text.find(&format!("<ID>{id}</ID>"))?;
    let start = text[..at].rfind("<bookmark ")?;
    let end = at + text[at..].find("</bookmark>")? + "</bookmark>".len();
    // the whole lines it takes
    let start = text[..start].rfind('\n').map_or(0, |i| i + 1);
    let end = text[end..].find('\n').map_or(text.len(), |i| end + i + 1);
    Some(format!("{}{}", &text[..start], &text[end..]))
}

// GTK's bookmarks have no room for a mark: the line added is remembered beside AirLink's runtime
// files, so the same line is the one taken out.
fn gtk_note(account: &str) -> Option<PathBuf> {
    let base = std::env::var_os("XDG_RUNTIME_DIR").map(PathBuf::from)?;
    let safe: String = account
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '_' })
        .collect();
    Some(
        base.join("airlink")
            .join("drives")
            .join(format!(".gtk-{safe}")),
    )
}

fn remember_gtk(account: &str, line: &str) {
    if let Some(note) = gtk_note(account) {
        let _ = std::fs::write(note, line);
    }
}

fn forget_gtk(account: &str) -> Option<String> {
    let note = gtk_note(account)?;
    let line = std::fs::read_to_string(&note).ok()?;
    let _ = std::fs::remove_file(&note);
    Some(line)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn urls() {
        assert_eq!(
            file_url(Path::new("/run/user/1000/a b/OneDrive (x@y.z)")),
            "file:///run/user/1000/a%20b/OneDrive%20%28x%40y.z%29"
        );
    }

    #[test]
    fn kde_round_trip() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("user-places.xbel");
        let original = "<?xml version=\"1.0\"?>\n<xbel>\n <bookmark href=\"file:///home\">\n  <title>Home</title>\n </bookmark>\n</xbel>\n";
        std::fs::write(&file, original).unwrap();
        add_kde(
            &file,
            Path::new("/run/d/OneDrive (a@b)"),
            "OneDrive (a@b)",
            "onedrive:1",
        )
        .unwrap();
        let with = std::fs::read_to_string(&file).unwrap();
        assert!(
            with.contains("<title>OneDrive (a@b)</title>")
                && with.contains("airlink-drive:onedrive:1")
        );
        assert_eq!(without_kde(&with, &marker("onedrive:1")).unwrap(), original);
        assert_eq!(without_kde(original, &marker("onedrive:1")), None);
    }
}
