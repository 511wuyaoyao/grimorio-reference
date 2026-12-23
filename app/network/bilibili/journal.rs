//! Compact local membership operations against the last confirmed server state.
use super::*;

pub(super) use crate::network::Entry;

fn cards(lib: &Library) -> Result<Map<String, (Set<String>, Set<String>)>> {
    let mut stmt = lib.index().conn.prepare(
        "SELECT i.id,i.source,f.folder_id FROM items i LEFT JOIN item_folders f ON i.id=f.item_id
         WHERE i.ext IN ('html','htm') AND i.trashed=0 AND i.source LIKE '%bilibili.com/video/%'",
    )?;
    let mut rows = stmt.query([])?;
    let mut result = Map::new();
    while let Some(row) = rows.next()? {
        let source: String = row.get(1)?;
        if let Some(code) = bv(&source) {
            let (ids, folders) = result
                .entry(code.to_owned())
                .or_insert_with(|| (Set::new(), Set::new()));
            ids.insert(row.get::<_, String>(0)?);
            if let Some(folder) = row.get::<_, Option<String>>(2)? {
                folders.insert(folder);
            }
        }
    }
    Ok(result)
}

pub(crate) fn record(lib: &Library, ids: &[String], folders: &[String], aviso: &crate::Aviso) {
    match update(lib, ids, folders) {
        Ok(Some(count)) => {
            aviso.manda(&serde_json::to_vec(&json!({"tipo":"bili_queue","count":count})).unwrap())
        }
        Ok(None) => (),
        Err(e) => crate::eventos::error(
            aviso,
            0,
            &format!("本地已修改，收藏同步队列保存失败，请手动核对：{e}"),
        ),
    }
}

fn update(lib: &Library, ids: &[String], folders: &[String]) -> Result<Option<usize>> {
    let path = lib.root().join("bilibili.json");
    if !path.try_exists()? || ids.is_empty() || folders.is_empty() {
        return Ok(None);
    }
    let mut state: State = serde_json::from_slice(&std::fs::read(&path)?)
        .map_err(|_| Error::Invalid("B站映射损坏".into()))?;
    let touched: Set<_> = folders.iter().collect();
    if !state.folders.values().any(|b| touched.contains(&b.local)) {
        return Ok(None);
    }
    let network = lib.folders().con_descendientes(&state.root);
    if folders
        .iter()
        .any(|id| network.contains(id) && !state.folders.values().any(|b| &b.local == id))
    {
        return Ok(None);
    }
    let edited: Set<_> = ids.iter().cloned().collect();
    let before = state.pending.clone();
    for (code, (items, local)) in cards(lib)? {
        if items.is_disjoint(&edited) {
            continue;
        }
        let mut entry = state.pending.remove(&code).unwrap_or_default();
        for (remote, b) in &state.folders {
            if b.disabled || !touched.contains(&b.local) {
                continue;
            }
            let want = local.contains(&b.local);
            entry.update(remote,b.videos.contains(&code),want);
        }
        if !entry.desired.is_empty() {
            state.pending.insert(code, entry);
        }
    }
    state.conflicts.retain(|bv, _| state.pending.contains_key(bv));
    if before == state.pending {
        return Ok(None);
    }
    write_atomic(&path, &serde_json::to_vec_pretty(&state).unwrap())?;
    Ok(Some(state.pending.len()))
}

// Compare all observed memberships before advancing any baseline for this BV.
fn conflict(code: &str, entry: &Entry, bindings: &Map<String, Binding>,
            checked: &Map<String, &Folder>) -> Option<String> {
    let mut remote_changes = Vec::new();
    let mut diverged = false;
    let mut outside = false;
    let mut lost_source = false;
    for (id, f) in checked {
        let Some(b) = bindings.get(id) else { continue };
        if b.disabled { continue; }
        let base = b.videos.contains(code);
        let remote = f.videos.contains_key(code);
        let local = entry.desired.get(id).copied().unwrap_or(base);
        if f.unavailable.contains(code) || (!remote && f.missing > f.unavailable.len()) {
            continue; // Requested endpoints are validated separately.
        }
        diverged |= local != remote;
        if base != remote {
            outside |= !entry.desired.contains_key(id);
            lost_source |= base && !remote;
            remote_changes.push(format!("{}「{}」", if remote {"加入"} else {"移出"}, f.title));
        }
    }
    // A sent move can be partially visible. Never recreate a missing destination
    // after the source disappeared: this may be a move to an unscanned folder.
    let missing_target = entry.desired.iter().any(|(id,want)| *want &&
        !checked[id].videos.contains_key(code));
    if diverged && !remote_changes.is_empty() &&
        (outside || entry.issued.is_empty() || (lost_source && missing_target &&
            entry.desired.iter().any(|(id,want)| !*want && bindings.get(id).is_some_and(|b| b.videos.contains(code))))) {
        return Some(format!("B 站已{}，与本地归属不一致", remote_changes.join("、")));
    }
    None
}

