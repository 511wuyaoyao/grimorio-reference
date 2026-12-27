use super::{
    index_links::{catalog, create, identity, Addition},
    *,
};

fn bindings(lib: &Library) -> Result<Map<String, String>> {
    let path = lib.root().join("social-collections.json");
    match std::fs::read(path) {
        Ok(data) => serde_json::from_slice(&data).map_err(|e| Error::Invalid(e.to_string())),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(Map::new()),
        Err(e) => Err(Error::Invalid(e.to_string())),
    }
}
fn folders(lib: &Library, prefix: &str) -> Result<Set<String>> {
    Ok(bindings(lib)?
        .into_iter()
        .filter_map(|(k, v)| (k.starts_with(prefix) && lib.folders().existe(&v)).then_some(v))
        .collect())
}
fn valid(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 128
        && id
            .bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"_-".contains(&c))
}
fn code(url: &str, platform: &str) -> Option<String> {
    let (prefix, tail) = match platform {
        "youtube" => ("https://www.youtube.com/watch?v=", ""),
        "instagram" => ("https://www.instagram.com/", "/"),
        _ => return None,
    };
    let body = url.strip_prefix(prefix)?.strip_suffix(tail)?;
    if platform == "youtube" && body.len() != 11 {
        return None;
    }
    let id = if platform == "instagram" {
        body.strip_prefix("reel/")
            .or_else(|| body.strip_prefix("p/"))?
    } else {
        body
    };
    valid(id).then(|| {
        format!(
            "{} - {}",
            if platform == "youtube" {
                "YouTube"
            } else {
                "Instagram"
            },
            id
        )
    })
}
pub const YT: Provider = Provider {
    key: "youtube",
    folders: |lib| folders(lib, "youtube:"),
    preferences: |_| Ok(Map::new()),
    record: None,
    accepts: |_, s| s.and_then(|u| code(u, "youtube")).is_some(),
};
pub const IG: Provider = Provider {
    key: "instagram",
    folders: |lib| folders(lib, "instagram:"),
    preferences: |_| Ok(Map::new()),
    record: None,
    accepts: |_, s| s.and_then(|u| code(u, "instagram")).is_some(),
};

