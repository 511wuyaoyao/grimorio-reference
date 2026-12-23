//! A move is an explicit change between two bound folders. Never infer a
//! remote action from a partial directory, a local import or an index drop.
use super::*;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
struct Move {
    from: String,
    to: String,
    #[serde(default)]
    issued: bool,
    #[serde(default)]
    next: Option<String>,
}

fn pending(s: &Value) -> Result<Map<String, Move>> {
    if s["pending"].is_null() {
        return Ok(Map::new());
    }
    serde_json::from_value(s["pending"].clone()).map_err(|_| invalid("抖音待同步记录损坏"))
}
pub(super) fn state(lib: &Library) -> Result<Value> {
    let path = lib.root().join("douyin.json");
    if !path.try_exists()? {
        return Ok(json!({}));
    }
    serde_json::from_slice(&std::fs::read(path)?).map_err(|_| invalid("抖音映射损坏"))
}
fn save(lib: &Library, mut s: Value, q: Map<String, Move>) -> Result<()> {
    s["pending"] = json!(q);
    write_atomic(
        &lib.root().join("douyin.json"),
        &serde_json::to_vec(&s).unwrap(),
    )?;
    Ok(())
}
pub(super) fn protected(s: &Value) -> Result<Set<String>> {
    let mut ids = Set::new();
    for m in pending(s)?.values() {
        ids.insert(m.from.clone());
        ids.insert(m.to.clone());
        ids.extend(m.next.iter().cloned());
    }
    Ok(ids)
}
pub(super) fn bound(s: &Value) -> Map<String, String> {
    s["bindings"]
        .as_object()
        .into_iter()
        .flatten()
        .filter_map(|(remote, b)| Some((b["local"].as_str()?.to_owned(), remote.clone())))
        .collect()
}
pub fn validate(lib: &Library, ids: &[String], add: &[String], remove: &[String]) -> Result<()> {
    if add.len() != 1 || remove.len() != 1 || add == remove || ids.is_empty() {
        return Err(invalid("仅支持在两个已绑定的抖音收藏夹之间移动作品"));
    }
    let s = state(lib)?;
    let bindings = bound(&s);
    if !bindings.contains_key(&add[0])
        || !bindings.contains_key(&remove[0])
        || [&add[0], &remove[0]]
            .iter()
            .any(|id| s["hidden"][*id] == true)
    {
        return Err(invalid("请选择已启用的抖音收藏夹"));
    }
    for id in ids {
        let item = lib.load_item(id)?;
        if !accepts(&item.ext, item.source.as_deref())
            || !item.folders.contains(&remove[0])
            || item.folders.contains(&add[0])
        {
            return Err(invalid("作品不在抖音来源夹或已在目标夹，请先刷新"));
        }
    }
    Ok(())
}
pub(super) fn update(lib: &Library, ids: &[String], folders: &[String]) -> Result<Option<usize>> {
    if ids.is_empty() || folders.len() < 2 {
        return Ok(None);
    }
    let s = state(lib)?;
    let bindings = bound(&s);
    let touched: Vec<_> = folders
        .iter()
        .filter_map(|local| bindings.get(local).map(|remote| (local, remote)))
        .collect();
    if touched.len() < 2 {
        return Ok(None);
    }
    let mut q = pending(&s)?;
    let previous = q.clone();
    for id in ids {
        let item = lib.load_item(id)?;
        let Some(code) = item.source.as_deref().and_then(key) else {
            continue;
        };
        let mut source = Vec::new();
        let mut target = Vec::new();
        for (local, remote) in &touched {
            let was = s["bindings"][*remote]["videos"][code] == true;
            let now = item.folders.contains(local);
            if now {
                target.push((*remote).clone())
            }
            if was && !now {
                source.push((*remote).clone())
            }
        }
        if target.len() != 1 {
            continue;
        }
        let to = target.pop().unwrap();
        if let Some(m) = q.get_mut(code) {
            if m.issued {
                m.next = (to != m.to).then_some(to);
            } else if to == m.from {
                q.remove(code);
            } else {
                m.to = to;
            }
        } else if source.len() == 1 || (touched.len() == 2 && source.is_empty()) {
            let from = source
                .pop()
                .unwrap_or_else(|| touched.iter().find(|(_, id)| **id != to).unwrap().1.clone());
            q.insert(
                code.to_owned(),
                Move {
                    from,
                    to,
                    issued: false,
                    next: None,
                },
            );
        }
    }
    if previous == q {
        return Ok(None);
    }
    let count = q.len();
    save(lib, s, q)?;
    Ok(Some(count))
}
pub(super) fn record(lib: &Library, ids: &[String], folders: &[String], aviso: &crate::Aviso) {
    match update(lib, ids, folders) {
        Ok(Some(count)) => {
            aviso.manda(&serde_json::to_vec(&json!({"tipo":"douyin_queue","count":count})).unwrap())
        }
        Ok(None) => (),
        Err(e) => crate::eventos::error(aviso, 0, &format!("抖音移动记录未能保存，请核对：{e}")),
    }
}

