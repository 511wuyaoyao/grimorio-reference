//! `grim` — el núcleo de Grimorio entero, sin abrir una ventana.
//!
//! Existe por tres razones: probar el núcleo de verdad, medir rendimiento con
//! números reproducibles, y ser el primer cliente del mismo bus de comandos que
//! usarán la interfaz y los plugins.

mod bench;
mod fmt;
mod nativo;
mod synth;

use clap::{Arg, ArgAction, Command, CommandFactory, FromArgMatches, Parser, Subcommand};
use grimorio_core::{
    filtro,
    import::{import, ImportOptions},
    item::OriginMode,
    medio::Familia,
    sugerencias::Porque,
    query::{Orientation, SortBy},
    Library, Parche, Query,
};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

#[derive(Parser)]
#[command(
    name = "grim",
    version,
    about = "Grimorio — 本地视觉参考素材库",
    long_about = "Grimorio — 本地视觉参考素材库。\n\n素材库是普通文件夹，每项素材都带有 JSON 文件；索引可随时通过 `grim reindex` 重建。"
)]
struct Cli {
    /// 素材库路径。默认使用 $GRIMORIO_LIB，否则使用当前目录。
    #[arg(long, short = 'L', global = true, value_name = "路径")]
    lib: Option<PathBuf>,

    #[command(subcommand)]
    cmd: Cmd,
}

