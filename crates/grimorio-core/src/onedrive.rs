//! One desktop process owns one active library. Keep its on-disk references
//! stable while resolving the OneDrive root separately on each Windows PC.
use std::sync::OnceLock;

struct Mapping {
    stored: String,
    local: String,
}
static ACTIVE: OnceLock<Mapping> = OnceLock::new();

pub fn configure(stored: String, local: String) -> bool {
    ACTIVE.set(Mapping { stored, local }).is_ok()
}

fn replace_root(path: &str, from: &str, to: &str) -> Option<String> {
    if from == to || from.is_empty() {
        return None;
    }
    let suffix = path.strip_prefix(from)?;
    if (!suffix.is_empty() && !suffix.starts_with(['/', '\\']))
        || suffix.split(['/', '\\']).any(|s| s == "..")
    {
        return None;
    }
    Some(format!("{to}{suffix}"))
}

pub(crate) fn stored(path: &str) -> Option<String> {
    let m = ACTIVE.get()?;
    replace_root(path, &m.local, &m.stored)
}

pub(crate) fn resolve(path: String) -> String {
    if let Some(m) = ACTIVE.get() {
        if let Some(local) = replace_root(&path, &m.stored, &m.local) {
            return local;
        }
    }
    path
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn preserves_relative_paths_and_separators() {
        let a = r"C:\Users\A\OneDrive";
        let b = r"D:\云盘";
        for tail in [r"\本地资源库\视频.mp4", r"\本地资源库\", ""] {
            let resolved = replace_root(&format!("{a}{tail}"), a, b).unwrap();
            assert_eq!(resolved, format!("{b}{tail}"));
            assert_eq!(replace_root(&resolved, b, a).unwrap(), format!("{a}{tail}"));
        }
        assert!(replace_root(&format!("{a}Extra\\x"), a, b).is_none());
        assert!(replace_root(&format!("{a}\\..\\x"), a, b).is_none());
    }
}
