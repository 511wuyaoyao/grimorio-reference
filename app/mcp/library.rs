#[path = "folders.rs"]
mod folders;

use crate::comandos::Comando;
use grimorio_core::{Error, Library, Result};
use serde::Deserialize;
use serde_json::{json, Value};
use std::collections::BTreeSet;

#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Args {
    #[serde(default)]
    folder: String,
    #[serde(default)]
    query: String,
    #[serde(default)]
    after: String,
    limit: Option<usize>,
    #[serde(default)]
    ids: Vec<String>,
    #[serde(default)]
    target: String,
    #[serde(default)]
    before: String,
    #[serde(default)]
    color: String,
    #[serde(default)]
    name: String,
    #[serde(default)]
    apply: bool,
}
fn invalid(msg: &str) -> Error {
    Error::Invalid(msg.into())
}

pub fn plan(lib: &Library, tool: &str, raw: &Value) -> Result<(Value, Option<Comando>)> {
    let a: Args = serde_json::from_value(raw.clone()).map_err(|_| invalid("参数无效"))?;
    let tree = lib.folders();
    let prefs = crate::network::preferences(lib)?;
    let excluded = crate::network::hidden_folders(lib)?;
    if excluded.contains(&a.folder) || excluded.contains(&a.target) || excluded.contains(&a.before) {
        return Err(invalid("该文件夹未纳入参考库"));
    }
    let network = crate::network::owners(lib)?;
    if !a.folder.is_empty() && !tree.existe(&a.folder) {
        return Err(invalid("来源文件夹不存在"));
    }
    let mut cmd = None;
    let data = match tool {
        "list_folders" => {
            let counts = lib.index().folder_counts()?;
            let list:Vec<_>=tree.folders.iter().filter(|f| !excluded.contains(&f.id)).map(|f|{
                let kind=if f.project {"project"} else if f.index_only {"index"} else if prefs.contains_key(&f.id) {network.get(&f.id).map_or("network_group",|p|p.key)}
                    else if let Some(p)=network.get(&f.id) {if p.record.is_none() {p.key} else {"network_group"}} else {"local"};
                json!({"id":f.id,"name":f.name,"parent":f.parent,"kind":kind,"path":tree.ruta(&f.id),"color":f.color,"position":f.pos,"hidden":prefs.get(&f.id).is_some_and(|p|p.0),"sync_disabled":prefs.get(&f.id).is_some_and(|p|p.1),"direct_count":counts.get(&f.id).copied().unwrap_or_default()})
            }).collect();
            json!({"folders":list})
        }
        "search_items" => {
            let limit = a.limit.unwrap_or(50);
            if !(1..=200).contains(&limit) || a.query.len() > 1024 {
                return Err(invalid("查询超出范围"));
            }
            let hidden=crate::network::hidden_cards(lib)?;
            let mut stmt=lib.index().conn.prepare(
                "SELECT id,name,ext,source,stars FROM items i WHERE trashed=0 AND adult=0 AND id>?1
                 AND (?2='' OR EXISTS(SELECT 1 FROM item_folders f WHERE f.item_id=i.id AND f.folder_id=?2))
                 AND (?3='' OR instr(lower(name),lower(?3))>0 OR instr(source,?3)>0)
                 ORDER BY id")?;
            let mut rows = stmt.query((&a.after, &a.folder, &a.query))?;
            let mut list = Vec::new();
            let mut more = false;
            while let Some(row) = rows.next()? {
                if hidden.contains(&row.get::<_,String>(0)?) {continue}
                if list.len() == limit {
                    more = true;
                    break;
                }
                let source: Option<String> = row.get(3)?;
                list.push(
                    json!({"id":row.get::<_,String>(0)?,"name":row.get::<_,String>(1)?,
                    "ext":row.get::<_,String>(2)?,"bv":source.as_deref().and_then(crate::bili::bv),
                    "stars":row.get::<_,i64>(4)?}),
                );
            }
            let next = if more {
                list.last().unwrap()["id"].clone()
            } else {
                Value::Null
            };
            json!({"items":list,"next":next})
        }
        "create_index" | "create_project" | "create_folder" | "rename_folder" | "move_folder" | "delete_folder" | "set_folder_color" => {
            if (tool == "move_folder" && raw.get("target").is_none())
                || (tool == "set_folder_color" && raw.get("color").is_none()) {
                return Err(invalid("缺少目标或颜色参数"));
            }
            return folders::plan_folder(lib, tool, &a);
        }
        "add_references" | "remove_references" | "move_items" => {
            if a.ids.is_empty()
                || a.ids.len() > 200
                || a.ids.iter().collect::<BTreeSet<_>>().len() != a.ids.len()
            {
                return Err(invalid("请提供 1 至 200 个不重复的素材 ID"));
            }
            if tool != "remove_references" { crate::comandos::require_leaf(lib, &a.target)?; }
            let moving = tool == "move_items";
            let removing = tool == "remove_references";
            if !tree.existe(&a.target) {
                return Err(invalid("目标文件夹不存在"));
            }
            let provider=network.get(&a.target);
            let remote = prefs.contains_key(&a.target);
            if moving {
                if [&a.folder,&a.target].iter().any(|id|prefs.get(*id).is_some_and(|p|p.1)) {
                    return Err(invalid("该收藏夹已停用同步"));
                }
                if a.folder.is_empty()
                    || a.folder == a.target
                    || tree.is_index(&a.folder)
                    || tree.is_index(&a.target)
                    || (network.contains_key(&a.folder) || network.contains_key(&a.target))
                        && !(remote && prefs.contains_key(&a.folder) && provider.is_some_and(|p|p.record.is_some() && network.get(&a.folder).is_some_and(|src|src.key==p.key)))
                {
                    return Err(invalid(
                        "只能在同一平台的两个已绑定收藏夹之间或两个本地文件夹之间移动",
                    ));
                }
            } else if !tree.is_index(&a.target) {
                return Err(invalid("引用操作只允许索引或项目文件夹"));
            }
            let mut check = lib
                .index()
                .conn
                .prepare("SELECT ext,source FROM items WHERE id=?1 AND trashed=0 AND adult=0")?;
            let mut member = lib
                .index()
                .conn
                .prepare("SELECT count(*) FROM item_folders WHERE item_id=?1 AND folder_id=?2")?;
            let hidden=crate::network::hidden_cards(lib)?;
            if a.ids.iter().any(|id|hidden.contains(id)) {return Err(invalid("素材未纳入参考库"))}
            let mut changed = Vec::new();
            for id in &a.ids {
                let (ext, source): (String, Option<String>) = check
                    .query_row([id], |r| Ok((r.get(0)?, r.get(1)?)))
                    .map_err(|_| invalid("素材不可用，请重新查询"))?;
                if remote && !provider.is_some_and(|p|(p.accepts)(&ext, source.as_deref())) {
                    return Err(invalid("仅可移动所属平台的作品"));
                }
                if moving && member.query_row((id, &a.folder), |r| r.get::<_, i64>(0))? == 0 {
                    return Err(invalid("素材已不在来源文件夹，请重新查询"));
                }
                let present = member.query_row((id, &a.target), |r| r.get::<_, i64>(0))? > 0;
                if moving || present == removing {
                    changed.push(id.clone());
                }
            }
            if moving && provider.is_some_and(|p|p.key=="douyin") {
                crate::douyin::validate(lib,&changed,std::slice::from_ref(&a.target),std::slice::from_ref(&a.folder))?;
            }
            let count = changed.len();
            if a.apply && count > 0 {
                cmd = Some(Comando::CarpetasDeElementos {
                    ids: changed,
                    anadir: if removing {
                        vec![]
                    } else {
                        vec![a.target.clone()]
                    },
                    quitar: if moving {
                        vec![a.folder.clone()]
                    } else if removing {
                        vec![a.target.clone()]
                    } else {
                        vec![]
                    },
                });
            }
            json!({"preview":!a.apply,"changes":count,"source":a.folder,"target":a.target,"affects_douyin":remote && provider.is_some_and(|p|p.key=="douyin"),"affects_bilibili":remote && provider.is_some_and(|p|p.key=="bilibili"),"provider":provider.map(|p|p.key)})
        }
        _ => return Err(invalid("未支持的工具")),
    };
    Ok((data, cmd))
}

pub(crate) fn execute(
    lib: &mut Library,
    tool: &str,
    args: &Value,
    id_cmd: u64,
    aviso: &crate::Aviso,
    vista: &std::sync::Arc<std::sync::Mutex<std::sync::Arc<crate::Vista>>>,
) -> Result<()> {
    let (mut data, operation) = plan(lib, tool, args)?;
    if let Some(op) = operation {
        crate::comandos::ejecutar(lib, &op, id_cmd, aviso, vista)?;
        data["committed"] = Value::Bool(true);
    }
    let reply = json!({"tipo":"mcp","cmd":id_cmd,"data":data});
    aviso.manda(&serde_json::to_vec(&reply).unwrap());
    Ok(())
}

#[cfg(test)]
#[path = "tests.rs"]
mod tests;