#[derive(Subcommand)]
enum Cmd {
    /// 创建空素材库
    Init {
        #[arg(value_name = "路径")]
        path: PathBuf,
        /// 素材库显示名称，默认使用目录名。
        #[arg(long)]
        name: Option<String>,
    },
    /// 导入文件或文件夹
    Import {
        #[arg(value_name = "路径", required = true)]
        paths: Vec<PathBuf>,
        /// 如何处理原文件
        #[arg(long, default_value = "copy", value_parser = ["copy", "move", "ref"])]
        mode: String,
        /// 为所有导入素材添加标签（可重复指定）
        #[arg(long = "tag", value_name = "标签")]
        tags: Vec<String>,
        /// 不生成 1024 像素预览图
        #[arg(long)]
        no_previews: bool,
        /// 即使素材库中已有相同内容也导入
        #[arg(long)]
        allow_duplicates: bool,
        /// 来源网址（网页或图片地址）；会保存到每项导入素材中，
        /// 并可通过文本搜索
        #[arg(long, value_name = "URL")]
        origen: Option<String>,
    },
    /// 列出最近导入的素材
    Ls {
        #[arg(long, default_value_t = 20)]
        limit: usize,
        #[arg(long, default_value = "recientes")]
        sort: String,
    },
    /// 按文本和条件搜索素材
    Search {
        /// 搜索词（自动支持前缀匹配）
        #[arg(value_name = "搜索词")]
        terms: Vec<String>,
        #[arg(long = "ext", value_name = "EXT")]
        exts: Vec<String>,
        #[arg(long = "tag", value_name = "标签")]
        tags: Vec<String>,
        #[arg(long, value_name = "N")]
        stars: Option<u8>,
        /// apaisada（横向）| vertical（纵向）| cuadrada（正方形）
        #[arg(long)]
        orientation: Option<String>,
        /// 目标颜色，例如 "#1f6b72"
        #[arg(long)]
        color: Option<String>,
        #[arg(long, default_value = "recientes")]
        sort: String,
        #[arg(long, default_value_t = 20)]
        limit: usize,
        /// 输出 JSON，便于脚本处理
        #[arg(long)]
        json: bool,
    },
    /// 显示素材的完整信息
    Show {
        #[arg(value_name = "ID")]
        id: String,
    },
    /// 添加或移除标签
    Tag {
        #[arg(value_name = "ID", required = true)]
        ids: Vec<String>,
        #[arg(long = "add", value_name = "标签")]
        add: Vec<String>,
        #[arg(long = "rm", value_name = "标签")]
        remove: Vec<String>,
    },
    /// 设置星级（0 到 5）
    Star {
        #[arg(value_name = "ID")]
        id: String,
        #[arg(value_name = "0-5")]
        n: u8,
    },
    /// 标记为 18+ 内容（使用 --quitar 取消）
    Adult {
        #[arg(value_name = "ID", required = true)]
        ids: Vec<String>,
        /// 取消标记
        #[arg(long)]
        quitar: bool,
    },
    /// 移至回收站（使用 --sacar 恢复）
    Trash {
        #[arg(value_name = "ID", required = true)]
        ids: Vec<String>,
        /// 从回收站恢复
        #[arg(long)]
        sacar: bool,
        /// 同时移动整个版本组；否则仅移动主版本，
        /// 并由文件最大的版本接替
        #[arg(long)]
        pila: bool,
    },
    /// 连接或断开 Grimorio 浏览器扩展
    Navegador {
        /// instalar（安装）或 desinstalar（卸载）
        #[arg(value_name = "操作", default_value = "instalar")]
        que: String,
    },
    /// 将素材作为 PRINCIPAL 的新版本加入版本组
    Stack {
        #[arg(value_name = "主版本")]
        principal: String,
        #[arg(value_name = "ID", required = true)]
        ids: Vec<String>,
    },
    /// 将素材从版本组中分离（主版本会分离全部版本）
    Unstack {
        #[arg(value_name = "ID", required = true)]
        ids: Vec<String>,
    },
    /// 创建较轻量的新版本并加入版本组，不改动原文件
    Version {
        #[arg(value_name = "ID")]
        id: String,
        /// jpg、png 或 webp
        #[arg(long, default_value = "jpg")]
        formato: String,
        /// 图像质量，1 到 100（仅用于 jpg）
        #[arg(long, default_value_t = 82)]
        calidad: u8,
        /// 最长边像素数；0 表示保持原尺寸
        #[arg(long, default_value_t = 1600)]
        lado: u32,
    },
    /// 永久清空回收站，无法撤销
    Empty {
        /// 不指定时仅显示将删除的素材数量
        #[arg(long)]
        de_verdad: bool,
    },
    /// 使用系统默认程序打开原文件
    Open {
        #[arg(value_name = "ID")]
        id: String,
    },
    /// 查找重复或相似的素材
    Dupes {
        /// 感知哈希允许不同的位数（0 到 3）。
        /// 设为 0 时仅查找字节完全相同的文件。
        #[arg(long, default_value_t = 3)]
        distancia: u32,
        /// 最多显示多少组
        #[arg(long, default_value_t = 20)]
        limit: usize,
    },
    /// 显示详情面板会为这些素材建议的标签及理由。
    /// 此操作只读，可与桌面程序同时运行。
    Sugerir {
        #[arg(required = true)]
        ids: Vec<String>,
    },
    /// 无需打开素材库，分析文件并显示其类型、尺寸、
    /// 三角面数量；可按需生成缩略图。
    Mirar {
        archivo: PathBuf,
        /// 将生成的缩略图保存到此处
        #[arg(long)]
        png: Option<PathBuf>,
    },
    /// 为已导入素材重新生成缩略图，使用当前核心支持的
    /// 音频波形、3D 模型等预览。执行时必须关闭
    /// 桌面程序。
    Miniaturas {
        /// 只处理一种类型：audio、video、modelo、documento 等
        #[arg(long)]
        tipo: Option<String>,
        /// 指定一个或多个素材 ID，只修复这些素材
        #[arg(long = "id")]
        ids: Vec<String>,
    },
    /// 显示素材库统计信息
    Stats,
    /// 从 item.json 和缩略图包重建索引
    Reindex,
    /// 生成用于性能测试的模拟素材库
    Synth {
        #[arg(value_name = "路径")]
        out: PathBuf,
        /// 素材数量
        #[arg(long, default_value_t = 100_000)]
        items: usize,
        /// 使用多少张不同的测试图片
        #[arg(long, default_value_t = 512)]
        unique: usize,
    },
    /// 运行性能基准；指标超出预算时返回失败
    Bench {
        #[command(subcommand)]
        what: BenchCmd,
    },
}

#[derive(Subcommand)]
enum BenchCmd {
    /// 在指定素材库中运行查询
    Query {
        #[arg(long, default_value_t = 200)]
        runs: usize,
    },
    /// 导入实时生成的测试图片
    Import {
        #[arg(long, default_value_t = 1000)]
        n: usize,
        /// 测试图片的边长
        #[arg(long, default_value_t = 3000)]
        size: u32,
    },
    /// 从磁盘重建索引
    Reindex,
    /// 批量编辑性能测试
    Batch {
        /// 为多少项素材添加标签
        #[arg(long, default_value_t = 10_000)]
        n: usize,
    },
}