// Revalidate after reading both endpoints. The UI can issue a move only
// after this durable mark. A missing reply can never acknowledge the write.
pub fn replan(lib: &Library, code: &str, from: &str, to: &str) -> Result<()> {
    let s = state(lib)?;
    let mut q = pending(&s)?;
    let m = q.get_mut(code).ok_or_else(|| invalid("移动已撤销"))?;
    if !m.issued || m.from != from || m.to != to {
        return Err(invalid("移动已变化，请再同步"));
    }
    let next = m.next.take().ok_or_else(|| invalid("没有待撤销的移动"))?;
    if next == from {
        q.remove(code);
    } else {
        m.to = next;
        m.issued = false;
    }
    save(lib, s, q)
}

pub fn check(
    lib: &Library,
    code: &str,
    from: &str,
    to: &str,
    confirmed: bool,
    retry: bool,
) -> Result<()> {
    let mut s = state(lib)?;
    let mut q = pending(&s)?;
    let m = q.get_mut(code).ok_or_else(|| invalid("移动已撤销或完成"))?;
    if m.from != from || m.to != to || from == to {
        return Err(invalid("抖音移动目标已变化"));
    }
    for id in [from, to] {
        let local = s["bindings"][id]["local"]
            .as_str()
            .ok_or_else(|| invalid("抖音目录已变化"))?;
        if !lib.folders().existe(local) || s["hidden"][local] == true {
            return Err(invalid("收藏夹已停用"));
        }
    }
    if confirmed {
        s["bindings"][from]["scan"] = Value::Null;
        s["bindings"][to]["scan"] = Value::Null;
        s["bindings"][from]["videos"][code] = json!(false);
        s["bindings"][to]["videos"][code] = json!(true);
        if let Some(next) = m.next.take() {
            *m = Move {
                from: to.into(),
                to: next,
                issued: false,
                next: None,
            };
        } else {
            q.remove(code);
        }
    } else {
        if m.issued && (!retry || m.next.is_some()) {
            return Err(invalid("上次移动待确认，未重复提交"));
        }
        m.issued = true;
    }
    save(lib, s, q)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::comandos::{ejecutar, Comando};
    use std::sync::{Arc, Mutex};
    extern "C" fn ignore(_: *mut std::ffi::c_void, _: *const u8, _: u32) {}
    #[test]
    fn mirror_moves_preview_compact_recover_and_preserve_index() {
        let dir = tempfile::tempdir().unwrap();
        let mut lib = Library::create(&dir.path().join("moves.grimorio"), "test").unwrap();
        let batch: Vec<Snapshot> = serde_json::from_value(json!([
            {"id":"1","title":"A","hidden":false},{"id":"2","title":"B","hidden":false},
            {"id":"3","title":"C","hidden":false}
        ]))
        .unwrap();
        sync(&mut lib, &batch).unwrap();
        let code = "7531234567890123456";
        let data: Vec<Snapshot> = serde_json::from_value(json!([
            {"id":"1","title":"A","hidden":false,"count":1,"complete":true,
             "cards":[{"url":format!("https://www.douyin.com/video/{code}"),"title":"test"}]}
        ]))
        .unwrap();
        sync(&mut lib, &data).unwrap();
        let s = state(&lib).unwrap();
        let folder = |k: &str| s["bindings"][k]["local"].as_str().unwrap().to_owned();
        let (a, b, c) = (folder("1"), folder("2"), folder("3"));
        let id = lib.index().items_in_folders(&[a.clone()]).unwrap()[0].clone();
        let index = lib.create_index_folder("主题").unwrap();
        let aviso = crate::Aviso {
            f: ignore,
            usuario: std::ptr::null_mut(),
        };
        let vista = Arc::new(Mutex::new(Arc::new(
            crate::Vista::desde(&mut lib, &crate::Query::default()).unwrap(),
        )));
        let exec = |lib: &mut Library, cmd| ejecutar(lib, &cmd, 1, &aviso, &vista);
        let mv = |from: &str, to: &str| Comando::Mcp {
            tool: "move_items".to_owned(),
            args: json!({"folder":from,"target":to,"ids":[id],"apply":true}),
        };
        let (preview, op) = crate::mcp::plan(
            &lib,
            "move_items",
            &json!({"folder":a,"target":b,"ids":[id]}),
        )
        .unwrap();
        assert!(
            op.is_none()
                && preview["affects_douyin"] == true
                && preview["affects_bilibili"] == false
        );
        assert!(exec(&mut lib, mv(&a, s["root"].as_str().unwrap())).is_err());
        exec(
            &mut lib,
            Comando::CarpetasDeElementos {
                ids: vec![id.clone()],
                anadir: vec![index.clone()],
                quitar: vec![a.clone()],
            },
        )
        .unwrap();
        assert!(pending(&state(&lib).unwrap()).unwrap().is_empty());
        exec(&mut lib, mv(&a, &b)).unwrap();
        assert!(configure(&lib, &Map::from([(b.clone(), true)])).is_err());
        exec(&mut lib, Comando::Deshacer).unwrap();
        assert!(pending(&state(&lib).unwrap()).unwrap().is_empty());
        exec(&mut lib, mv(&a, &b)).unwrap();
        exec(&mut lib, mv(&b, &c)).unwrap();
        let q = pending(&state(&lib).unwrap()).unwrap();
        assert_eq!(
            (&q[code].from, &q[code].to),
            (&"1".to_string(), &"3".to_string())
        );
        sync(&mut lib, &data).unwrap();
        assert!(!lib.load_item(&id).unwrap().folders.contains(&a));
        assert!(check(&lib, code, "1", "2", false, false).is_err());
        check(&lib, code, "1", "3", false, false).unwrap();
        assert!(check(&lib, code, "1", "3", false, false).is_err());
        exec(&mut lib, Comando::Deshacer).unwrap();
        check(&lib, code, "1", "3", true, false).unwrap();
        let q = pending(&state(&lib).unwrap()).unwrap();
        assert_eq!(q[code].from, "3");
        assert_eq!(q[code].to, "2");
        check(&lib, code, "3", "2", true, false).unwrap();
        assert!(pending(&state(&lib).unwrap()).unwrap().is_empty());
        let after = lib.load_item(&id).unwrap();
        assert!(after.folders.contains(&b) && after.folders.contains(&index));
        configure(&lib, &Map::from([(b.clone(), true)])).unwrap();
        assert!(!crate::network::hidden_cards(&lib).unwrap().contains(&id));
        assert!(exec(&mut lib, mv(&b, &c)).is_err());
        configure(&lib, &Map::from([(b.clone(), false)])).unwrap();
        exec(&mut lib, mv(&b, &c)).unwrap();
        check(&lib, code, "2", "3", false, false).unwrap();
        exec(&mut lib, Comando::Deshacer).unwrap();
        replan(&lib, code, "2", "3").unwrap();
        assert!(pending(&state(&lib).unwrap()).unwrap().is_empty());
        assert!(lib.load_item(&id).unwrap().folders.contains(&b));
    }
}
