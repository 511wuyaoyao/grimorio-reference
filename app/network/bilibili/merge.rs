#[path = "journal.rs"]
pub(crate) mod journal;
use grimorio_core::{
    import::{self, ImportOptions},
    item::{write_atomic, OriginMode},
    Error, Library, Result,
};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::{BTreeMap as Map, BTreeSet as Set};

#[derive(Default, Serialize, Deserialize)]
struct State {
    #[serde(default,skip_serializing_if="Map::is_empty")]
    pending: Map<String,journal::Entry>,
    #[serde(default,skip_serializing_if="Map::is_empty")]
    conflicts: Map<String,String>,
    uid: String,
    root: String,
    folders: Map<String, Binding>,
    detached: Set<String>,
    creating: Map<String, String>,
}
#[derive(Default, Serialize, Deserialize)]
struct Binding {
    #[serde(default)]
    hidden: bool,
    #[serde(default)]
    disabled: bool,
    local: String,
    title: String,
    videos: Set<String>,
    #[serde(default)]
    checked_ms: u64,
    #[serde(default)]
    reported: Option<u64>,
}

#[derive(Debug, Deserialize)]
pub struct Snapshot {
    #[serde(default)]
    refresh: Option<String>,
    #[serde(default)]
    targets: Set<String>,
    uid: String,
    folders: Vec<Folder>,
    #[serde(default)]
    removed: Set<String>,
}
#[derive(Debug, Deserialize)]
struct Folder {
    id: String,
    title: String,
    videos: Map<String, String>,
    #[serde(default)]
    missing: usize,
    #[serde(default)]
    skip: bool,
    #[serde(default)]
    reported: Option<u64>,
    #[serde(default)]
    unavailable: Set<String>,
}

pub fn preferences(lib:&Library) -> Result<Map<String,(bool,bool)>> {
    let path=lib.root().join("bilibili.json");
    if !path.try_exists()? {return Ok(Map::new())}
    let state:State=serde_json::from_slice(&std::fs::read(path)?)
        .map_err(|_|Error::Invalid("B 站映射损坏".into()))?;
    Ok(state.folders.into_values().map(|b|(b.local,(b.hidden,b.disabled))).collect())
}

pub const PROVIDER:crate::network::Provider=crate::network::Provider{
    key:"bilibili",folders:network_folders,preferences,accepts:is_video,record:Some(journal::record),
};
use crate::network::hidden_cards;

pub fn set_preferences(lib:&Library, changes:&Map<String,bool>) -> Result<()> {
    let path=lib.root().join("bilibili.json");
    let mut state:State=serde_json::from_slice(&std::fs::read(&path)?)
        .map_err(|_|Error::Invalid("B 站映射损坏".into()))?;
    for (local,&hidden) in changes {
    let disabled=hidden;
    let (id,b)=state.folders.iter_mut().find(|(_,b)|b.local==*local)
        .ok_or_else(||Error::Invalid("收藏夹绑定已变化，请刷新".into()))?;
    if disabled && state.pending.values().any(|entry|entry.desired.contains_key(id)) {
        return Err(Error::Invalid("该收藏夹仍有待提交变更，请同步或撤销后再停用".into()))
    }
    if b.disabled && !disabled {b.checked_ms=0;}
    b.hidden=hidden;
    b.disabled=disabled;
    }
    write_atomic(&path,&serde_json::to_vec_pretty(&state).unwrap())?;
    Ok(())
}



pub(crate) fn bv(url: &str) -> Option<&str> {
    let (host, path) = url
        .strip_prefix("https://")
        .or_else(|| url.strip_prefix("http://"))?
        .split_once('/')?;
    if host != "bilibili.com" && !host.ends_with(".bilibili.com") {
        return None;
    }
    let id = path.strip_prefix("video/")?.split(['/', '?', '#']).next()?;
    (id.len() == 12 && id.starts_with("BV") && id.bytes().all(|b| b.is_ascii_alphanumeric()))
        .then_some(id)
}