fn main() -> ExitCode {
    // Lanzado por el navegador para la extensión: ni subórdenes ni colores,
    // solo el protocolo del navegador por la entrada y la salida.
    let args: Vec<String> = std::env::args().collect();
    if nativo::es_del_navegador(&args) {
        return match nativo::correr() {
            Ok(()) => ExitCode::SUCCESS,
            Err(e) => {
                eprintln!("grim（浏览器）：{e}");
                ExitCode::FAILURE
            }
        };
    }
    grimorio_core::idioma::poner_idioma(2);
    let mut args = args;
    if args.get(1).is_some_and(|arg| arg == "help") {
        args.remove(1);
        args.push("--help".into());
    }
    let matches = comando_chino(Cli::command()).get_matches_from(args);
    let cli = Cli::from_arg_matches(&matches).unwrap_or_else(|e| e.exit());
    match run(&cli) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{} {e}", fmt::warn("错误："));
            ExitCode::FAILURE
        }
    }
}

fn comando_chino(comando: Command) -> Command {
    let tiene_version = comando.get_version().is_some();
    let mut comando = comando
        .mut_subcommands(comando_chino)
        .mut_args(|arg| {
            if arg.is_positional() {
                arg.help_heading("参数")
            } else {
                arg.help_heading("选项")
            }
        })
        .subcommand_help_heading("命令")
        .help_template("{before-help}{about-with-newline}用法：{usage}\n\n{all-args}{after-help}")
        .disable_help_flag(true)
        .disable_help_subcommand(true)
        .disable_version_flag(true)
        .arg(
            Arg::new("help")
                .short('h')
                .long("help")
                .action(ArgAction::Help)
                .help("显示帮助")
                .help_heading("选项"),
        );
    if tiene_version {
        comando = comando.arg(
            Arg::new("version")
                .short('V')
                .long("version")
                .action(ArgAction::Version)
                .help("显示版本")
                .help_heading("选项"),
        );
    }
    comando
}
fn run(cli: &Cli) -> Result<(), Box<dyn std::error::Error>> {
    match &cli.cmd {
        Cmd::Init { path, name } => {
            let name = name.clone().unwrap_or_else(|| {
                path.file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("素材库")
                    .to_string()
            });
            std::fs::create_dir_all(path)?;
            let lib = Library::create(path, &name)?;
            println!(
                "{} {}，位置：{}",
                fmt::accent("已创建素材库："),
                fmt::bold(&lib.meta().name),
                path.display()
            );
            println!(
                "{}",
                fmt::dim("导入模式：复制到素材库")
            );
            Ok(())
        }

        Cmd::Import {
            paths,
            mode,
            tags,
            no_previews,
            allow_duplicates,
            origen,
        } => {
            let mut lib = open_lib_escritura(cli)?;
            let opts = ImportOptions {
                mode: OriginMode::parse(mode).unwrap_or(OriginMode::Copy),
                recursive: true,
                skip_duplicates: !allow_duplicates,
                tags: tags.clone(),
                folder: None,
                previews: !no_previews,
                source: origen.clone(),
                contar_papelera: false,
            };
            let report = import(&mut lib, paths, &opts, &|done, total| {
                let mut out = std::io::stdout().lock();
                let _ = write!(out, "\r  {}", fmt::progress_bar(done, total, 28));
                let _ = out.flush();
            })?;
            println!("\r{}", " ".repeat(60));
            println!(
                "{} {} 项 · {} · {} · {:.0}/秒",
                fmt::accent("已导入："),
                fmt::bold(&report.imported.to_string()),
                fmt::bytes(report.bytes),
                fmt::millis(report.elapsed_ms),
                report.per_second()
            );
            if report.duplicates > 0 {
                println!(
                    "{}",
                    fmt::dim(&format!("  已跳过 {} 个重复文件", report.duplicates))
                );
            }
            if report.unsupported > 0 {
                println!(
                    "{}",
                    fmt::dim(&format!(
                        "  不支持的文件格式：{} 项",
                        report.unsupported
                    ))
                );
            }
            for (path, err) in report.failed.iter().take(10) {
                println!("  {} {}: {}", fmt::warn("失败"), path.display(), err);
            }
            if report.failed.len() > 10 {
                println!(
                    "  {}",
                    fmt::dim(&format!("…以及另外 {} 项", report.failed.len() - 10))
                );
            }
            Ok(())
        }

        Cmd::Ls { limit, sort } => {
            let lib = open_lib(cli)?;
            let q = Query {
                sort: SortBy::parse(sort).unwrap_or(SortBy::ImportedDesc),
                limit: *limit,
                ..Default::default()
            };
            let hits = lib.index().search(&q)?;
            print_hits(&hits);
            Ok(())
        }

        Cmd::Search {
            terms,
            exts,
            tags,
            stars,
            orientation,
            color,
            sort,
            limit,
            json,
        } => {
            let lib = open_lib(cli)?;
            let base = Query {
                exts: exts.clone(),
                tags: tags.clone(),
                min_stars: *stars,
                orientation: orientation.as_deref().and_then(Orientation::parse),
                color: color.as_deref().and_then(parse_hex_color),
                sort: SortBy::parse(sort).unwrap_or(SortBy::ImportedDesc),
                limit: *limit,
                ..Default::default()
            };
            // Lo escrito pasa por el mismo analizador que la caja de búsqueda de
            // la ventana. Antes se metía tal cual en `text`, así que `tipo:video`
            // aquí buscaba la cadena «tipo:video» y en la ventana filtraba: dos
            // verdades sobre lo que entiende el mismo buscador.
            let (q, quejas) = filtro::parsear(&terms.join(" "), base);
            for aviso in &quejas {
                eprintln!("{} {aviso}", fmt::dim("提示："));
            }
            let started = std::time::Instant::now();
            let hits = lib.index().search(&q)?;
            let took = started.elapsed();
            if *json {
                println!("{}", serde_json::to_string_pretty(&hits)?);
            } else {
                print_hits(&hits);
                println!(
                    "{}",
                    fmt::dim(&format!(
                        "  {} 项结果 · {:.1} ms",
                        hits.len(),
                        took.as_secs_f64() * 1000.0
                    ))
                );
            }
            Ok(())
        }

        Cmd::Show { id } => {
            let lib = open_lib(cli)?;
            let item = lib.load_item(&resolver_id(&lib, id)?)?;
            let w = 14;
            let row = |k: &str, v: String| println!("  {} {v}", fmt::dim(&fmt::ellipsis(k, w)));
            println!("{}", fmt::bold(&item.name));
            row(
                "id",
                format!("{}   {}", corto(&item.id), fmt::dim(&item.id)),
            );
            row("格式", item.ext.to_uppercase());
            row("尺寸", format!("{} × {}", item.width, item.height));
            row("文件大小", fmt::bytes(item.size));
            row("星级", fmt::stars(item.stars));
            row(
                "标签",
                if item.tags.is_empty() {
                    fmt::dim("（无）").to_string()
                } else {
                    item.tags.join(", ")
                },
            );
            row("导入时间", item.imported_at.clone());
            row("导入方式", match item.origin.mode {
                OriginMode::Copy => "复制",
                OriginMode::Move => "移动",
                OriginMode::Ref => "引用",
            }.to_string());
            if let Some(p) = &item.origin.path {
                row("路径", p.clone());
            }
            if let Some(n) = &item.note {
                row("备注", n.clone());
            }
            if !item.palette.is_empty() {
                // Pegados forman una barra de color; en texto plano necesitan
                // aire o se leen como un churro de hexadecimales.
                let sep = if fmt::color_on() { "" } else { " " };
                let sw: String = item
                    .palette
                    .iter()
                    .map(|p| fmt::swatch(p.rgb))
                    .collect::<Vec<_>>()
                    .join(sep);
                row("色板", sw);
            }
            row("文件", lib.original_path(&item).display().to_string());
            Ok(())
        }

        Cmd::Tag { ids, add, remove } => {
            let mut lib = open_lib_escritura(cli)?;
            let resueltos: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            let (tocados, _) = lib.editar(
                &resueltos,
                "添加标签",
                |item| {
                    let mut v = item.tags.clone();
                    for t in add {
                        if !v.iter().any(|x| x == t) {
                            v.push(t.clone());
                        }
                    }
                    v.retain(|t| !remove.contains(t));
                    Parche::etiquetas(v)
                },
                &|_, _| {},
            )?;
            println!(
                "{} {} 项",
                fmt::accent("已更新标签："),
                tocados
            );
            Ok(())
        }

        Cmd::Star { id, n } => {
            let mut lib = open_lib_escritura(cli)?;
            let id = resolver_id(&lib, id)?;
            lib.editar(
                std::slice::from_ref(&id),
                "星级",
                |_| Parche::estrellas(*n),
                &|_, _| {},
            )?;
            let item = lib.load_item(&id)?;
            println!("{} {}", fmt::stars(item.stars), item.name);
            Ok(())
        }

        Cmd::Adult { ids, quitar } => {
            let mut lib = open_lib_escritura(cli)?;
            let resueltos: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            let si = !*quitar;
            let (tocados, _) = lib.editar(
                &resueltos,
                if si {
                    "标记为 18+"
                } else {
                    "取消 18+ 标记"
                },
                |_| Parche::adulto(si),
                &|_, _| {},
            )?;
            println!(
                "{} {} 项",
                fmt::accent(if si { "已标记" } else { "已取消标记" }),
                tocados
            );
            Ok(())
        }

        Cmd::Trash { ids, sacar, pila } => {
            let mut lib = open_lib_escritura(cli)?;
            let resueltos: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            let (tocados, _) = lib.tirar_pilas(&resueltos, !sacar, *pila, &|_, _| {})?;
            println!(
                "{} {} 项",
                fmt::accent(if *sacar {
                    "已恢复"
                } else {
                    "已移至回收站"
                }),
                tocados
            );
            Ok(())
        }

        Cmd::Navegador { que } => {
            let hechos = match que.as_str() {
                "instalar" => nativo::instalar()?,
                "desinstalar" => nativo::desinstalar()?,
                otro => return Err(format!("未知操作“{otro}”；请使用 instalar 或 desinstalar").into()),
            };
            if hechos.is_empty() {
                println!("未找到支持的浏览器（Brave、Chrome、Chromium、Edge、Vivaldi、Firefox）");
            } else {
                println!(
                    "{} {}",
                    fmt::accent(if que == "instalar" { "已连接" } else { "已断开" }),
                    hechos.join(", ")
                );
            }
            Ok(())
        }

        Cmd::Stack { principal, ids } => {
            let mut lib = open_lib_escritura(cli)?;
            let principal = resolver_id(&lib, principal)?;
            let resueltos: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            let n = lib.apilar(&principal, &resueltos)?;
            println!("{} {n} 项，主版本：{}", fmt::accent("已加入版本组："), lib.load_item(&principal)?.name);
            Ok(())
        }

        Cmd::Unstack { ids } => {
            let mut lib = open_lib_escritura(cli)?;
            let resueltos: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            let n = lib.desapilar(&resueltos)?;
            println!("{} {n} 项", fmt::accent("已从版本组分离："));
            Ok(())
        }

        Cmd::Version {
            id,
            formato,
            calidad,
            lado,
        } => {
            let mut lib = open_lib_escritura(cli)?;
            let id = resolver_id(&lib, id)?;
            let receta = grimorio_core::Receta {
                formato: formato.clone(),
                calidad: *calidad,
                lado: *lado,
                recorte: None,
                tramo: None,
                fotograma: None,
            };
            let nuevo = lib.crear_version(&id, &receta)?;
            let original = lib.load_item(&id)?;
            let v = lib.load_item(&nuevo)?;
            println!(
                "{} {}  {} → {}",
                fmt::accent("新版本"),
                &nuevo[nuevo.len().saturating_sub(8)..],
                fmt::bytes(original.size),
                fmt::bytes(v.size)
            );
            Ok(())
        }

        Cmd::Empty { de_verdad } => {
            let mut lib = if *de_verdad {
                open_lib_escritura(cli)?
            } else {
                open_lib(cli)?
            };
            let cuantos = lib.index().ids_en_papelera()?.len();
            if !de_verdad {
                println!(
                    "回收站中有 {} 项素材。使用 --de-verdad 确认永久删除。",
                    cuantos,
                );
                return Ok(());
            }
            let n = lib.vaciar_papelera(&|_, _| {})?;
            println!("{} {} 项", fmt::accent("已永久删除："), n);
            Ok(())
        }

        Cmd::Open { id } => {
            let lib = open_lib(cli)?;
            let item = lib.load_item(&resolver_id(&lib, id)?)?;
            let ruta = lib.original_path(&item);
            if !ruta.exists() {
                return Err(format!(
                    "原文件不在 {}\n  （引用模式下，文件可能已被移动或删除）",
                    ruta.display()
                )
                .into());
            }
            grimorio_core::externo::abrir_fuera(&ruta)
                .map_err(|e| format!("无法使用系统默认程序打开：{e}"))?;
            println!("{} {}", fmt::accent("正在打开："), ruta.display());
            Ok(())
        }

        Cmd::Dupes { distancia, limit } => {
            let lib = open_lib(cli)?;
            let t = std::time::Instant::now();
            let encontrado = lib.index().duplicados(*distancia)?;
            let mut grupos = encontrado.grupos;
            let d = t.elapsed();
            // Los exactos primero y los grupos grandes antes: es el orden en
            // que uno quiere revisarlos.
            grupos.sort_by(|a, b| b.exacto.cmp(&a.exacto).then(b.ids.len().cmp(&a.ids.len())));
            let sobran: usize = grupos.iter().map(|g| g.ids.len() - 1).sum();
            println!(
                "{} {} 组 · 多余素材 {} 项 · {}",
                fmt::bold("重复或相似素材："),
                grupos.len(),
                sobran,
                fmt::millis(d.as_millis())
            );
            if encontrado.saltados > 0 {
                println!(
                    "  {} 有 {} 组素材数量过多，未能完整比较；结果可能不全",
                    fmt::warn("提示："),
                    encontrado.saltados
                );
            }
            for g in grupos.iter().take(*limit) {
                println!(
                    "\n  {}（{} 项）",
                    if g.exacto {
                        fmt::accent("完全相同")
                    } else {
                        fmt::warn("相似")
                    },
                    g.ids.len()
                );
                for id in &g.ids {
                    let nombre = lib
                        .index()
                        .get(id)?
                        .map(|h| h.name)
                        .unwrap_or_else(|| String::from("?"));
                    println!("    {}  {}", &id[..8.min(id.len())], nombre);
                }
            }
            if grupos.len() > *limit {
                println!("\n  …另外还有 {} 组", grupos.len() - *limit);
            }
            Ok(())
        }

        Cmd::Stats => {
            let lib = open_lib(cli)?;
            let idx = lib.index();
            let count = idx.count()?;
            println!("{}", fmt::bold(&lib.meta().name));
            println!("  {} {}", fmt::dim("路径          "), lib.root().display());
            println!("  {} {count}", fmt::dim("素材数量      "));
            println!(
                "  {} {}",
                fmt::dim("原文件大小    "),
                fmt::bytes(idx.total_size()?)
            );
            if let Ok(pack) = lib.pack_reader() {
                println!(
                    "  {} {}",
                    fmt::dim("缩略图大小    "),
                    fmt::bytes(pack.size() as u64)
                );
            }
            let exts = idx.ext_histogram()?;
            if !exts.is_empty() {
                let linea: Vec<String> = exts
                    .iter()
                    .take(8)
                    .map(|(e, n)| format!("{e} {}", fmt::dim(&n.to_string())))
                    .collect();
                println!("  {} {}", fmt::dim("文件格式      "), linea.join("  "));
            }
            let tags = idx.tag_cloud(10)?;
            if !tags.is_empty() {
                let linea: Vec<String> = tags
                    .iter()
                    .map(|(t, n)| format!("{t} {}", fmt::dim(&n.to_string())))
                    .collect();
                println!("  {} {}", fmt::dim("标签          "), linea.join("  "));
            }
            Ok(())
        }

        Cmd::Sugerir { ids } => {
            let lib = open_lib(cli)?;
            let ids: Vec<String> = ids
                .iter()
                .map(|i| resolver_id(&lib, i))
                .collect::<Result<_, _>>()?;
            for s in grimorio_core::sugerencias::sugerir(&lib, &ids, 10)? {
                println!(
                    "  {} {:>4.2}  {}{}",
                    fmt::ellipsis(&format!("#{}", s.etiqueta), 24),
                    s.puntos,
                    match s.porque {
                        Porque::Nombre => "文件名",
                        Porque::Parecidas => "相似素材",
                        Porque::Juntas => "常用组合",
                        Porque::Carpeta => "文件夹",
                        Porque::Origen => "来源",
                    },
                    if s.nueva { "  （新标签）" } else { "" }
                );
            }
            Ok(())
        }

        Cmd::Mirar { archivo, png } => {
            let ext = archivo
                .extension()
                .map(|e| e.to_string_lossy().to_ascii_lowercase())
                .unwrap_or_default();
            let bytes = std::fs::read(archivo)?;
            let t = std::time::Instant::now();
            let l = grimorio_core::medio::abrir(archivo, &ext, &bytes)?;
            let ms = t.elapsed().as_millis();
            let familia = match grimorio_core::medio::familia_de(&ext) {
                Some(Familia::Imagen) => "图片",
                Some(Familia::Raw) => "RAW",
                Some(Familia::Video) => "视频",
                Some(Familia::Audio) => "音频",
                Some(Familia::Documento) => "文档",
                Some(Familia::Tipografia) => "字体",
                Some(Familia::Modelo) => "3D 模型",
                Some(Familia::Web) => "网页",
                None => "未知",
            };
            println!(
                "{} {familia}（.{ext}），用时 {}",
                fmt::accent("类型："),
                fmt::millis(ms)
            );
            println!("  {} {}x{}", fmt::dim("尺寸          "), l.ancho, l.alto);
            if let Some(d) = l.duracion_ms {
                println!("  {} {:.1} s", fmt::dim("时长          "), d as f64 / 1000.0);
            }
            if let Some(p) = l.paginas {
                println!("  {} {p}", fmt::dim("页数          "));
            }
            if let Some(t) = l.triangulos {
                println!("  {} {t}", fmt::dim("三角面数      "));
            }
            if let Some([a, f, h]) = l.medidas_mm {
                println!(
                    "  {} {a:.1} × {f:.1} × {h:.1} mm",
                    fmt::dim("物理尺寸      ")
                );
            }
            if let Some(m) = &l.sin_imagen {
                println!("  {} {m}", fmt::dim("无法生成预览  "));
            }
            if let (Some(img), Some(destino)) = (&l.imagen, png) {
                img.save(destino)?;
                println!("  {} {}", fmt::dim("缩略图        "), destino.display());
            }
            Ok(())
        }

        Cmd::Miniaturas { tipo, ids } => {
            let familia = match tipo {
                Some(t) => Some(
                    grimorio_core::medio::Familia::parse(t)
                        .ok_or_else(|| format!("未知类型“{t}”"))?,
                ),
                None => None,
            };
            let mut lib = open_lib_escritura(cli)?;
            let started = std::time::Instant::now();
            if !ids.is_empty() && familia.is_some() {
                return Err("--id 与 --tipo 不能同时使用".into());
            }
            let progreso = |k, n| {
                if n > 0 {
                    eprint!("\r  {k}/{n}   ");
                }
            };
            let (hechos, fallos) = if ids.is_empty() {
                grimorio_core::import::rehacer_miniaturas(&mut lib, familia, &progreso)?
            } else {
                grimorio_core::import::rehacer_miniaturas_ids(&mut lib, &ids, &progreso)?
            };
            eprintln!();
            println!(
                "{} {hechos} 项，用时 {}",
                fmt::accent("已重建缩略图："),
                fmt::millis(started.elapsed().as_millis())
            );
            for (nombre, motivo) in &fallos {
                println!("  {} {nombre}: {motivo}", fmt::dim("未更改"));
            }
            Ok(())
        }

        Cmd::Reindex => {
            let mut lib = open_lib_escritura(cli)?;
            let started = std::time::Instant::now();
            let informe = lib.reindex()?;
            println!(
                "{} {} 项，用时 {}",
                fmt::accent("已重建索引："),
                informe.vistos,
                fmt::millis(started.elapsed().as_millis())
            );
            // Lo roto se dice, no se calla: el índice ya no los enseña y quien
            // los busque tiene que saber dónde mirar.
            for (ruta, motivo) in informe.rotos.iter().take(10) {
                println!("  {} {}: {motivo}", fmt::warn("已跳过"), ruta.display());
            }
            if informe.rotos.len() > 10 {
                println!(
                    "  {}",
                    fmt::dim(&format!("…以及另外 {} 项", informe.rotos.len() - 10))
                );
            }
            Ok(())
        }

        Cmd::Synth { out, items, unique } => synth::run(out, *items, *unique),

        Cmd::Bench { what } => match what {
            BenchCmd::Query { runs } => bench::queries(&open_lib(cli)?, *runs),
            BenchCmd::Import { n, size } => bench::import_bench(*n, *size),
            BenchCmd::Reindex => bench::reindex(&mut open_lib_escritura(cli)?),
            BenchCmd::Batch { n } => bench::lote(&mut open_lib_escritura(cli)?, *n),
        },
    }
}

