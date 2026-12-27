use super::*;

// Keep structure operations on the desktop command queue. Never edit the
// folder tree or disk from the transport process.
pub(super) fn plan_folder(lib: &Library, tool: &str, a: &Args) -> Result<(Value, Option<Comando>)> {
    let tree = lib.folders();
    let network = crate::network::owners(lib)?;
    let watched = grimorio_core::vigiladas::cargar(lib.root())?;
    let linked = |id: &str| {
        watched.iter().any(|w| {
            w.enlazada
                && w.carpeta
                    .as_deref()
                    .is_some_and(|root| tree.seria_ciclo(root, Some(id)))
        })
    };
    let name = a.name.trim();
    let check_name = |parent: &str, except: &str, value: &str| -> Result<()> {
        if value.is_empty() || value.chars().count() > 128 || value.chars().any(char::is_control) {
            return Err(invalid("文件夹名称无效"));
        }
        if tree.folders.iter().any(|f| {
            f.id != except && f.parent.as_deref().unwrap_or("") == parent && f.name == value
        }) {
            return Err(invalid("同级已有同名文件夹"));
        }
        Ok(())
    };
    let check_parent = |parent: &str, index: bool, project: bool| -> Result<()> {
        if parent.is_empty() {
            return Ok(());
        }
        if !tree.existe(parent) || network.contains_key(parent) || tree.is_index(parent) != index || tree.is_project(parent) != project {
            return Err(invalid("上级必须是同类文件夹"));
        }
        if linked(parent) {
            return Err(invalid("引用目录的结构由磁盘管理"));
        }
        crate::comandos::require_group_target(lib, parent)
    };
    if matches!(tool, "create_folder" | "create_index" | "create_project") {
        let project = tool == "create_project";
        let index = project || tool == "create_index";
        check_parent(&a.folder, index, project)?;
        check_name(&a.folder, "", name)?;
        let cmd = if project && a.folder.is_empty() {
            Comando::CrearProyecto { nombre: name.into() }
        } else if index && a.folder.is_empty() {
            Comando::CrearIndice {
                nombre: name.into(),
            }
        } else {
            Comando::CrearCarpeta {
                nombre: name.into(),
                padre: (!a.folder.is_empty()).then(|| a.folder.clone()),
            }
        };
        return Ok((
            json!({"name":name,"parent":a.folder,"kind":if project {"project"} else if index {"index"} else {"local"},"preview":!a.apply}),
            a.apply.then_some(cmd),
        ));
    }

    let f = tree
        .get(&a.folder)
        .ok_or_else(|| invalid("请指定要管理的文件夹 ID"))?;
    let id = f.id.clone();
    if network.contains_key(&id) {
        return Err(invalid("网络镜像目录请在对应平台管理"));
    }
    let mut data = json!({"preview":!a.apply,"id":id,"name":f.name,"parent":f.parent,
        "path":tree.ruta(&id),"kind":if f.project {"project"} else if f.index_only {"index"} else {"local"},"affects_disk":false});
    if matches!(tool, "move_folder" | "delete_folder") {
        if linked(&id)
            || watched
                .iter()
                .filter_map(|w| w.carpeta.as_deref())
                .any(|root| tree.seria_ciclo(&id, Some(root)))
        {
            return Err(invalid("不能移动或删除磁盘关联目录"));
        }
        if network.keys().any(|root| tree.seria_ciclo(&id, Some(root))) {
            return Err(invalid("不能移动或删除包含网络镜像的目录"));
        }
    }
    let cmd = match tool {
        "rename_folder" => {
            check_name(f.parent.as_deref().unwrap_or(""), &id, name)?;
            data["new_name"] = json!(name);
            Comando::RenombrarCarpeta {
                id,
                nombre: name.into(),
            }
        }
        "set_folder_color" => {
            let color = a.color.trim().to_ascii_lowercase();
            let color = (!color.is_empty()).then_some(color);
            tree.clone().colorear(&id, color.as_deref())?;
            data["old_color"] = json!(f.color);
            data["color"] = json!(color);
            Comando::ColorCarpeta { id, color }
        }
        "move_folder" => {
            let parent = (!a.target.is_empty()).then_some(a.target.as_str());
            if parent != f.parent.as_deref() {
                check_parent(&a.target, f.index_only, f.project)?;
                check_name(&a.target, &id, &f.name)?;
            }
            if tree.seria_ciclo(&id, parent) {
                return Err(invalid("不能移入自身或下级目录"));
            }
            let before = (!a.before.is_empty()).then(|| a.before.clone());
            if let Some(b) = &before {
                if b == &id
                    || network.contains_key(b)
                    || !tree.get(b).is_some_and(|s| {
                        s.parent.as_deref() == parent && s.index_only == f.index_only && s.project == f.project
                    })
                {
                    return Err(invalid("before 必须是目标层级的另一同类文件夹"));
                }
            }
            data["target"] = json!(parent);
            data["before"] = json!(before);
            Comando::MoverCarpeta {
                id,
                padre: parent.map(str::to_owned),
                antes_de: before,
            }
        }
        "delete_folder" => {
            let occupied: bool = lib.index().conn.query_row(
                "SELECT EXISTS(SELECT 1 FROM item_folders WHERE folder_id=?1)",
                [&id],
                |row| row.get(0),
            )?;
            if occupied || !tree.hijas(Some(&id)).is_empty() {
                return Err(invalid(
                    "只能删除没有子目录、素材或引用的空文件夹（含回收站关联）",
                ));
            }
            Comando::BorrarCarpeta { id }
        }
        _ => return Err(invalid("未支持的文件夹操作")),
    };
    Ok((data, a.apply.then_some(cmd)))
}
