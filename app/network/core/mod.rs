//! Shared library view and durable membership intent. Adapters own wire formats.
use grimorio_core::{Error, Library, Result};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap as Map, BTreeSet as Set};

pub mod index_links;
pub mod collections;

pub struct Provider {
    pub key: &'static str,
    pub folders: fn(&Library) -> Result<Set<String>>,
    pub preferences: fn(&Library) -> Result<Map<String, (bool, bool)>>,
    pub accepts: fn(&str, Option<&str>) -> bool,
    pub record: Option<fn(&Library, &[String], &[String], &crate::Aviso)>,
}
pub const SOURCES: &[Provider] = &[crate::bili::PROVIDER, crate::douyin::PROVIDER, collections::YT, collections::IG];

pub fn owners(lib: &Library) -> Result<Map<String, &'static Provider>> {
    let mut out = Map::new();
    for provider in SOURCES {
        for id in (provider.folders)(lib)? {
            if out.insert(id, provider).is_some() {
                return Err(Error::Invalid("网络来源绑定冲突".into()));
            }
        }
    }
    Ok(out)
}
pub fn preferences(lib: &Library) -> Result<Map<String, (bool, bool)>> {
    let mut out = Map::new();
    for provider in SOURCES {
        out.extend((provider.preferences)(lib)?);
    }
    Ok(out)
}
pub fn record(lib: &Library, ids: &[String], folders: &[String], aviso: &crate::Aviso) {
    for p in SOURCES {
        if let Some(record) = p.record {
            record(lib, ids, folders, aviso)
        }
    }
}

// A card stays visible if ANY membership is outside the hidden subtrees.
pub fn hidden_folders(lib: &Library) -> Result<Set<String>> {
    let mut ids = Set::new();
    for (id, (hidden, _)) in preferences(lib)? {
        if hidden {
            ids.extend(lib.folders().con_descendientes(&id));
        }
    }
    Ok(ids)
}

pub fn hidden_cards(lib: &Library) -> Result<Set<String>> {
    let hidden = hidden_folders(lib)?;
    if hidden.is_empty() {
        return Ok(Set::new());
    }
    let mut stmt = lib.index().conn.prepare(
        "SELECT i.id,f.folder_id,i.source FROM items i JOIN item_folders f ON f.item_id=i.id
         WHERE i.trashed=0 AND i.ext IN ('html','htm') AND i.source IS NOT NULL",
    )?;
    let mut rows = stmt.query([])?;
    let mut only = Set::new();
    let mut kept = Set::new();
    while let Some(row) = rows.next()? {
        let source = row.get::<_, String>(2)?;
        if !SOURCES.iter().any(|p| (p.accepts)("html", Some(&source))) {
            continue;
        }
        let id: String = row.get(0)?;
        if hidden.contains(&row.get::<_, String>(1)?) {
            only.insert(id);
        } else {
            kept.insert(id);
        }
    }
    only.retain(|id| !kept.contains(id));
    Ok(only)
}

#[derive(Default, Serialize, Deserialize, PartialEq, Clone)]
pub(crate) struct Entry {
    pub(crate) desired: Map<String, bool>,
    // Keep the last sent endpoints until readback, including undo during a write.
    pub(crate) issued: Set<String>,
}
impl Entry {
    pub fn update(&mut self, remote: &str, baseline: bool, want: bool) {
        if want != baseline || self.issued.contains(remote) {
            self.desired.insert(remote.to_owned(), want);
        } else {
            self.desired.remove(remote);
        }
    }
}

#[test]
fn compact_unsent_but_keep_inflight_undo() {
    let mut e = Entry::default();
    e.update("a", true, false);
    e.update("a", true, true);
    assert!(e.desired.is_empty());
    e.issued.insert("a".into());
    e.update("a", true, true);
    assert_eq!(e.desired["a"], true);
}
