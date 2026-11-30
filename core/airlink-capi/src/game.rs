//! The game being played on this computer, for the phone's gamepad: its Steam app id, its name,
//! and the colours of its cover, which the phone paints the gamepad with (no picture leaves the
//! computer; only a few colours do). Steam's own files: the games it runs carry `SteamAppId`, and
//! its library cache keeps their covers.

#[cfg(target_os = "linux")]
mod imp {
    use std::path::{Path, PathBuf};

    use serde_json::{Value, json};

    fn steam_roots() -> Vec<PathBuf> {
        let Some(home) = std::env::var_os("HOME").map(PathBuf::from) else { return vec![] };
        [".local/share/Steam", ".steam/steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam"]
            .iter()
            .map(|p| home.join(p))
            .filter(|p| p.is_dir())
            .collect()
    }

    /// The newest of this user's processes Steam started a game in: its app id.
    fn running_app() -> Option<u64> {
        let uid = unsafe { libc::getuid() };
        let mut best: Option<(u64, u64)> = None; // (start time, app id)
        for e in std::fs::read_dir("/proc").ok()?.flatten() {
            let path = e.path();
            if !e.file_name().to_string_lossy().bytes().all(|b| b.is_ascii_digit()) {
                continue;
            }
            use std::os::unix::fs::MetadataExt;
            if std::fs::metadata(&path).map(|m| m.uid()).ok() != Some(uid) {
                continue;
            }
            let Ok(env) = std::fs::read(path.join("environ")) else { continue };
            let Some(id) = env
                .split(|b| *b == 0)
                .find_map(|v| v.strip_prefix(b"SteamAppId=").or_else(|| v.strip_prefix(b"SteamGameId=")))
                .and_then(|v| std::str::from_utf8(v).ok()?.parse::<u64>().ok())
            else {
                continue;
            };
            // (0 and Steam's own: not a game)
            if id == 0 || id == 769 || id > u32::MAX as u64 {
                continue;
            }
            // When it started: field 22 of stat, after the command's closing parenthesis.
            let start = std::fs::read_to_string(path.join("stat"))
                .ok()
                .and_then(|s| s.rsplit_once(')').map(|(_, rest)| rest.to_owned()))
                .and_then(|rest| rest.split_whitespace().nth(19).and_then(|v| v.parse::<u64>().ok()))
                .unwrap_or(0);
            if best.is_none_or(|(t, _)| start > t) {
                best = Some((start, id));
            }
        }
        best.map(|(_, id)| id)
    }

    fn name_of(id: u64) -> String {
        for root in steam_roots() {
            let mut libraries = vec![root.join("steamapps")];
            if let Ok(vdf) = std::fs::read_to_string(root.join("steamapps/libraryfolders.vdf")) {
                for line in vdf.lines() {
                    let line = line.trim();
                    if let Some(rest) = line.strip_prefix("\"path\"") {
                        let p = rest.trim().trim_matches('"').replace("\\\\", "\\");
                        libraries.push(PathBuf::from(p).join("steamapps"));
                    }
                }
            }
            for lib in libraries {
                if let Ok(acf) = std::fs::read_to_string(lib.join(format!("appmanifest_{id}.acf"))) {
                    for line in acf.lines() {
                        if let Some(rest) = line.trim().strip_prefix("\"name\"") {
                            return rest.trim().trim_matches('"').to_owned();
                        }
                    }
                }
            }
        }
        String::new()
    }

