//! Douyin mirrors. Only explicit local moves can enqueue a website change.
mod journal;
pub use journal::{check, replan, validate};
mod mirror;
use grimorio_core::{
    import::{self, ImportOptions},
    item::{write_atomic, OriginMode},
    Error, Library, Result,
};
#[cfg(test)]
use mirror::sync;
pub use mirror::{merge, Snapshot};
use serde::Deserialize;
use std::collections::{BTreeMap as Map, BTreeSet as Set};

pub const PROVIDER: crate::network::Provider = crate::network::Provider {
    key: "douyin",
    folders,
    preferences,
    accepts,
    record: Some(journal::record),
};

fn invalid(s: &str) -> Error {
    Error::Invalid(s.into())
}

fn root(lib: &Library) -> Result<Option<String>> {
    let path = lib.root().join("douyin.json");
    if !path.try_exists()? {
        return Ok(None);
    }
    let v: serde_json::Value =
        serde_json::from_slice(&std::fs::read(path)?).map_err(|_| invalid("抖音目录记录损坏"))?;
    let id = v["root"]
        .as_str()
        .ok_or_else(|| invalid("缺少抖音目录 ID"))?;
    if lib.folders().is_index(id) {
        return Err(invalid("抖音目录绑定冲突"));
    }
    Ok(lib.folders().existe(id).then(|| id.to_owned()))
}

fn folders(lib: &Library) -> Result<Set<String>> {
    Ok(root(lib)?
        .map(|r| lib.folders().con_descendientes(&r).into_iter().collect())
        .unwrap_or_default())
}
fn preferences(lib: &Library) -> Result<Map<String, (bool, bool)>> {
    let Some(id) = root(lib)? else {
        return Ok(Map::new());
    };
    let data: serde_json::Value =
        serde_json::from_slice(&std::fs::read(lib.root().join("douyin.json"))?)
            .map_err(|_| invalid("抖音目录记录损坏"))?;
    let bindings = journal::bound(&data);
    Ok(lib
        .folders()
        .hijas(Some(&id))
        .into_iter()
        .filter(|f| bindings.contains_key(&f.id))
        .map(|f| {
            (
                f.id.clone(),
                (data["hidden"][&f.id] == true, data["hidden"][&f.id] == true),
            )
        })
        .collect())
}
pub fn publish(lib: &Library, aviso: &crate::Aviso) {
    let Ok(prefs) = preferences(lib) else { return };
    let Ok(s) = journal::state(lib) else { return };
    let Ok(pending) = journal::protected(&s) else {
        return;
    };
    let bindings = journal::bound(&s);
    let mut folders = serde_json::Map::new();
    for (id, (hidden, _)) in prefs {
        if let Some(f) = lib.folders().get(&id) {
            let busy = bindings
                .get(&id)
                .is_some_and(|remote| pending.contains(remote));
            let remote = bindings.get(&id).cloned();
            folders.insert(
                id,
                serde_json::json!({"title":f.name,"hidden":hidden,"pending":busy,"remote":remote}),
            );
        }
    }
    aviso.manda(
        &serde_json::to_vec(&serde_json::json!({"tipo":"douyin_folders","folders":folders,"moves":s["pending"]}))
            .unwrap(),
    );
}