// A source is identified by its persisted binding, never by its display name.
pub fn network_folders(lib: &Library) -> Result<Set<String>> {
    let path = lib.root().join("bilibili.json");
    if !path.try_exists()? { return Ok(Set::new()); }
    let state: State = serde_json::from_slice(&std::fs::read(path)?)
        .map_err(|_| Error::Invalid("B 站关联记录损坏，请先检查素材库".into()))?;
    let mut ids: Set<_> = lib.folders().con_descendientes(&state.root).into_iter().collect();
    ids.extend(state.folders.values().map(|b| b.local.clone()));
    Ok(ids)
}

pub fn is_video(ext: &str, source: Option<&str>) -> bool {
    matches!(ext,"html"|"htm") && source.and_then(bv).is_some()
}

// Read only indexed link cards. This includes manually added and index-only references.
pub fn cover_catalog(lib: &Library) -> Result<Value> {
    let mut stmt = lib.index().conn.prepare(
        "SELECT id,source FROM items WHERE ext IN ('html','htm') AND trashed=0 AND source LIKE '%bilibili.com/video/%'"
    )?;
    let mut rows=stmt.query([])?;
    let hidden=hidden_cards(lib)?;
    let mut cards=serde_json::Map::new();
    while let Some(row)=rows.next()? {
        if hidden.contains(&row.get::<_,String>(0)?) {continue}
        let source:String=row.get(1)?;
        if let Some(code)=bv(&source) {
            cards.insert(row.get(0)?, Value::String(code.to_owned()));
        }
    }
    Ok(json!({"tipo":"bili_catalog","cards":cards}))
}

fn bookmark(lib: &mut Library, code: &str, title: &str) -> Result<String> {
    let url = format!("https://www.bilibili.com/video/{code}/");
    let dir = lib.root().join("cache").join("bili");
    std::fs::create_dir_all(&dir)?;
    let path = dir.join(format!("{code}.html"));
    write_atomic(
        &path,
        format!("<!doctype html><meta charset=utf-8><a href=\"{url}\">{code}</a>").as_bytes(),
    )?;
    let opts = ImportOptions {
        mode: OriginMode::Move,
        source: Some(url),
        skip_duplicates: false,
        ..Default::default()
    };
    let report = import::import(lib, &[path], &opts, &|_, _| {})?;
    let id = report
        .ids
        .into_iter()
        .next()
        .ok_or_else(|| Error::Invalid(format!("无法导入 {code}")))?;
    let mut item = lib.load_item(&id)?;
    item.name = format!("{title} · {code}");
    lib.save_item(&item)?;
    Ok(id)
}