fn open_lib(cli: &Cli) -> Result<Library, Box<dyn std::error::Error>> {
    let path = resolve_lib(cli.lib.clone())?;
    Ok(Library::open(&path)?)
}

/// Abre la biblioteca para cambiarla, negándose si la aplicación la tiene
/// abierta.
///
/// La aplicación guarda los JSON de la biblioteca —el árbol de carpetas, las
/// búsquedas— enteros y sin preguntar, y con los dos escribiendo a la vez el
/// último pisaría al otro sin aviso. Leer sí se puede con la ventana abierta:
/// el índice va en WAL y está hecho para eso.
fn open_lib_escritura(cli: &Cli) -> Result<Library, Box<dyn std::error::Error>> {
    let path = resolve_lib(cli.lib.clone())?;
    if let Some(pid) = grimorio_core::library::abierta_por_la_app(&path) {
        return Err(format!(
            "桌面程序正在使用此素材库（进程 {pid}）。\n  \
             请先关闭桌面程序；如果程序已关闭，请删除锁文件 {}",
            path.join(grimorio_core::library::CERROJO_APP).display()
        )
        .into());
    }
    Ok(Library::open(&path)?)
}

fn resolve_lib(explicit: Option<PathBuf>) -> Result<PathBuf, Box<dyn std::error::Error>> {
    if let Some(p) = explicit {
        return Ok(p);
    }
    // Una variable definida pero vacía es lo mismo que no tenerla: si no,
    // el error acaba siendo "«» no es una biblioteca", que no ayuda a nadie.
    if let Some(p) = std::env::var_os("GRIMORIO_LIB").filter(|p| !p.is_empty()) {
        return Ok(PathBuf::from(p));
    }
    let cwd = std::env::current_dir()?;
    if cwd.join("library.json").exists() {
        return Ok(cwd);
    }
    Err(format!(
        "未指定素材库。\n  请使用 {}、设置环境变量 {}，或在素材库目录中运行",
        fmt::bold("--lib <路径>"),
        fmt::bold("GRIMORIO_LIB")
    )
    .into())
}