    /// The largest picture Steam keeps of the game (a cover, a header), if any.
    fn cover(id: u64) -> Option<PathBuf> {
        let mut best: Option<(u64, PathBuf)> = None;
        fn walk(dir: &Path, best: &mut Option<(u64, PathBuf)>) {
            let Ok(entries) = std::fs::read_dir(dir) else { return };
            for e in entries.flatten() {
                let p = e.path();
                if p.is_dir() {
                    walk(&p, best);
                } else if matches!(p.extension().and_then(|x| x.to_str()), Some("jpg" | "png")) {
                    if let Ok((w, h)) = image::image_dimensions(&p) {
                        let area = w as u64 * h as u64;
                        // (an icon is no cover)
                        if w >= 120 && h >= 120 && best.as_ref().is_none_or(|(a, _)| area > *a) {
                            *best = Some((area, p));
                        }
                    }
                }
            }
        }
        for root in steam_roots() {
            walk(&root.join("appcache/librarycache").join(id.to_string()), &mut best);
            // (older Steam: the files side by side, named by the id)
            for name in [format!("{id}_library_600x900.jpg"), format!("{id}_header.jpg")] {
                let p = root.join("appcache/librarycache").join(name);
                if let Ok((w, h)) = image::image_dimensions(&p) {
                    let area = w as u64 * h as u64;
                    if best.as_ref().is_none_or(|(a, _)| area > *a) {
                        best = Some((area, p));
                    }
                }
            }
        }
        best.map(|(_, p)| p)
    }

    /// A picture's main colours (k-means over a small copy), the most vivid first; a few grey
    /// ones are left for the background.
    pub(crate) fn palette(path: &Path) -> Vec<[u8; 3]> {
        let Ok(img) = image::open(path) else { return vec![] };
        let small = img.thumbnail(64, 64).to_rgb8();
        let pixels: Vec<[f32; 3]> = small.pixels().map(|p| [p[0] as f32, p[1] as f32, p[2] as f32]).collect();
        if pixels.is_empty() {
            return vec![];
        }
        let k = 6;
        let mut centers: Vec<[f32; 3]> = (0..k).map(|i| pixels[i * pixels.len() / k]).collect();
        let mut counts = vec![0usize; k];
        for _ in 0..12 {
            let mut sums = vec![[0f32; 3]; k];
            counts = vec![0; k];
            for p in &pixels {
                let (best, _) = centers
                    .iter()
                    .enumerate()
                    .map(|(i, c)| (i, (0..3).map(|j| (p[j] - c[j]).powi(2)).sum::<f32>()))
                    .fold((0, f32::MAX), |a, b| if b.1 < a.1 { b } else { a });
                for j in 0..3 {
                    sums[best][j] += p[j];
                }
                counts[best] += 1;
            }
            for i in 0..k {
                if counts[i] > 0 {
                    centers[i] = [sums[i][0] / counts[i] as f32, sums[i][1] / counts[i] as f32, sums[i][2] / counts[i] as f32];
                }
            }
        }
        let vivid = |c: &[f32; 3]| {
            let (mx, mn) = (c[0].max(c[1]).max(c[2]), c[0].min(c[1]).min(c[2]));
            (mx - mn) / 255.0 * 0.7 + mx / 255.0 * 0.3
        };
        let mut found: Vec<([f32; 3], f32)> =
            (0..k).filter(|&i| counts[i] * 40 >= pixels.len()).map(|i| (centers[i], vivid(&centers[i]) * (counts[i] as f32).sqrt())).collect();
        found.sort_by(|a, b| b.1.total_cmp(&a.1));
        found.iter().map(|(c, _)| [c[0] as u8, c[1] as u8, c[2] as u8]).collect()
    }