// Compare individual memberships with the last complete server snapshot.
// A missing local file, a trashed card or a removed folder never implies a remote delete.
pub fn sync(lib: &mut Library, snap: &Snapshot) -> Result<Value> {
    let path = lib.root().join("bilibili.json");
    let mut state: State = if path.try_exists()? {
        serde_json::from_slice(&std::fs::read(&path)?)
            .map_err(|_| Error::Invalid("B站映射文件损坏，已暂停".into()))?
    } else {
        State::default()
    };
    if snap.uid.is_empty() || (!state.uid.is_empty() && snap.uid != state.uid) {
        return Err(Error::Invalid("B站账号与此素材库绑定的账号不一致".into()));
    }
    state.uid = snap.uid.clone();
    let ids: Set<_> = snap.folders.iter().map(|f| f.id.clone()).collect();
    if ids.len() != snap.folders.len()
        || snap.folders.iter().any(|f| {
            f.title.trim().is_empty()
                || f.id.parse::<u64>().unwrap_or(0) == 0
                || f.videos
                    .keys()
                    .any(|k| bv(&format!("https://www.bilibili.com/video/{k}")) != Some(k.as_str()))
        })
    {
        return Err(Error::Invalid("B站收藏夹数据不完整".into()));
    }
    // Directory completeness is independent of incremental video scanning.
    let missing: Set<_> = state.folders.keys().filter(|id| !ids.contains(*id)).cloned().collect();
    if missing != snap.removed || (!missing.is_empty() && ids.is_empty()) {
        return Err(Error::Invalid("收藏夹删除尚未确认，已保留本地目录".into()));
    }
    // A manual folder read cannot reconcile or issue account writes.
    let single = snap.refresh.as_deref();
    let mut targeted = None;
    if let Some(id) = single {
        if !snap.targets.is_empty() || !missing.is_empty() ||
            !state.folders.get(id).is_some_and(|b| !b.disabled && lib.folders().existe(&b.local)) ||
            !snap.folders.iter().any(|f| f.id == id && !f.skip) ||
            snap.folders.iter().any(|f| f.id != id && !f.skip) {
            return Err(Error::Invalid("收藏夹目录已变化，请先核对平台目录".into()));
        }
    } else if !snap.targets.is_empty() || !state.pending.is_empty() {
        let plan = journal::reconcile(lib,&mut state,snap)?;
        if plan["replan"] == true { return Ok(plan); }
        targeted = Some(plan);
    }
    let partial = snap.folders.iter().any(|f| f.skip && !state.folders.get(&f.id).is_some_and(|b|b.disabled));
    let checked = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_millis() as u64;
    let mut changed = false;
    if !lib.folders().existe(&state.root) {
        state.root = lib.carpeta_automatica("B站收藏夹", None, false)?;
        changed = true;
    }
    let mut actions = vec![];
    let mut links: Map<String, Vec<String>> = Map::new();
    let mut memberships: Map<String, Set<String>> = Map::new();
    {
        let mut stmt=lib.index().conn.prepare("SELECT i.id,i.source,f.folder_id FROM items i LEFT JOIN item_folders f ON i.id=f.item_id WHERE i.ext IN ('html','htm') AND i.trashed=0 AND i.source LIKE '%bilibili.com/video/%' ORDER BY i.id")?;
        let mut rows = stmt.query([])?;
        while let Some(row) = rows.next()? {
            let source: String = row.get(1)?;
            let Some(code) = bv(&source) else { continue };
            let id: String = row.get(0)?;
            let list = links.entry(code.into()).or_default();
            if list.last() != Some(&id) {
                list.push(id.clone())
            }
            if let Some(folder) = row.get::<_, Option<String>>(2)? {
                memberships.entry(id).or_default().insert(folder);
            }
        }
    }
    let mut edits: Map<String, (Vec<String>, Vec<String>)> = Map::new();
    let mut ops: Map<String, (Vec<String>, Vec<String>)> = Map::new();
    let mut archived = 0;
    for id in missing.iter().filter(|_| targeted.is_none()) {
        if state.folders[id].disabled {continue}
        let local = &state.folders[id].local;
        // A restored folder must never turn into a remote create operation.
        state.detached.insert(local.clone());
        state.creating.remove(local);
        let Some(folder) = lib.folders().get(local) else { continue };
        if folder.index_only || folder.parent.as_deref()!=Some(state.root.as_str())
            || state.folders.iter().any(|(other,b)| other!=id && b.local==*local) {
            continue;
        }
        // Never recursively remove a user's custom subfolders or legacy local grouping.
        let members=lib.index().items_in_folders(std::slice::from_ref(local))?;
        if !lib.folders().hijas(Some(local)).is_empty() ||
            members.iter().any(|item| !memberships.contains_key(item)) {
            lib.move_folder(local,None,None)?;
            archived += 1;
        } else {
            lib.delete_folder(local)?;
        }
        changed=true;
    }
    if targeted.is_none() {
        state.folders.retain(|id, b| b.disabled || ids.contains(id));
    }
    for f in &snap.folders {
        if single.is_some_and(|id| id != f.id) { continue; }
        // A journal round may pull unrelated changes, but never edits the directory.
        if targeted.is_some() && (f.skip || !state.folders.get(&f.id)
            .is_some_and(|b| lib.folders().existe(&b.local))) { continue; }
        let b = state.folders.entry(f.id.clone()).or_default();
        if b.disabled { continue; }
        if !lib.folders().existe(&b.local) {
            let pending = state
                .creating
                .iter()
                .find(|(k, t)| **t == f.title && lib.folders().existe(k))
                .map(|(k, _)| k.clone());
            b.local = match pending {
                Some(k) => {
                    state.creating.remove(&k);
                    k
                }
                None => lib.carpeta_automatica(&f.title, Some(&state.root), false)?,
            };
            b.title = f.title.clone();
            b.videos.clear();
            b.checked_ms = 0;
            b.reported = None;
            changed = true;
        }
        let local = &b.local;
        let name = lib.folders().get(local).unwrap().name.clone();
        if targeted.is_none() && name != f.title {
            if b.title == f.title {
                actions.push(json!({"kind":"rename","id":f.id,"old":f.title,"title":name}));
            } else {
                lib.rename_folder(local, &f.title)?;
                changed = true;
            }
        }
        if targeted.is_none() { b.title = f.title.clone(); }
        // A directory-only entry never changes the last known memberships.
        if f.skip {
            continue;
        }
        b.checked_ms = checked;
        b.reported = f.reported;
        for (code, title) in &f.videos {
            if !links.contains_key(code) && !b.videos.contains(code) {
                links.insert(code.clone(), vec![bookmark(lib, code, title)?]);
            }
        }
        for (code, cards) in &links {
            if state.pending.contains_key(code) { continue; }
            let here: Vec<_> = cards
                .iter()
                .filter(|id| memberships.get(*id).is_some_and(|s| s.contains(local)))
                .collect();
            let on_server = f.videos.contains_key(code);
            // Known invalid IDs protect only themselves. Anonymous gaps protect all absences.
            if f.unavailable.contains(code)
                || (f.missing > f.unavailable.len() && !on_server && b.videos.contains(code))
            {
                continue;
            }
            if on_server == !here.is_empty() {
                continue;
            }
            if on_server != b.videos.contains(code) {
                if on_server {
                    edits
                        .entry(cards[0].clone())
                        .or_default()
                        .0
                        .push(local.clone());
                } else {
                    for id in here {
                        edits.entry(id.clone()).or_default().1.push(local.clone());
                    }
                }
            } else if on_server {
                ops.entry(code.clone()).or_default().1.push(f.id.clone());
            } else {
                ops.entry(code.clone()).or_default().0.push(f.id.clone());
            }
        }
        if f.missing <= f.unavailable.len() {
            b.videos.retain(|code| f.unavailable.contains(code) || state.pending.contains_key(code));
        }
        b.videos.extend(f.videos.keys().filter(|code| !state.pending.contains_key(*code)).cloned());
    }
    for (id, (add, del)) in edits {
        let mut item = lib.load_item(&id)?;
        item.folders.retain(|f| !del.contains(f));
        item.folders.extend(add);
        lib.save_item(&item)?;
        changed = true;
    }
    if let Some(mut plan) = targeted {
        plan["changed"] = json!(changed);
        write_atomic(&path, &serde_json::to_vec_pretty(&state).unwrap())?;
        return Ok(plan);
    }
    if single.is_some() {
        write_atomic(&path, &serde_json::to_vec_pretty(&state).unwrap())?;
        return Ok(json!({"tipo":"bili","changed":changed,"actions":[],"checked":1,
            "missing":snap.folders.iter().filter(|f| !f.skip).map(|f| f.missing).sum::<usize>()}));
    }
    for f in lib.folders().hijas(Some(&state.root)) {
        if state.detached.contains(&f.id) || state.folders.values().any(|b| b.local == f.id) {
            continue;
        }
        if snap.folders.iter().any(|r| r.title == f.name) {
            continue;
        }
        state.creating.insert(f.id.clone(), f.name.clone());
        actions.push(json!({"kind":"create","title":f.name}));
    }
    // Resolve new folder IDs before moving any video out of its original folder.
    if !actions.iter().any(|a| a["kind"] == "create") {
        for (code, (add, del)) in ops {
            actions.push(json!({"kind":"membership","bv":code,"add":add,"del":del}));
        }
    }
    // A move is atomic across folders. Re-read both ends before sending any writes.
    let verify_all = partial && !actions.is_empty();
    if verify_all {
        actions.clear();
    }
    write_atomic(&path, &serde_json::to_vec_pretty(&state).unwrap())?;
    Ok(
        json!({"tipo":"bili","uid":snap.uid,"actions":actions,"changed":changed,"removed":missing.len(),"archived":archived,"count":ids.len(),"verify_all":verify_all,"checked":snap.folders.iter().filter(|f|!f.skip).count(),"missing":snap.folders.iter().map(|f| f.missing).sum::<usize>()}),
    )
}
#[cfg(test)]
mod tests {
    use super::*;
    fn shot(a: bool, b: bool) -> Snapshot {
        let mut folders = vec![];
        for (id, has) in [("1", a), ("2", b)] {
            folders.push(Folder {
                id: id.into(),
                title: format!("收藏{id}"),
                missing: 0,
                skip: false,
                reported: None,
                unavailable: Set::new(),
                videos: if has {
                    Map::from([("BV1xx411c7mD".into(), "电影".into())])
                } else {
                    Map::new()
                },
            });
        }
        Snapshot {
            refresh: None,
            uid: "123".into(),
            folders,
            targets: Set::new(),
            removed: Set::new(),
        }
    }
    #[test]
    fn refresh_one_keeps_other_folder_and_never_writes() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("single.grimorio"), "test").unwrap();
        sync(&mut lib, &shot(true, false)).unwrap();
        let mut snap = shot(false, true);
        snap.refresh = Some("2".into());
        assert!(sync(&mut lib, &snap).is_err());
        snap.folders[0].skip = true;
        let result = sync(&mut lib, &snap).unwrap();
        assert_eq!(result["actions"], json!([]));
        let state: State = serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap();
        for id in ["1","2"] {
            assert_eq!(lib.index().items_in_folders(&[state.folders[id].local.clone()]).unwrap().len(), 1);
        }
    }
    #[test]
    fn refresh_does_not_acknowledge_pending_moves() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("queued.grimorio"), "test").unwrap();
        sync(&mut lib, &shot(true, false)).unwrap();
        let path = lib.root().join("bilibili.json");
        let mut state: State = serde_json::from_slice(&std::fs::read(&path).unwrap()).unwrap();
        let code = "BV1xx411c7mD";
        state.pending.insert(code.into(), journal::Entry {
            desired: Map::from([("1".into(), false), ("2".into(), true)]),
            issued: Set::from(["1".into(), "2".into()]),
        });
        write_atomic(&path, &serde_json::to_vec(&state).unwrap()).unwrap();
        let mut snap = shot(false, true);
        snap.refresh = Some("1".into());
        snap.folders[1].skip = true;
        assert_eq!(sync(&mut lib, &snap).unwrap()["actions"], json!([]));
        let after: State = serde_json::from_slice(&std::fs::read(&path).unwrap()).unwrap();
        assert!(state.pending == after.pending);
        assert!(after.folders["1"].videos.contains(code));
    }
    #[test]
    fn excluded_folder_keeps_members_without_writes() {
        let d=tempfile::tempdir().unwrap();
        let mut lib=Library::create(&d.path().join("prefs.grimorio"),"prefs").unwrap();
        sync(&mut lib,&shot(true,false)).unwrap();
        let state:State=serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap();
        let a=state.folders["1"].local.clone();
        // A read already in flight can return a complete snapshot after saving.
        let in_flight=shot(false,false);
        set_preferences(&lib,&Map::from([(a.clone(),true)])).unwrap();
        assert_eq!(sync(&mut lib,&in_flight).unwrap()["actions"],json!([]));
        assert_eq!(preferences(&lib).unwrap()[&a],(true,true));
        let card=lib.index().items_in_folders(&[a.clone()]).unwrap()[0].clone();
        assert!(hidden_cards(&lib).unwrap().contains(&card));
        let query=crate::Query::default();
        assert_eq!(crate::Vista::desde(&mut lib,&query).unwrap().len(),0);
        assert_eq!(crate::mcp::plan(&lib,"search_items",&json!({})).unwrap().0["items"],json!([]));
        assert!(!crate::mcp::plan(&lib,"list_folders",&json!({})).unwrap().0["folders"].as_array().unwrap().iter().any(|f| f["id"]==a));
        let index=lib.create_index_folder("参考").unwrap();
        lib.set_item_folders(&card,&[a.clone(),index]).unwrap();
        assert!(!hidden_cards(&lib).unwrap().contains(&card));
        assert_eq!(crate::Vista::desde(&mut lib,&query).unwrap().len(),1);
        assert_eq!(crate::mcp::plan(&lib,"search_items",&json!({})).unwrap().0["items"][0]["id"],card);
        lib.set_item_folders(&card,&[a.clone()]).unwrap();
        assert_eq!(preferences(&lib).unwrap()[&a],(true,true));
        let mut snap=shot(false,false);
        snap.folders[0].skip=true;
        assert_eq!(sync(&mut lib,&snap).unwrap()["actions"],json!([]));
        assert_eq!(lib.index().items_in_folders(&[a.clone()]).unwrap().len(),1);
        set_preferences(&lib,&Map::from([(a.clone(),false)])).unwrap();
        sync(&mut lib,&shot(false,false)).unwrap();
        assert!(lib.index().items_in_folders(&[a]).unwrap().is_empty());
    }
    #[test]
    fn create_then_move() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("t.grimorio"), "t").unwrap();
        let mut snap = shot(true, false);
        sync(&mut lib, &snap).unwrap();
        let state: State =
            serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap())
                .unwrap();
        let card = lib
            .index()
            .items_in_folders(&[state.folders["1"].local.clone()])
            .unwrap()[0]
            .clone();
        let new = lib.create_folder("新建", Some(&state.root)).unwrap();
        lib.set_item_folders(&card, &[new.clone()]).unwrap();
        assert_eq!(
            sync(&mut lib, &snap).unwrap()["actions"],
            json!([{"kind":"create","title":"新建"}])
        );
        snap.folders.push(Folder {
            id: "3".into(),
            title: "新建".into(),
            missing: 0,
            skip: false,
            reported: None,
            unavailable: Set::new(),
            videos: Map::new(),
        });
        assert_eq!(
            sync(&mut lib, &snap).unwrap()["actions"],
            json!([{"kind":"membership","bv":"BV1xx411c7mD","del":["1"],"add":["3"]}])
        );
        let videos = std::mem::take(&mut snap.folders[0].videos);
        snap.folders[2].videos = videos;
        lib.rename_folder(&new, "改名").unwrap();
        assert_eq!(
            sync(&mut lib, &snap).unwrap()["actions"],
            json!([{"kind":"rename","id":"3","title":"改名","old":"新建"}])
        );
        snap.folders[2].title = "远端".into();
        assert_eq!(sync(&mut lib, &snap).unwrap()["actions"], json!([]));
        assert_eq!(lib.folders().get(&new).unwrap().name, "远端");
    }

    #[test]
    fn invalid_id_does_not_hide_other_removals() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("invalid.grimorio"), "t").unwrap();
        let mut initial = shot(true, false);
        initial.folders[0]
            .videos
            .insert("BV1xx411c7mE".into(), "other".into());
        sync(&mut lib, &initial).unwrap();
        let state: State =
            serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap())
                .unwrap();
        let a = state.folders["1"].local.clone();
        let mut filtered = shot(false, false);
        filtered.folders[0].missing = 1;
        filtered.folders[0]
            .unavailable
            .insert("BV1xx411c7mD".into());
        assert_eq!(sync(&mut lib, &filtered).unwrap()["actions"], json!([]));
        let ids = lib.index().items_in_folders(&[a]).unwrap();
        assert_eq!(ids.len(), 1);
        assert!(lib
            .load_item(&ids[0])
            .unwrap()
            .name
            .contains("BV1xx411c7mD"));
    }

    #[test]
    fn filtered_page_preserves_memberships() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("filtered.grimorio"), "t").unwrap();
        sync(&mut lib, &shot(true, false)).unwrap();
        let state: State =
            serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap())
                .unwrap();
        let a = state.folders["1"].local.clone();
        let mut filtered = shot(false, true);
        filtered.folders[0].missing = 1;
        for _ in 0..2 {
            let result = sync(&mut lib, &filtered).unwrap();
            assert_eq!(result["missing"], 1);
            assert_eq!(result["actions"], json!([]));
            assert_eq!(lib.index().items_in_folders(&[a.clone()]).unwrap().len(), 1);
        }
        assert_eq!(
            sync(&mut lib, &shot(false, true)).unwrap()["actions"],
            json!([])
        );
        assert!(lib.index().items_in_folders(&[a]).unwrap().is_empty());
    }

    #[test]
    fn partial_checks_keep_unvisited_folders_and_defer_moves() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("partial.grimorio"), "t").unwrap();
        sync(&mut lib, &shot(true, false)).unwrap();
        let read = || -> State {
            serde_json::from_slice(
                &std::fs::read(d.path().join("partial.grimorio/bilibili.json")).unwrap(),
            )
            .unwrap()
        };
        let before = read();
        let a = before.folders["1"].local.clone();
        let b = before.folders["2"].local.clone();
        let mut part = shot(false, false);
        part.folders[0].skip = true;
        part.folders[1].reported = Some(0);
        assert_eq!(sync(&mut lib, &part).unwrap()["checked"], 1);
        assert_eq!(
            read().folders["1"].checked_ms,
            before.folders["1"].checked_ms
        );
        assert_eq!(read().folders["2"].reported, Some(0));
        let card = lib.index().items_in_folders(&[a]).unwrap()[0].clone();
        lib.set_item_folders(&card, &[b]).unwrap();
        let out = sync(&mut lib, &part).unwrap();
        assert_eq!(out["actions"], json!([]));
        assert_eq!(out["verify_all"], true);
        assert_eq!(
            sync(&mut lib, &shot(true, false)).unwrap()["actions"],
            json!([{"kind":"membership","bv":"BV1xx411c7mD","add":["2"],"del":["1"]}])
        );
    }
    #[test]
    fn references_never_change_remote_memberships() {
        let d=tempfile::tempdir().unwrap();
        let root=d.path().join("references.grimorio");
        let mut lib=Library::create(&root,"references").unwrap();
        sync(&mut lib,&shot(true,false)).unwrap();
        let state:State=serde_json::from_slice(&std::fs::read(root.join("bilibili.json")).unwrap()).unwrap();
        let src=state.folders["1"].local.clone();
        let id=lib.index().items_in_folders(&[src.clone()]).unwrap()[0].clone();
        let index=lib.create_index_folder("参考").unwrap();
        let child=lib.create_folder("混合",Some(&index)).unwrap();
        assert!(lib.folders().is_index(&child));
        assert!(lib.move_folder(&index,Some(&src),None).is_err());
        lib.update_item_folders(&[id.clone()],&[child.clone()],&[src.clone()],&|_,_|{}).unwrap();
        let file=d.path().join("clip.mp4");
        std::fs::write(&file,b"test").unwrap();
        assert!(import::import(&mut lib,&[file.clone()],&ImportOptions{folder:Some(child.clone()),..Default::default()},&|_,_|{}).is_err());
        let local=import::import(&mut lib,&[file],&ImportOptions::default(),&|_,_|{}).unwrap().ids[0].clone();
        lib.update_item_folders(&[local.clone()],&[child.clone()],&[],&|_,_|{}).unwrap();
        assert_eq!(lib.index().items_in_folders(&[child]).unwrap().len(),2);
        assert_eq!(sync(&mut lib,&shot(true,false)).unwrap()["actions"],json!([]));
        lib.delete_folder(&index).unwrap();
        assert!(lib.load_item(&id).unwrap().folders.contains(&src));
        assert!(lib.load_item(&local).is_ok());
        assert_eq!(sync(&mut lib,&shot(true,false)).unwrap()["actions"],json!([]));
    }

    #[test]
    fn confirmed_remote_delete_preserves_index_and_other_folders() {
        let d=tempfile::tempdir().unwrap();
        let path=d.path().join("mirror.grimorio");
        let mut lib=Library::create(&path,"mirror").unwrap();
        sync(&mut lib,&shot(true,true)).unwrap();
        let mapping=path.join("bilibili.json");
        let state:State=serde_json::from_slice(&std::fs::read(&mapping).unwrap()).unwrap();
        let old=state.folders["1"].local.clone();
        let other=state.folders["2"].local.clone();
        let item=lib.index().items_in_folders(&[old.clone()]).unwrap()[0].clone();
        let index=lib.create_index_folder("参考").unwrap();
        lib.update_item_folders(&[item.clone()],&[index.clone()],&[],&|_,_|{}).unwrap();
        let mut snap=shot(true,true);
        snap.folders.remove(0);
        snap.folders[0].skip=true;
        assert!(sync(&mut lib,&snap).is_err());
        assert!(lib.folders().existe(&old));
        snap.removed.insert("1".into());
        let result=sync(&mut lib,&snap).unwrap();
        assert_eq!(result["removed"],1);
        assert_eq!(result["archived"],0);
        assert_eq!(result["actions"],json!([]));
        assert_eq!(result["changed"],true);
        assert!(!lib.folders().existe(&old));
        let card=lib.load_item(&item).unwrap();
        assert!(!card.folders.contains(&old));
        assert!(card.folders.contains(&other) && card.folders.contains(&index));
        assert_eq!(lib.index().count().unwrap(),1);
        let catalog=cover_catalog(&lib).unwrap();
        assert_eq!(catalog["cards"][&item],"BV1xx411c7mD");
        assert_eq!(catalog["cards"].as_object().unwrap().len(),1);
        snap.removed.clear();
        assert_eq!(sync(&mut lib,&snap).unwrap()["actions"],json!([]));
        lib.deshacer(&|_,_|{}).unwrap();
        assert!(lib.folders().existe(&old));
        snap.folders[0].skip=false;
        assert_eq!(sync(&mut lib,&snap).unwrap()["actions"],json!([]));
    }

    #[test]
    fn remote_delete_shelters_custom_children() {
        let d=tempfile::tempdir().unwrap();
        let mut lib=Library::create(&d.path().join("child.grimorio"),"child").unwrap();
        sync(&mut lib,&shot(true,false)).unwrap();
        let state:State=serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap();
        let old=state.folders["1"].local.clone();
        let child=lib.create_folder("本地子目录",Some(&old)).unwrap();
        let mut snap=shot(true,false);
        snap.folders.remove(0);
        snap.removed.insert("1".into());
        let result=sync(&mut lib,&snap).unwrap();
        assert_eq!(result["archived"],1);
        assert_eq!(result["actions"],json!([]));
        assert!(lib.folders().get(&old).unwrap().parent.is_none());
        assert_eq!(lib.folders().get(&child).unwrap().parent.as_ref(),Some(&old));
    }

    #[test]
    fn mixed() {
        let d = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&d.path().join("a.grimorio"), "a").unwrap();
        assert_eq!(
            sync(&mut lib, &shot(true, true)).unwrap()["actions"],
            json!([])
        );
        let state: State =
            serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap())
                .unwrap();
        let a = state.folders["1"].local.clone();
        let b = state.folders["2"].local.clone();
        let id = lib.index().items_in_folders(&[a.clone()]).unwrap()[0].clone();
        assert_eq!(
            lib.index().items_in_folders(&[b.clone()]).unwrap(),
            vec![id.clone()]
        );
        let file = d.path().join("local.mp4");
        std::fs::write(&file, b"test").unwrap();
        let local = import::import(
            &mut lib,
            &[file],
            &ImportOptions {
                folder: Some(a.clone()),
                ..Default::default()
            },
            &|_, _| {},
        )
        .unwrap()
        .ids[0]
            .clone();
        assert_eq!(
            sync(&mut lib, &shot(true, false)).unwrap()["actions"],
            json!([])
        );
        lib.set_item_folders(&id, &[b.clone()]).unwrap();
        let out = sync(&mut lib, &shot(true, false)).unwrap();
        assert_eq!(
            out["actions"],
            json!([{"kind":"membership","bv":"BV1xx411c7mD","add":["2"],"del":["1"]}])
        );
        assert_eq!(
            sync(&mut lib, &shot(false, true)).unwrap()["actions"],
            json!([])
        );
        let mut remote = shot(false, true);
        remote.folders.remove(0);
        remote.removed.insert("1".into());
        assert_eq!(sync(&mut lib, &remote).unwrap()["actions"], json!([]));
        assert!(lib.load_item(&local).unwrap().folders.contains(&a));
        assert!(lib.folders().get(&a).unwrap().parent.is_none());
        remote.uid = "456".into();
        assert!(sync(&mut lib, &remote).is_err());
    }
}