pub(super) fn reconcile(lib: &Library, state: &mut State, snap: &Snapshot) -> Result<Value> {
    let wanted: Set<_> = state
        .pending
        .values()
        .flat_map(|e| e.desired.keys().cloned())
        .collect();
    let checked: Map<_, _> = snap
        .folders
        .iter()
        .filter(|f| !f.skip)
        .map(|f| (f.id.clone(), f))
        .collect();
    if !snap.targets.is_subset(&checked.keys().cloned().collect()) {
        return Err(Error::Invalid(
            "目标收藏夹已变化，已停止提交，请核对目录".into(),
        ));
    }
    if !wanted.is_subset(&checked.keys().cloned().collect()) {
        return Ok(json!({"tipo":"bili","replan":true}));
    }
    let local = cards(lib)?;
    let mut actions = vec![];
    let previous_conflicts = std::mem::take(&mut state.conflicts);
    for (code, entry) in &mut state.pending {
        let Some((_, folders)) = local.get(code) else {
            return Err(Error::Invalid("移动的卡片已不可用，已暂停写回".into()));
        };
        // An engine-level undo may have run without a UI notification.
        // Drop only a completely reverted, never-issued operation.
        if entry.issued.is_empty()
            && entry.desired.keys().all(|id| {
                state.folders.get(id).is_some_and(|b| {
                    lib.folders().existe(&b.local)
                        && folders.contains(&b.local) == b.videos.contains(code)
                })
            })
        {
            entry.desired.clear();
            continue;
        }
        if let Some(reason) = previous_conflicts.get(code) {
            if state.folders.iter().any(|(id,b)| !b.disabled && !checked.contains_key(id)) {
                state.conflicts.insert(code.clone(), reason.clone());
                continue;
            }
        }
        if let Some(reason) = conflict(code, entry, &state.folders, &checked) {
            state.conflicts.insert(code.clone(), reason);
            continue;
        }
        let mut add = vec![];
        let mut del = vec![];
        for (id, want) in &entry.desired {
            let b = state
                .folders
                .get_mut(id)
                .ok_or_else(|| Error::Invalid("收藏夹绑定已失效".into()))?;
            if b.disabled || !lib.folders().existe(&b.local) || folders.contains(&b.local) != *want {
                return Err(Error::Invalid("本地归属已变化，已暂停过期操作".into()));
            }
            let f = checked[id];
            let present = f.videos.contains_key(code);
            if f.unavailable.contains(code) || (!present && f.missing > f.unavailable.len()) {
                return Err(Error::Invalid(
                    "无法确认待移动视频的远端归属，已保留队列".into(),
                ));
            }
            if present {
                b.videos.insert(code.clone());
            } else {
                b.videos.remove(code);
            }
            if present != *want {
                if *want {
                    add.push(id.clone())
                } else {
                    del.push(id.clone())
                }
            }
        }
        entry.issued = add.iter().chain(&del).cloned().collect();
        entry.desired.retain(|id, _| entry.issued.contains(id));
        if !entry.issued.is_empty() {
            actions.push(json!({"kind":"membership","bv":code,"add":add,"del":del}));
        }
    }
    state.pending.retain(|_, e| !e.desired.is_empty());
    Ok(
        json!({"tipo":"bili","uid":state.uid,"actions":actions,"targeted":true,
               "conflicts":state.conflicts.len(),"checked":checked.len(),"count":snap.folders.len()}),
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    const BV: &str = "BV1xx411c7mD";
    fn snapshot(at: &str, targets: &[&str]) -> Snapshot {
        let fs: Vec<_> = ["1", "2", "3", "4"]
            .iter()
            .map(|&id| {
                json!({
                    "id":id,"title":id,"skip": !targets.is_empty() && !targets.contains(&id),
                    "videos":if id==at {json!({(BV):"film"})} else {json!({})}
                })
            })
            .collect();
        serde_json::from_value(json!({"uid":"23","targets":targets,"folders":fs})).unwrap()
    }
    fn read(lib: &Library) -> State {
        serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap()
    }
    fn move_to(lib: &mut Library, from: &str, to: &str) {
        let s = read(lib);
        let a = s.folders[from].local.clone();
        let b = s.folders[to].local.clone();
        let id = lib.index().items_in_folders(&[a.clone()]).unwrap()[0].clone();
        lib.set_item_folders(&id, &[b.clone()]).unwrap();
        update(lib, &[id], &[a, b]).unwrap();
    }
    #[test]
    fn divergent_move_blocks_only_that_video_and_pulls_new_cards() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("three.grimorio");
        let mut lib = Library::create(&root, "queue").unwrap();
        sync(&mut lib, &snapshot("1", &[])).unwrap();
        move_to(&mut lib, "1", "2");
        let mut snap = snapshot("3", &["1","2","3"]);
        let new = "BV1Test00001";
        snap.folders[0].videos.insert(new.into(),"film2".into());
        let result=sync(&mut lib,&snap).unwrap();
        assert_eq!(result["actions"],json!([]));
        assert_eq!(result["conflicts"],1);
        assert_eq!(result["changed"],true);
        let s=read(&lib);
        assert!(s.folders["1"].videos.contains(BV));
        assert!(s.folders["1"].videos.contains(new));
        assert!(cards(&lib).unwrap()[new].1.contains(&s.folders["1"].local));
        assert!(cards(&lib).unwrap()[BV].1.contains(&s.folders["2"].local));
        assert!(!cards(&lib).unwrap()[BV].1.contains(&s.folders["3"].local));
        drop(lib);
        let mut lib=Library::open(&root).unwrap();
        let short=sync(&mut lib,&snapshot("3",&["1","2"])).unwrap();
        assert_eq!(short["actions"],json!([]));
        assert_eq!(short["conflicts"],1);
        let matched=sync(&mut lib,&snapshot("2",&["1","2","3","4"])).unwrap();
        assert_eq!(matched["actions"],json!([]));
        assert!(read(&lib).pending.is_empty());
        assert!(read(&lib).conflicts.is_empty());
    }

    #[test]
    fn incoming_favorites_do_not_wait_for_move_readback() {
        let tmp=tempfile::tempdir().unwrap();
        let mut lib=Library::create(&tmp.path().join("in.grimorio"),"queue").unwrap();
        sync(&mut lib,&snapshot("1",&[])).unwrap();
        move_to(&mut lib,"1","2");
        let mut snap=snapshot("1",&["1","2"]);
        snap.folders[0].videos.insert("BV1Test00001".into(),"first".into());
        snap.folders[0].videos.insert("BV1Test00002".into(),"second".into());
        let result=sync(&mut lib,&snap).unwrap();
        assert_eq!(result["actions"],json!([{"kind":"membership","bv":BV,"add":["2"],"del":["1"]}]));
        assert_eq!(result["changed"],true);
        assert_eq!(cards(&lib).unwrap().len(),3);
        assert_eq!(sync(&mut lib,&snap).unwrap()["changed"],false);
        let lost=sync(&mut lib,&snapshot("3",&["1","2"])).unwrap();
        assert_eq!(lost["actions"],json!([]));
        assert_eq!(lost["conflicts"],1);
    }

    #[test]
    fn compact_restart_and_verify_only_endpoints() {
        let tmp = tempfile::tempdir().unwrap();
        let root = tmp.path().join("q.grimorio");
        let mut lib = Library::create(&root, "queue").unwrap();
        sync(&mut lib, &snapshot("1", &[])).unwrap();
        move_to(&mut lib, "1", "2");
        move_to(&mut lib, "2", "1");
        assert!(read(&lib).pending.is_empty());
        move_to(&mut lib, "1", "2");
        move_to(&mut lib, "2", "3");
        assert_eq!(read(&lib).pending[BV].desired.len(), 2);
        drop(lib);
        let mut lib = Library::open(&root).unwrap();
        let short = sync(&mut lib, &snapshot("1", &["1"])).unwrap();
        assert_eq!(short["replan"], true);
        let mut uncertain = snapshot("1", &["1", "3"]);
        uncertain.folders[2].missing = 1;
        assert!(sync(&mut lib, &uncertain).is_err());
        let result = sync(&mut lib, &snapshot("1", &["1", "3"])).unwrap();
        assert_eq!(result["checked"], 2);
        assert_eq!(
            result["actions"],
            json!([{"kind":"membership","bv":BV,"add":["3"],"del":["1"]}])
        );
        assert!(!read(&lib).pending.is_empty());
        assert_eq!(
            sync(&mut lib, &snapshot("3", &["1", "3"])).unwrap()["actions"],
            json!([])
        );
        assert!(read(&lib).pending.is_empty());
        assert!(read(&lib).folders["3"].videos.contains(BV));
    }

    #[test]
    fn reverse_during_write_preserves_latest_intent() {
        let tmp = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&tmp.path().join("q.grimorio"), "queue").unwrap();
        sync(&mut lib, &snapshot("1", &[])).unwrap();
        move_to(&mut lib, "1", "2");
        sync(&mut lib, &snapshot("1", &["1", "2"])).unwrap();
        move_to(&mut lib, "2", "1");
        let result = sync(&mut lib, &snapshot("2", &["1", "2"])).unwrap();
        assert_eq!(
            result["actions"],
            json!([{"kind":"membership","bv":BV,"add":["1"],"del":["2"]}])
        );
        assert!(read(&lib).pending.contains_key(BV));
    }
}