    /// What the painting takes from a cover without showing it: the mean colour of each of 8 × 5
    /// cells (too coarse to make the cover out), and its mood: warm (−1 cold … 1 warm), saturation
    /// and contrast (0–1), and the angle its lines mostly run at (degrees, 0 across, 90 down).
    pub(crate) fn inspiration(path: &Path) -> Option<(Vec<[u8; 3]>, [f32; 4])> {
        let img = image::open(path).ok()?;
        let grid_img = img.resize_exact(8, 5, image::imageops::FilterType::Triangle).to_rgb8();
        let grid = grid_img.pixels().map(|p| [p[0], p[1], p[2]]).collect();
        let small = img.thumbnail(96, 96).to_rgb8();
        let (w, h) = small.dimensions();
        let (mut warm, mut sat, mut lum_sum, mut lum_sq) = (0f32, 0f32, 0f32, 0f32);
        let lum = |x: u32, y: u32| {
            let p = small.get_pixel(x, y);
            0.299 * p[0] as f32 + 0.587 * p[1] as f32 + 0.114 * p[2] as f32
        };
        for p in small.pixels() {
            let (r, g, b) = (p[0] as f32 / 255.0, p[1] as f32 / 255.0, p[2] as f32 / 255.0);
            let (mx, mn) = (r.max(g).max(b), r.min(g).min(b));
            warm += r - b;
            sat += if mx > 0.0 { (mx - mn) / mx } else { 0.0 };
            let l = 0.299 * r + 0.587 * g + 0.114 * b;
            lum_sum += l;
            lum_sq += l * l;
        }
        let n = (w * h) as f32;
        let mean = lum_sum / n;
        let contrast = ((lum_sq / n - mean * mean).max(0.0)).sqrt() * 2.0;
        // The lines' direction: the gradients' angles, doubled (a line has no way), averaged.
        let (mut cx, mut cy) = (0f32, 0f32);
        for y in 1..h - 1 {
            for x in 1..w - 1 {
                let gx = lum(x + 1, y) - lum(x - 1, y);
                let gy = lum(x, y + 1) - lum(x, y - 1);
                let m = gx * gx + gy * gy;
                let a = gy.atan2(gx) * 2.0;
                cx += m * a.cos();
                cy += m * a.sin();
            }
        }
        // (the gradient is across a line: the line runs a quarter turn from it)
        let angle = (cy.atan2(cx) / 2.0).to_degrees() + 90.0;
        Some((grid, [(warm / n).clamp(-1.0, 1.0), sat / n, contrast.min(1.0), angle.rem_euclid(180.0)]))
    }

    pub fn current() -> Value {
        let Some(id) = running_app() else { return json!({ "app": 0 }) };
        let hex = |c: &[u8; 3]| format!("#{:02x}{:02x}{:02x}", c[0], c[1], c[2]);
        let path = cover(id);
        let colors: Vec<String> = path.as_ref().map(|p| palette(p)).unwrap_or_default().iter().map(hex).collect();
        let mut out = json!({ "app": id, "name": name_of(id), "colors": colors });
        if let Some((grid, [warm, sat, contrast, angle])) = path.as_ref().and_then(|p| inspiration(p)) {
            out["grid"] = json!(grid.iter().map(hex).collect::<Vec<_>>());
            out["mood"] = json!({ "warm": warm, "sat": sat, "contrast": contrast, "angle": angle });
        }
        out
    }

    #[cfg(test)]
    mod tests {
        #[test]
        fn a_cover_gives_colours() {
            let dir = tempfile::tempdir().unwrap();
            let p = dir.path().join("c.png");
            let mut img = image::RgbImage::new(60, 60);
            for (x, _, px) in img.enumerate_pixels_mut() {
                *px = if x < 30 { image::Rgb([220, 30, 40]) } else { image::Rgb([20, 60, 200]) };
            }
            img.save(&p).unwrap();
            let colors = super::palette(&p);
            assert!(colors.len() >= 2, "{colors:?}");
            assert!(colors.iter().any(|c| c[0] > 180 && c[2] < 80));
            assert!(colors.iter().any(|c| c[2] > 160 && c[0] < 60));
            let (grid, mood) = super::inspiration(&p).unwrap();
            assert_eq!(grid.len(), 40);
            assert!(grid[0][0] > 150 && grid[7][2] > 150, "{grid:?}");  // red left, blue right
            // (a vertical edge between them: the line runs down)
            assert!((mood[3] - 90.0).abs() < 20.0, "{mood:?}");
        }
    }
}

#[cfg(not(target_os = "linux"))]
mod imp {
    use serde_json::{Value, json};
    pub fn current() -> Value {
        json!({ "app": 0 })
    }
}

pub use imp::current;
