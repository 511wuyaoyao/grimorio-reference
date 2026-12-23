use super::*;
use crate::bili::sync;

fn shot() -> crate::bili::Snapshot {
    serde_json::from_value(json!({"uid":"123","folders":[
        {"id":"1","title":"来源","videos":{"BV1xx411c7mD":"电影"}},
        {"id":"2","title":"目标","videos":{}}
    ]}))
    .unwrap()
}

#[test]
fn mcp_move_uses_undo_and_mirror_plan() {
    use crate::comandos::{ejecutar, Comando};
    use std::sync::{Arc, Mutex};
    extern "C" fn ignore(_: *mut std::ffi::c_void, _: *const u8, _: u32) {}
    let d = tempfile::tempdir().unwrap();
    let mut lib = Library::create(&d.path().join("mcp.grimorio"), "test").unwrap();
    sync(&mut lib, &shot()).unwrap();
    let state: Value =
        serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap();
    let a = state["folders"]["1"]["local"].as_str().unwrap().to_owned();
    let b = state["folders"]["2"]["local"].as_str().unwrap().to_owned();
    let id = lib.index().items_in_folders(&[a.clone()]).unwrap()[0].clone();
    let mut args = json!({"folder":a,"target":b,"ids":[id]});
    let (preview, op) = crate::mcp::plan(&lib, "move_items", &args).unwrap();
    assert!(op.is_none());
    assert_eq!(preview["affects_bilibili"], true);
    args["apply"] = json!(true);
    let cmd = Comando::Mcp {
        tool: "move_items".into(),
        args,
    };
    let aviso = crate::Aviso {
        f: ignore,
        usuario: std::ptr::null_mut(),
    };
    let vista = Arc::new(Mutex::new(Arc::new(
        crate::Vista::desde(&mut lib, &crate::Query::default()).unwrap(),
    )));
    ejecutar(&mut lib, &cmd, 1, &aviso, &vista).unwrap();
    assert!(ejecutar(&mut lib, &cmd, 2, &aviso, &vista).is_err());
    lib.deshacer(&|_, _| {}).unwrap().unwrap();
    assert!(lib.load_item(&id).unwrap().folders.contains(&a));
    assert_eq!(sync(&mut lib, &shot()).unwrap()["actions"], json!([]));
    ejecutar(&mut lib, &cmd, 3, &aviso, &vista).unwrap();
    let pending = || -> Value {
        serde_json::from_slice::<Value>(
            &std::fs::read(d.path().join("mcp.grimorio/bilibili.json")).unwrap(),
        )
        .unwrap()["pending"]
            .clone()
    };
    assert!(pending().is_object());
    ejecutar(&mut lib, &Comando::Deshacer, 4, &aviso, &vista).unwrap();
    assert!(pending().is_null());
    ejecutar(&mut lib, &Comando::Rehacer, 5, &aviso, &vista).unwrap();
    assert!(pending().is_object());
    assert_eq!(
        sync(&mut lib, &shot()).unwrap()["actions"],
        json!([{"kind":"membership","bv":"BV1xx411c7mD","add":["2"],"del":["1"]}])
    );
}

#[test]
fn folder_management_protects_mirrors_and_linked_paths() {
    let d = tempfile::tempdir().unwrap();
    let mut lib = Library::create(&d.path().join("folders.grimorio"), "test").unwrap();
    sync(&mut lib, &shot()).unwrap();
    let state: Value =
        serde_json::from_slice(&std::fs::read(lib.root().join("bilibili.json")).unwrap()).unwrap();
    let remote = &state["folders"]["2"]["local"];
    let dir = d.path().join("source");
    std::fs::create_dir(&dir).unwrap();
    grimorio_core::vigiladas::anadir_enlazada(&mut lib, dir.to_str().unwrap(), None).unwrap();
    let root = grimorio_core::vigiladas::cargar(lib.root()).unwrap()[0]
        .carpeta
        .clone()
        .unwrap();
    let local = lib.create_folder("local", None).unwrap();
    for apply in [false, true] {
        for folder in [remote.clone(), json!(root)] {
            assert!(plan(
                &lib,
                "delete_folder",
                &json!({"folder":folder,"apply":apply})
            )
            .is_err());
            assert!(plan(
                &lib,
                "move_folder",
                &json!({"folder":folder,"target":local,"apply":apply})
            )
            .is_err());
            assert!(plan(
                &lib,
                "create_folder",
                &json!({"folder":folder,"name":"test","apply":apply})
            )
            .is_err());
        }
        assert!(plan(
            &lib,
            "rename_folder",
            &json!({"folder":remote,"name":"test","apply":apply})
        )
        .is_err());
        assert!(plan(
            &lib,
            "rename_folder",
            &json!({"folder":root,"name":"test","apply":apply})
        )
        .is_ok());
    }
    assert!(plan(&lib, "delete_folder", &json!({"folder":local}))
        .unwrap()
        .1
        .is_none());
    lib.create_folder("new child", Some(&local)).unwrap();
    assert!(plan(&lib, "delete_folder", &json!({"folder":local,"apply":true})).is_err());
}
