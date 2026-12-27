use grimorio_core::import::{self, ImportOptions};
use grimorio_core::{Error, Library, Result};

pub(super) fn identity(url: &str) -> Option<String> {
    let url = url
        .strip_prefix("https://")
        .or_else(|| url.strip_prefix("http://"))?;
    let (host, tail) = url.split_once('/')?;
    let host = host.to_ascii_lowercase();
    let host = host.strip_prefix("www.").unwrap_or(&host);
    let (path, query) = tail.split_once('?').unwrap_or((tail, ""));
    let path = path.split('#').next()?.trim_end_matches('/');
    let parts: Vec<_> = path.split('/').collect();
    let site = |s: &str| host == s || host.ends_with(&format!(".{s}"));
    let get = |key: &str| query.split(['&', '#']).find_map(|v| v.strip_prefix(key));
    let key = match parts.as_slice() {
        ["video", id] if site("bilibili.com") => format!("bili:{id}:{}", get("p=").unwrap_or("1")),
        ["bangumi", "play", id] if site("bilibili.com") => format!("bangumi:{id}"),
        ["video" | "note", id]
            if host == "douyin.com" && id.bytes().all(|b| b.is_ascii_digit()) =>
        {
            format!("douyin:{id}")
        }
        ["watch"] if site("youtube.com") => format!("yt:{}", get("v=")?),
        ["shorts" | "embed" | "live", id] if site("youtube.com") => format!("yt:{id}"),
        ["embed", id] if host == "youtube-nocookie.com" => format!("yt:{id}"),
        ["reel" | "reels" | "p" | "tv", id] | [_, "reel" | "reels" | "p" | "tv", id]
            if matches!(host, "instagram.com" | "m.instagram.com") =>
        {
            format!("ig:{id}")
        }
        [id] if host == "youtu.be" => format!("yt:{id}"),
        ["explore", id] | ["discovery", "item", id] if site("xiaohongshu.com") => {
            format!("xhs:{id}")
        }
        ["user", "profile", ..] if site("xiaohongshu.com") => format!("xhs:{path}"),
        _ if matches!(host, "b23.tv" | "v.douyin.com" | "xhslink.com") => format!("{host}:{path}"),
        _ => return None,
    };
    (!path.is_empty() && !key.ends_with(':')).then_some(key)
}

pub enum Addition {
    Existing(String),
    New(String),
}

pub fn prepare(
    lib: &mut Library,
    folder: &str,
    source: &str,
    title: &str,
    html: &str,
) -> Result<Addition> {
    if !lib.folders().is_index(folder) {
        return Err(Error::Invalid("目标索引已不存在".into()));
    }
    crate::comandos::require_leaf(lib, folder)?;
    let key = identity(source).ok_or_else(|| Error::Invalid("无法识别作品链接".into()))?;
    if let Some(id) = catalog(lib)?.remove(&key) {
        return Ok(Addition::Existing(id));
    }
    create(lib, folder, source, title, html)
}

pub(super) fn catalog(lib: &Library) -> Result<super::Map<String, String>> {
    let mut out = super::Map::new();
    {
        let mut stmt=lib.index().conn.prepare(
            "SELECT id,source FROM items WHERE trashed=0 AND ext IN ('html','htm') AND source IS NOT NULL ORDER BY id")?;
        let mut rows = stmt.query([])?;
        while let Some(row) = rows.next()? {
            if let Some(key) = identity(&row.get::<_, String>(1)?) {
                out.entry(key).or_insert(row.get(0)?);
            }
        }
    }
    Ok(out)
}
pub(super) fn create(
    lib: &mut Library,
    folder: &str,
    source: &str,
    title: &str,
    html: &str,
) -> Result<Addition> {
    // Build one library card only after the serialized lookup misses.
    let temp = tempfile::tempdir_in(lib.root()).map_err(|e| Error::Invalid(e.to_string()))?;
    let name: String = title
        .chars()
        .map(|c| {
            if c.is_alphanumeric() || " -_".contains(c) {
                c
            } else {
                '_'
            }
        })
        .take(80)
        .collect();
    let path = temp.path().join(format!("{name}.html"));
    std::fs::write(&path, html).map_err(|e| Error::Invalid(e.to_string()))?;
    let opts = ImportOptions {
        mode: grimorio_core::item::OriginMode::Move,
        folder: None,
        source: Some(source.into()),
        ..Default::default()
    };
    let result = import::import(lib, &[path], &opts, &|_, _| {})?;
    if let Some(id) = result.ids.into_iter().next() {
        // Only the newly created card receives a first reference. Existing
        // cards must go through the additive membership command below.
        let mut card = lib.load_item(&id)?;
        card.folders.push(folder.to_owned());
        lib.save_item(&card)?;
        return Ok(Addition::New(id));
    }
    if let Some((_, id)) = result.repetidos.into_iter().next() {
        return Ok(Addition::Existing(id));
    }
    Err(Error::Invalid(
        result
            .failed
            .into_iter()
            .next()
            .map(|(_, e)| e)
            .unwrap_or_else(|| "无法创建链接卡片".into()),
    ))
}

#[test]
fn paste_reuses_card_and_rejects_groups() {
    let d = tempfile::tempdir().unwrap();
    let mut lib = Library::create(&d.path().join("paste.grimorio"), "test").unwrap();
    let root = lib.create_index_folder("root").unwrap();
    let leaf = lib.create_folder("leaf", Some(&root)).unwrap();
    let url = "https://www.bilibili.com/video/BV1xx411c7mD";
    let html = "<!doctype html><title>video</title>";
    assert!(prepare(&mut lib, &root, url, "video", html).is_err());
    let Addition::New(id) = prepare(&mut lib, &leaf, url, "video", html).unwrap() else {
        panic!()
    };
    assert_eq!(lib.load_item(&id).unwrap().folders, vec![leaf.clone()]);
    let Addition::Existing(other) =
        prepare(&mut lib, &leaf, &format!("{url}/?share=1"), "video", html).unwrap()
    else {
        panic!()
    };
    assert_eq!(id, other);
    assert_eq!(lib.index().count().unwrap(), 1);
}

#[test]
fn link_keys() {
    for (a, b) in [
        (
            "www.bilibili.com/video/BV1xx411c7mD/?spm=1",
            "m.bilibili.com/video/BV1xx411c7mD",
        ),
        ("www.douyin.com/video/123?share=1", "douyin.com/note/123"),
        (
            "instagram.com/reel/Ab_1/?igsh=secret",
            "www.instagram.com/name/p/Ab_1/",
        ),
        ("youtube-nocookie.com/embed/abc", "youtube.com/shorts/abc"),
        ("youtu.be/abc", "youtube.com/watch?v=abc&t=12"),
        (
            "www.xiaohongshu.com/explore/123",
            "xiaohongshu.com/discovery/item/123",
        ),
    ] {
        let key = identity(&format!("https://{a}")).unwrap();
        assert_eq!(Some(key), identity(&format!("https://{b}")));
    }
    assert_ne!(
        identity("https://bilibili.com/video/BV1?p=2"),
        identity("https://bilibili.com/video/BV1")
    );
    assert!(identity("https://other.com/video/123").is_none());
}
