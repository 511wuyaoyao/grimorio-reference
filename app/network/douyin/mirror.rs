use super::*;
use serde_json::{json, Value};

#[derive(Debug, Deserialize)]
pub struct Snapshot {
    id: String,
    title: String,
    hidden: bool,
    #[serde(default)]
    cards: Option<Vec<Card>>,
    #[serde(default)]
    complete: bool,
    count: Option<usize>,
    #[serde(default)]
    head: Vec<String>,
    #[serde(default)]
    scanned: bool,
    #[serde(default)]
    delta: bool,
}

// Only a verified, complete set may remove prior mirror memberships.
// Never remove an item, a manual folder or an index reference.
#[cfg(test)]
pub fn sync(lib: &mut Library, batch: &[Snapshot]) -> Result<usize> {
    merge(lib, batch, false)
}

pub fn merge(lib: &mut Library, batch: &[Snapshot], directory_complete: bool) -> Result<usize> {
    let mut seen = Set::new();
    if batch.is_empty() || batch.len() > 1000 {
        return Err(invalid("抖音目录数量异常"));
    }
    for f in batch {
        if f.id.is_empty()
            || f.id.len() > 22
            || !f.id.bytes().all(|b| b.is_ascii_digit())
            || !seen.insert(&f.id)
            || f.title.trim().is_empty()
            || f.title.chars().count() > 80
            || f.title.chars().any(char::is_control)
        {
            return Err(invalid("抖音收藏夹信息无效"));
        }
        if let Some(cards) = &f.cards {
            if cards.len() > 50000 || cards.iter().any(|c| key(&c.url).is_none()) {
                return Err(invalid("抖音作品列表无效"));
            }
        }
    }
    let root = ensure_root(lib)?;
    let path = lib.root().join("douyin.json");
    let mut state: Value =
        serde_json::from_slice(&std::fs::read(&path)?).map_err(|_| invalid("抖音目录记录损坏"))?;
    let protected = journal::protected(&state)?;
    if batch.iter().all(|f| f.cards.is_none()) {
        let bound = journal::bound(&state);
        let children: Vec<_> = lib
            .folders()
            .hijas(Some(&root))
            .into_iter()
            .map(|f| f.id.clone())
            .collect();
        if directory_complete && !bound.is_empty() && !bound.values().any(|id| seen.contains(id)) {
            return Err(invalid("抖音目录与已关联账号无共同收藏夹，请检查账号"));
        }
        for local in children {
            let Some(remote) = bound.get(&local) else {
                // Preserve legacy groups separately, even if they share a mirror name.
                lib.move_folder(&local, None, None)?;
                continue;
            };
            if !directory_complete
                || seen.contains(remote)
                || protected.contains(remote)
                || state["hidden"][&local] == true
            {
                continue;
            }
            let members = lib.index().items_in_folders(std::slice::from_ref(&local))?;
            if !lib.folders().hijas(Some(&local)).is_empty()
                || members.iter().any(|id| {
                    lib.load_item(id)
                        .map(|it| !accepts(&it.ext, it.source.as_deref()))
                        .unwrap_or(true)
                })
            {
                lib.move_folder(&local, None, None)?;
            } else {
                lib.delete_folder(&local)?;
            }
            if let Some(map) = state["bindings"].as_object_mut() {
                map.remove(remote);
            }
            if let Some(map) = state["hidden"].as_object_mut() {
                map.remove(&local);
            }
        }
    }
    let mut added = 0;
    for f in batch {
        let binding = &state["bindings"][&f.id];
        let existing = binding["local"].as_str().filter(|id| {
            lib.folders()
                .hijas(Some(&root))
                .iter()
                .any(|child| child.id == *id)
        });
        let local = if let Some(id) = existing {
            if f.cards.is_none() && lib.folders().get(id).unwrap().name != f.title {
                lib.rename_folder(id, &f.title)?;
            }
            id.to_owned()
        } else {
            if f.cards.is_some() {
                return Err(invalid("抖音目录已变化，请重新同步"));
            }
            lib.carpeta_automatica(&f.title, Some(&root), false)?
        };
        if let Some(cards) = &f.cards {
            if state["hidden"][&local] == true || protected.contains(&f.id) {
                continue;
            }
            let codes: Set<_> = cards.iter().filter_map(|c| key(&c.url)).collect();
            added += append(lib, local.clone(), cards)?;
            let binding = &mut state["bindings"][&f.id];
            // A positive observation is useful to the move journal even if some
            // unavailable videos prevent a complete membership comparison.
            for code in &codes {
                binding["videos"][*code] = json!(true);
            }
            let head_valid = !f.head.is_empty()
                && f.head.len() <= 200
                && f.head.iter().all(|id| codes.contains(id.as_str()));
            if head_valid && (f.scanned || f.delta) {
                let audit = if f.scanned {
                    std::time::SystemTime::now()
                        .duration_since(std::time::UNIX_EPOCH)
                        .unwrap_or_default()
                        .as_secs()
                } else {
                    binding["scan"]["audit"].as_u64().unwrap_or_default()
                };
                binding["scan"] = json!({"head":f.head,"count":f.count,"audit":audit,"covers_v1":true});
            } else {
                binding["scan"] = Value::Null;
            }
            if f.complete && f.count == Some(codes.len()) && codes.len() == cards.len() {
                state["bindings"][&f.id]["videos"] = json!(codes
                    .iter()
                    .map(|code| (*code, true))
                    .collect::<Map<_, _>>());
                for item_id in lib.index().items_in_folders(&[local.clone()])? {
                    let mut item = lib.load_item(&item_id)?;
                    if item
                        .source
                        .as_deref()
                        .and_then(key)
                        .is_some_and(|code| !codes.contains(code))
                    {
                        item.folders.retain(|id| id != &local);
                        lib.save_item(&item)?;
                    }
                }
            }
        } else {
            if protected.contains(&f.id) && f.hidden {
                return Err(invalid("抖音收藏夹有未核对的移动"));
            }
            if existing.is_none() || f.hidden {
                state["bindings"][&f.id]["scan"] = Value::Null;
            }
            state["bindings"][&f.id]["local"] = json!(local);
            state["bindings"][&f.id]["title"] = json!(f.title);
            state["hidden"][&local] = json!(f.hidden);
        }
    }
    write_atomic(&path, &serde_json::to_vec(&state).unwrap())?;
    Ok(added)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn complete_directory_only_removes_confirmed_missing_folders() {
        let tmp = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&tmp.path().join("dir.grimorio"), "dir").unwrap();
        let root = ensure_root(&mut lib).unwrap();
        let legacy = lib.carpeta_automatica("A", Some(&root), false).unwrap();
        let dirs: Vec<Snapshot> = serde_json::from_value(json!([
            {"id":"1","title":"A","hidden":false},{"id":"2","title":"B","hidden":false}
        ]))
        .unwrap();
        merge(&mut lib, &dirs, true).unwrap();
        assert!(lib.folders().get(&legacy).unwrap().parent.is_none());
        merge(&mut lib, &dirs[..1], false).unwrap();
        assert_eq!(preferences(&lib).unwrap().len(), 2);
        merge(&mut lib, &dirs[..1], true).unwrap();
        assert_eq!(preferences(&lib).unwrap().len(), 1);
        assert!(merge(&mut lib, &dirs[1..], true).is_err());
        assert!(lib.folders().existe(&legacy));
    }
    #[test]
    fn mirror_keeps_identity_and_partial_results() {
        let tmp = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&tmp.path().join("test.grimorio"), "test").unwrap();
        let folder = |name: &str| Snapshot {
            id: "123".into(),
            title: name.into(),
            hidden: false,
            cards: None,
            complete: false,
            count: None,
            head: vec![],
            scanned: false,
            delta: false,
        };
        sync(&mut lib, &[folder("参考")]).unwrap();
        let local = preferences(&lib).unwrap().into_keys().next().unwrap();
        configure(&lib, &Map::from([(local.clone(), true)])).unwrap();
        sync(&mut lib, &[folder("改名")]).unwrap();
        assert_eq!(lib.folders().get(&local).unwrap().name, "改名");
        let card = || Card {
            url: "https://www.douyin.com/video/1234567890123456789".into(),
            title: "片".into(),
        };
        let snap = |cards, complete, count| Snapshot {
            cards: Some(cards),
            complete,
            count: Some(count),
            ..folder("改名")
        };
        assert_eq!(sync(&mut lib, &[snap(vec![card()], true, 1)]).unwrap(), 1);
        assert_eq!(sync(&mut lib, &[snap(vec![card()], true, 1)]).unwrap(), 0);
        let mut first = snap(vec![card()], false, 3);
        first.scanned = true;
        first.head = vec!["1234567890123456789".into()];
        sync(&mut lib, &[first]).unwrap();
        let audit = journal::state(&lib).unwrap()["bindings"]["123"]["scan"]["audit"].clone();
        assert!(audit.as_u64().unwrap() > 0);
        let mut delta = snap(vec![Card {
            url: "https://www.douyin.com/video/1234567890123456790".into(),
            title: "新增".into(),
        }], false, 4);
        delta.delta = true;
        delta.head = vec!["1234567890123456790".into()];
        assert_eq!(sync(&mut lib, &[delta]).unwrap(), 1);
        let state = journal::state(&lib).unwrap();
        let binding = &state["bindings"]["123"];
        assert_eq!(binding["scan"]["audit"], audit);
        assert_eq!(binding["scan"]["count"], 4);
        assert_eq!(binding["videos"]["1234567890123456790"], true);
        assert_eq!(lib.index().items_in_folders(&[local.clone()]).unwrap().len(), 2);
        sync(&mut lib, &[snap(vec![card()], true, 1)]).unwrap();
        let ids = [local.clone()];
        let item = lib.index().items_in_folders(&ids).unwrap()[0].clone();
        assert_eq!(cover_catalog(&lib).unwrap()["cards"][&item], "1234567890123456789");
        let index = lib.create_index_folder("主题").unwrap();
        lib.update_item_folders(&[item.clone()], &[index.clone()], &[], &|_, _| {})
            .unwrap();
        sync(&mut lib, &[snap(vec![], false, 0)]).unwrap();
        sync(&mut lib, &[snap(vec![], true, 1)]).unwrap();
        assert!(lib.load_item(&item).unwrap().folders.contains(&local));
        sync(&mut lib, &[snap(vec![], true, 0)]).unwrap();
        let after = lib.load_item(&item).unwrap();
        assert!(!after.folders.contains(&local) && after.folders.contains(&index));
    }
}