/// Acepta el id completo, el identificador corto de los listados (los ocho
/// últimos caracteres) o un prefijo.
///
/// Los listados enseñan el final del id a propósito: el principio de un ULID es
/// el reloj, y todo lo importado en el mismo cuarto de segundo lo comparte.
fn resolver_id(lib: &Library, entrada: &str) -> Result<String, Box<dyn std::error::Error>> {
    let entrada = entrada.trim();
    if entrada.len() == 26 && lib.index().get(&entrada.to_ascii_uppercase())?.is_some() {
        return Ok(entrada.to_ascii_uppercase());
    }
    let mut candidatos = lib.index().ids_con_sufijo(entrada, 6)?;
    if candidatos.is_empty() {
        candidatos = lib.index().ids_con_prefijo(entrada, 6)?;
    }
    match candidatos.len() {
        0 => Err(format!("找不到 ID 以“{entrada}”开头的素材").into()),
        1 => Ok(candidatos.into_iter().next().unwrap()),
        _ => {
            let mut msg = format!("“{entrada}”匹配 {} 项素材：\n", candidatos.len());
            for id in candidatos.iter().take(5) {
                let nombre = lib.index().get(id)?.map(|h| h.name).unwrap_or_default();
                msg.push_str(&format!("  {}  {nombre}\n", corto(id)));
            }
            msg.push_str("  请多输入几个字符");
            Err(msg.into())
        }
    }
}