pub fn configure(lib: &Library, changes: &Map<String, bool>) -> Result<()> {
    let mut prefs = preferences(lib)?;
    let state = journal::state(lib)?;
    let bindings = journal::bound(&state);
    let pending = journal::protected(&state)?;
    for (id, hidden) in changes {
        if *hidden
            && bindings
                .get(id)
                .is_some_and(|remote| pending.contains(remote))
        {
            return Err(invalid("该抖音收藏夹有待同步移动，请先完成或撤销移动"));
        }
        prefs
            .get_mut(id)
            .ok_or_else(|| invalid("抖音收藏夹已变化，请重新选择"))?
            .0 = *hidden;
    }
    let hidden: Map<_, _> = prefs
        .into_iter()
        .filter(|(_, v)| v.0)
        .map(|(id, _)| (id, true))
        .collect();
    let root = root(lib)?.ok_or_else(|| invalid("抖音收藏夹尚未建立"))?;
    let path = lib.root().join("douyin.json");
    let mut state: serde_json::Value =
        serde_json::from_slice(&std::fs::read(&path)?).map_err(|_| invalid("抖音目录记录损坏"))?;
    state["root"] = root.into();
    state["hidden"] = serde_json::json!(hidden);
    write_atomic(&path, &serde_json::to_vec(&state).unwrap())?;
    Ok(())
}
fn key(url: &str) -> Option<&str> {
    let part = url
        .strip_prefix("https://www.douyin.com/")?
        .split(['?', '#'])
        .next()?
        .trim_end_matches('/');
    let (kind, id) = part.split_once('/')?;
    (matches!(kind, "video" | "note")
        && (10..=22).contains(&id.len())
        && id.bytes().all(|b| b.is_ascii_digit()))
    .then_some(id)
}
pub fn cover_catalog(lib: &Library) -> Result<serde_json::Value> {
    let hidden = crate::network::hidden_cards(lib)?;
    let mut stmt = lib.index().conn.prepare(
        "SELECT id,source FROM items WHERE trashed=0 AND ext IN ('html','htm') AND source LIKE 'https://%douyin.com/%'"
    )?;
    let mut rows = stmt.query([])?;
    let mut cards = Map::new();
    while let Some(row) = rows.next()? {
        let id: String = row.get(0)?;
        if hidden.contains(&id) { continue; }
        let url: String = row.get(1)?;
        if let Some(code) = key(&url.replace("https://douyin.com/", "https://www.douyin.com/")) {
            cards.insert(id, code.to_owned());
        }
    }
    Ok(serde_json::json!({"tipo":"douyin_catalog","cards":cards}))
}

fn accepts(ext: &str, url: Option<&str>) -> bool {
    matches!(ext, "html" | "htm") && url.and_then(key).is_some()
}

#[derive(Debug, Deserialize)]
pub struct Card {
    url: String,
    title: String,
}

fn ensure_root(lib: &mut Library) -> Result<String> {
    if let Some(id) = root(lib)? {
        return Ok(id);
    }
    let id = lib.carpeta_automatica("抖音收藏夹", None, false)?;
    write_atomic(
        &lib.root().join("douyin.json"),
        &serde_json::to_vec(&serde_json::json!({"root":id})).unwrap(),
    )?;
    Ok(id)
}

fn append(lib: &mut Library, folder: String, cards: &[Card]) -> Result<usize> {
    let mut incoming = Map::new();
    for c in cards {
        let id = key(&c.url).ok_or_else(|| invalid("只接受抖音作品的完整链接"))?;
        let kind = if c.url.contains(".com/note/") {
            "note"
        } else {
            "video"
        };
        let title: String = c
            .title
            .chars()
            .filter(|c| !c.is_control())
            .take(180)
            .collect();
        incoming.insert(id, (format!("https://www.douyin.com/{kind}/{id}"), title));
    }
    let mut existing = Map::new();
    {
        let mut stmt=lib.index().conn.prepare("SELECT id,source FROM items WHERE trashed=0 AND ext IN ('html','htm') AND source LIKE 'https://www.douyin.com/%' ORDER BY id")?;
        let mut rows = stmt.query([])?;
        while let Some(row) = rows.next()? {
            if let Some(code) = key(&row.get::<_, String>(1)?) {
                existing
                    .entry(code.to_owned())
                    .or_insert(row.get::<_, String>(0)?);
            }
        }
    }
    let mut added = 0;
    for (code, (url, title)) in incoming {
        let id = if let Some(id) = existing.get(code) {
            id.clone()
        } else {
            let dir = lib.root().join("cache/douyin");
            std::fs::create_dir_all(&dir)?;
            let file = dir.join(format!("{code}.html"));
            write_atomic(
                &file,
                format!("<!doctype html><meta charset=utf-8><a href=\"{url}\">{code}</a>")
                    .as_bytes(),
            )?;
            let opts = ImportOptions {
                mode: OriginMode::Move,
                source: Some(url),
                skip_duplicates: false,
                ..Default::default()
            };
            let report = import::import(lib, &[file], &opts, &|_, _| {})?;
            report
                .ids
                .into_iter()
                .next()
                .ok_or_else(|| invalid("抖音卡片创建失败"))?
        };
        let mut item = lib.load_item(&id)?;
        if item.folders.contains(&folder) {
            continue;
        }
        if !existing.contains_key(code) {
            item.name = if title.trim().is_empty() {
                format!("抖音 · {code}")
            } else {
                format!("{} · {code}", title.trim())
            };
        }
        item.folders.push(folder.clone());
        lib.save_item(&item)?;
        added += 1;
    }
    Ok(added)
}