// Page snapshots are partial. Never infer a deletion from a missing DOM row.
pub fn merge(
    lib: &mut Library,
    platform: &str,
    key: &str,
    name: &str,
    links: &[String],
) -> Result<usize> {
    if !valid(key)
        || name.trim().is_empty()
        || name.chars().count() > 100
        || links.is_empty()
        || links.len() > 500
    {
        return Err(Error::Invalid("列表名称或数量无效".into()));
    }
    let cards = links
        .iter()
        .map(|u| code(u, platform).ok_or_else(|| Error::Invalid("列表链接无效".into())))
        .collect::<Result<Vec<_>>>()?;
    let mut map = bindings(lib)?;
    let binding = format!("{platform}:{key}");
    let folder = match map.get(&binding).filter(|id| lib.folders().existe(id)) {
        Some(id) => {
            crate::comandos::require_leaf(lib, id)?;
            id.clone()
        }
        None => {
            let id = lib.create_folder(name.trim(), None)?;
            map.insert(binding, id.clone());
            let save = || -> std::io::Result<()> {
                let mut file = tempfile::NamedTempFile::new_in(lib.root())?;
                serde_json::to_writer(&mut file, &map)?;
                file.persist(lib.root().join("social-collections.json"))?;
                Ok(())
            };
            if let Err(e) = save() {
                lib.delete_folder(&id)?;
                return Err(Error::Invalid(e.to_string()));
            }
            id
        }
    };
    let existing = catalog(lib)?;
    let mut seen = Set::new();
    let mut count = 0;
    for (url, title) in links.iter().zip(cards) {
        let html = format!(
            r#"<!doctype html><meta charset=utf-8><title>{title}</title><a href="{url}">{title}</a>"#
        );
        let key = identity(url).ok_or_else(|| Error::Invalid("无效链接".into()))?;
        if !seen.insert(key.clone()) {
            continue;
        }
        let result = match existing.get(&key) {
            Some(id) => Addition::Existing(id.clone()),
            None => create(lib, &folder, url, &title, &html)?,
        };
        if let Addition::Existing(id) = result {
            let mut card = lib.load_item(&id)?;
            if card.folders.contains(&folder) {
                continue;
            }
            card.folders.push(folder.clone());
            lib.save_item(&card)?;
        }
        count += 1;
    }
    Ok(count)
}
// Reconciliation uses a reviewed list of exact item IDs. No bulk removal on scroll.
pub fn review(
    lib: &Library,
    platform: &str,
    key: &str,
    links: &[String],
) -> Result<serde_json::Value> {
    let bad = || Error::Invalid("请先读取列表".into());
    if links.is_empty() || links.iter().any(|u| code(u, platform).is_none()) {
        return Err(bad());
    }
    let map = bindings(lib)?;
    let folder = map.get(&format!("{platform}:{key}")).ok_or_else(bad)?;
    let seen: Set<_> = links.iter().filter_map(|url| identity(url)).collect();
    let mut stmt=lib.index().conn.prepare(
        "SELECT i.id,i.name,i.source FROM items i JOIN item_folders f ON f.item_id=i.id
         WHERE f.folder_id=?1 AND i.trashed=0 AND i.adult=0 AND i.source IS NOT NULL ORDER BY i.name")?;
    let mut rows = stmt.query([folder])?;
    let mut missing = Vec::new();
    while let Some(row) = rows.next()? {
        let url: String = row.get(2)?;
        if code(&url, platform).is_some() && identity(&url).is_some_and(|k| !seen.contains(&k)) {
            missing.push(serde_json::json!({"id":row.get::<_,String>(0)?,"title":row.get::<_,String>(1)?,"url":url}));
        }
    }
    Ok(serde_json::json!({"folder":folder,"platform":platform,"key":key,"missing":missing}))
}
pub fn detach(
    lib: &mut Library,
    platform: &str,
    key: &str,
    folder: &str,
    ids: &[String],
) -> Result<()> {
    if bindings(lib)?
        .get(&format!("{platform}:{key}"))
        .map(String::as_str)
        != Some(folder)
        || ids.len() > 500
    {
        return Err(Error::Invalid("列表已变化或超过 500 条".into()));
    }
    for id in ids {
        let mut card = lib.load_item(id)?;
        if !card.trashed
            && card
                .source
                .as_deref()
                .and_then(|s| code(s, platform))
                .is_some()
            && card.folders.iter().any(|v| v == folder)
        {
            card.folders.retain(|v| v != folder);
            lib.save_item(&card)?;
        }
    }
    Ok(())
}
pub fn plan(lib: &Library, id: &str, from: &str, to: &str) -> Result<serde_json::Value> {
    let bad = || Error::Invalid("需要同平台的两个不同列表，且作品仍在来源中".into());
    let map = bindings(lib)?;
    let find = |folder: &str| {
        map.iter()
            .find(|(_, v)| v.as_str() == folder)
            .and_then(|(k, _)| k.split_once(':'))
            .ok_or_else(bad)
    };
    let (platform, source) = find(from)?;
    let (other, target) = find(to)?;
    let card = lib.load_item(id)?;
    let url = card.source.as_deref().ok_or_else(bad)?;
    let a = &lib.folders().get(from).ok_or_else(bad)?.name;
    let b = &lib.folders().get(to).ok_or_else(bad)?.name;
    if a == b
        || platform != other
        || code(url, platform).is_none()
        || !card.folders.iter().any(|v| v == from)
        || card.trashed
    {
        return Err(bad());
    }
    Ok(
        serde_json::json!({"platform":platform,"source":source,"target":target,"a":a,"b":b,"url":url,"id":id,"from":from,"to":to}),
    )
}
pub fn commit(lib: &mut Library, proof: &serde_json::Value) -> Result<()> {
    let id = proof["id"].as_str().unwrap_or_default();
    let from = proof["from"].as_str().unwrap_or_default();
    let to = proof["to"].as_str().unwrap_or_default();
    if &plan(lib, id, from, to)? != proof {
        return Err(Error::Invalid("列表已变化，请重新读取".into()));
    }
    let mut card = lib.load_item(id)?;
    card.folders.retain(|v| v != from && v != to);
    card.folders.push(to.to_string());
    lib.save_item(&card)?;
    Ok(())
}

#[test]
fn collections_are_additive_and_scoped() {
    let d = tempfile::tempdir().unwrap();
    let mut l = Library::create(&d.path().join("test.grimorio"), "test").unwrap();
    let yt = vec![
        "https://www.youtube.com/watch?v=Abc12345678".into(),
        "https://www.youtube.com/watch?v=Bbc12345678".into(),
    ];
    assert!(merge(&mut l, "instagram", "123", "invalid", &yt).is_err());
    assert_eq!(merge(&mut l, "youtube", "123", "Films", &yt).unwrap(), 2);
    assert_eq!(
        merge(&mut l, "youtube", "123", "Films", &yt[..1]).unwrap(),
        0
    );
    assert_eq!(
        merge(
            &mut l,
            "instagram",
            "123",
            "Posts",
            &["https://www.instagram.com/reel/ABC/".into()]
        )
        .unwrap(),
        1
    );
    assert_eq!(l.index().count().unwrap(), 3);
    assert_eq!(owners(&l).unwrap().len(), 2);
    let item: String = l
        .index()
        .conn
        .query_row("SELECT id FROM items WHERE source=?1", [&yt[0]], |r| {
            r.get(0)
        })
        .unwrap();
    let map = bindings(&l).unwrap();
    assert!(plan(&l, &item, &map["youtube:123"], &map["instagram:123"]).is_err());
    assert_eq!(merge(&mut l, "youtube", "456", "Other", &yt).unwrap(), 2);
    let map = bindings(&l).unwrap();
    let p = plan(&l, &item, &map["youtube:123"], &map["youtube:456"]).unwrap();
    commit(&mut l, &p).unwrap();
    assert!(commit(&mut l, &p).is_err());
    let missing = review(&l, "youtube", "456", &yt[1..]).unwrap();
    assert_eq!(missing["missing"][0]["id"], item);
    assert!(detach(
        &mut l,
        "instagram",
        "456",
        &map["youtube:456"],
        std::slice::from_ref(&item)
    )
    .is_err());
    assert_eq!(
        l.load_item(&item).unwrap().folders,
        vec![map["youtube:456"].clone()]
    );
    detach(
        &mut l,
        "youtube",
        "456",
        &map["youtube:456"],
        std::slice::from_ref(&item),
    )
    .unwrap();
    assert!(l.load_item(&item).unwrap().folders.is_empty());
    assert_eq!(l.index().count().unwrap(), 3);
}