/// Identificador corto para enseñar en listados: el final del ULID.
fn corto(id: &str) -> &str {
    if id.len() >= 26 {
        &id[18..]
    } else {
        id
    }
}

fn print_hits(hits: &[grimorio_core::QueryHit]) {
    if hits.is_empty() {
        println!("{}", fmt::dim("  （没有找到素材）"));
        return;
    }
    for h in hits {
        let dim_str = format!("{}×{}", h.width, h.height);
        println!(
            "  {} {} {}  {}  {}  {}",
            h.dominant.map(fmt::swatch).unwrap_or_else(|| "  ".into()),
            fmt::dim(corto(&h.id)),
            fmt::ellipsis(&h.name, 34),
            fmt::ellipsis(&dim_str, 11),
            fmt::ellipsis(&fmt::bytes(h.size), 8),
            fmt::stars(h.stars),
        );
    }
}

fn parse_hex_color(s: &str) -> Option<[u8; 3]> {
    let s = s.trim_start_matches('#');
    if s.len() != 6 {
        return None;
    }
    Some([
        u8::from_str_radix(&s[0..2], 16).ok()?,
        u8::from_str_radix(&s[2..4], 16).ok()?,
        u8::from_str_radix(&s[4..6], 16).ok()?,
    ])
}

#[allow(dead_code)]
fn ensure_dir(p: &Path) -> std::io::Result<()> {
    std::fs::create_dir_all(p)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn colores_hex() {
        assert_eq!(parse_hex_color("#1f6b72"), Some([31, 107, 114]));
        assert_eq!(parse_hex_color("1f6b72"), Some([31, 107, 114]));
        assert_eq!(parse_hex_color("nope"), None);
    }
}
