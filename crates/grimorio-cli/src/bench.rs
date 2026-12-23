//! Mediciones con presupuesto.
//!
//! Cada objetivo del plan tiene aquí un número que se puede volver a medir. Si
//! algo se sale del presupuesto, el comando termina con error: así una regresión
//! rompe la build en vez de pasar desapercibida.

use grimorio_core::{
    import::{import, ImportOptions},
    query::{Orientation, SortBy},
    Library, Query,
};
use image::{Rgb, RgbImage};
use rayon::prelude::*;
use std::time::Instant;

use crate::fmt;

/// Presupuestos del plan, en milisegundos.
const P95_BUSQUEDA_MS: f64 = 30.0;
const P95_PAGINA_MS: f64 = 16.0;

struct Muestras(Vec<f64>);

impl Muestras {
    fn pct(&mut self, p: f64) -> f64 {
        if self.0.is_empty() {
            return 0.0;
        }
        self.0
            .sort_by(|a, b| a.partial_cmp(b).unwrap_or(std::cmp::Ordering::Equal));
        let i = ((self.0.len() - 1) as f64 * p).round() as usize;
        self.0[i]
    }
}

fn medir(runs: usize, mut f: impl FnMut() -> usize) -> (Muestras, usize) {
    let mut m = Vec::with_capacity(runs);
    let mut ultimo = 0;
    for _ in 0..runs {
        let t = Instant::now();
        ultimo = f();
        m.push(t.elapsed().as_secs_f64() * 1000.0);
    }
    (Muestras(m), ultimo)
}

pub fn queries(lib: &Library, runs: usize) -> Result<(), Box<dyn std::error::Error>> {
    let total = lib.index().count()?;
    println!(
        "{} {} 项素材 · 重复 {runs} 次\n",
        fmt::bold("查询基准测试"),
        total
    );

    let casos: Vec<(&str, Query, f64)> = vec![
        ("首页（200 项）", Query::default(), P95_PAGINA_MS),
        (
            "第 50 页（偏移 1 万项）",
            Query {
                offset: 10_000,
                ..Default::default()
            },
            P95_PAGINA_MS,
        ),
        (
            "文本：纹理",
            Query {
                text: Some("textura".into()),
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "前缀搜索：noct",
            Query {
                text: Some("noct".into()),
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "texto sin acentos: 'tipografia'",
            Query {
                text: Some("tipografia".into()),
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "etiqueta: 'moodboard'",
            Query {
                tags: vec!["moodboard".into()],
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "4+ estrellas y apaisadas",
            Query {
                min_stars: Some(4),
                orientation: Some(Orientation::Landscape),
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "por color #1f6b72",
            Query {
                color: Some([31, 107, 114]),
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "orden por nombre",
            Query {
                sort: SortBy::NameAsc,
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
        (
            "al azar",
            Query {
                sort: SortBy::Random,
                ..Default::default()
            },
            P95_BUSQUEDA_MS,
        ),
    ];

    println!(
        "  {}  {:>8} {:>8} {:>8}  {:>7}",
        fmt::dim(&fmt::ellipsis("查询", 30)),
        fmt::dim("p50"),
        fmt::dim("p95"),
        fmt::dim("最大值"),
        fmt::dim("结果数")
    );

    let mut fallos = Vec::new();
    for (nombre, q, presupuesto) in casos {
        let (mut m, filas) = medir(runs, || {
            lib.index().search(&q).map(|r| r.len()).unwrap_or(0)
        });
        let p50 = m.pct(0.50);
        let p95 = m.pct(0.95);
        let max = m.pct(1.0);
        let ok = p95 <= presupuesto;
        if !ok {
            fallos.push(format!("{nombre}: p95 {p95:.1} ms > {presupuesto:.0} ms"));
        }
        println!(
            "  {}  {:>8} {:>8} {:>8}  {:>7}  {}",
            fmt::ellipsis(nombre, 30),
            format!("{p50:.2}"),
            format!("{p95:.2}"),
            format!("{max:.2}"),
            filas,
            if ok {
                fmt::accent("ok")
            } else {
                fmt::warn("超出")
            }
        );
    }

    println!();
    if fallos.is_empty() {
        println!(
            "{}",
            fmt::accent("全部查询均在性能预算内")
        );
        Ok(())
    } else {
        for f in &fallos {
            println!("  {} {f}", fmt::warn("超出预算："));
        }
        Err(format!("{} 项查询超出性能预算", fallos.len()).into())
    }
}

pub fn import_bench(n: usize, size: u32) -> Result<(), Box<dyn std::error::Error>> {
    let dir = std::env::temp_dir().join(format!("grimorio-bench-{}", std::process::id()));
    let src = dir.join("origen");
    std::fs::create_dir_all(&src)?;
    println!(
        "{} {n} 张 {size}×{} 图片，位置：{}",
        fmt::accent("正在准备："),
        size * 3 / 4,
        src.display()
    );

    let t0 = Instant::now();
    (0..n)
        .into_par_iter()
        .try_for_each(|i| -> std::io::Result<()> {
            let mut im = RgbImage::new(size, size * 3 / 4);
            // Cada imagen tiene que ser distinta de verdad: si se repiten, el
            // deduplicador por contenido hace bien su trabajo y el banco acaba
            // midiendo 256 importaciones en vez de las 1000 que pediste.
            let base = ((i * 37) % 256) as u8;
            let sesgo = (i % 9973) as u32;
            for (x, y, p) in im.enumerate_pixels_mut() {
                *p = Rgb([
                    base.wrapping_add((x / 8) as u8),
                    ((y / 6 + sesgo) % 256) as u8,
                    (((x.wrapping_mul(y).wrapping_add(sesgo.wrapping_mul(7919))) % 251) as u8)
                        .wrapping_add(base),
                ]);
            }
            im.save(src.join(format!("img{i:06}.jpg")))
                .map_err(|e| std::io::Error::other(e.to_string()))
        })?;
    let preparar = t0.elapsed();
    let bytes_origen: u64 = std::fs::read_dir(&src)?
        .filter_map(|e| e.ok())
        .filter_map(|e| e.metadata().ok())
        .map(|m| m.len())
        .sum();
    println!(
        "  {} en {} ({})",
        fmt::dim("已生成"),
        fmt::millis(preparar.as_millis()),
        fmt::bytes(bytes_origen)
    );

    let libdir = dir.join("bench.grimorio");
    let _ = std::fs::remove_dir_all(&libdir);
    let mut lib = Library::open_or_create(&libdir, "bench")?;

    let rep = import(
        &mut lib,
        &[src.clone()],
        &ImportOptions::default(),
        &|_, _| {},
    )?;

    println!("\n{}", fmt::bold("导入测试"));
    println!(
        "  {} {} 项，用时 {} · {}",
        fmt::dim("总量        "),
        rep.imported,
        fmt::millis(rep.elapsed_ms),
        fmt::accent(&format!("{:.1} 张/秒", rep.per_second()))
    );
    println!("  {} {}", fmt::dim("读取数据    "), fmt::bytes(rep.bytes));
    println!(
        "  {} {}",
        fmt::dim("每张耗时    "),
        fmt::millis((rep.elapsed_ms as f64 / rep.imported.max(1) as f64) as u128)
    );
    if rep.duplicates > 0 {
        // Si esto no es cero, el número de arriba no mide lo que crees.
        println!(
            "  {} {}（内容重复，未计入测试）",
            fmt::warn("重复文件    "),
            rep.duplicates
        );
    }
    if !rep.failed.is_empty() {
        println!("  {} {}", fmt::warn("失败        "), rep.failed.len());
    }

    let objetivo = 20.0;
    let ok = rep.per_second() >= objetivo;
    println!(
        "\n  性能预算：> {objetivo:.0} 张/秒 → {}",
        if ok {
            fmt::accent("ok")
        } else {
            fmt::warn("超出")
        }
    );
    println!(
        "{}",
        fmt::dim(&format!("  （测试数据：{}）", dir.display()))
    );
    if ok {
        Ok(())
    } else {
        Err("导入速度低于性能预算".into())
    }
}

pub fn reindex(lib: &mut Library) -> Result<(), Box<dyn std::error::Error>> {
    let antes = lib.index().count()?;
    let t = Instant::now();
    let informe = lib.reindex()?;
    let d = t.elapsed();
    let n = informe.vistos;
    println!(
        "{} {n} 项，用时 {} · {}",
        fmt::bold("索引重建"),
        fmt::millis(d.as_millis()),
        fmt::accent(&format!(
            "{:.0} 项/秒",
            n as f64 / d.as_secs_f64().max(0.0001)
        ))
    );
    if antes != n {
        println!(
            "  {} 索引中有 {antes} 项，磁盘中有 {n} 项",
            fmt::warn("提示：")
        );
    }
    Ok(())
}

/// La puerta de M2: etiquetar diez mil elementos sin congelar la interfaz.
///
/// Aquí no hay interfaz, así que lo que se mide es lo único que puede
/// congelarla: cuánto trabajo hace el hilo del núcleo y —lo importante— cada
/// cuánto suelta un aviso de progreso. Un lote que tarda cuatro segundos pero
/// avisa veinte veces se ve como una barra que avanza; uno que tarda dos y no
/// avisa se ve como un programa colgado.
pub fn lote(lib: &mut Library, n: usize) -> Result<(), Box<dyn std::error::Error>> {
    let hits = lib.index().search(&Query {
        limit: n,
        ..Default::default()
    })?;
    let ids: Vec<String> = hits.iter().map(|h| h.id.clone()).collect();
    if ids.is_empty() {
        return Err("素材库为空".into());
    }
    println!(
        "{} {} 项素材\n",
        fmt::bold("批量编辑基准测试"),
        ids.len()
    );

    let etiqueta = format!("banco-{}", ids.len());
    let huecos = std::sync::Mutex::new(Vec::<f64>::new());
    let ultimo = std::sync::Mutex::new(Instant::now());

    let t = Instant::now();
    let (tocados, _) = lib.editar(
        &ids,
        "添加标签",
        |item| {
            let mut v = item.tags.clone();
            v.push(etiqueta.clone());
            grimorio_core::Parche::etiquetas(v)
        },
        &|_, _| {
            let mut u = ultimo.lock().unwrap();
            huecos
                .lock()
                .unwrap()
                .push(u.elapsed().as_secs_f64() * 1000.0);
            *u = Instant::now();
        },
    )?;
    let ida = t.elapsed().as_secs_f64() * 1000.0;

    let t = Instant::now();
    lib.deshacer(&|_, _| {})?;
    let vuelta = t.elapsed().as_secs_f64() * 1000.0;

    let mut h = Muestras(huecos.into_inner().unwrap());
    let peor = h.pct(1.0);
    let mediana = h.pct(0.5);

    println!(
        "  添加标签          {} · {}",
        fmt::millis(ida as u128),
        fmt::accent(&format!("{:.0} 项/秒", tocados as f64 / (ida / 1000.0)))
    );
    println!("  撤销操作          {}", fmt::millis(vuelta as u128));
    println!("  进度通知次数      {}", h.0.len());
    println!(
        "  通知间隔          中位数 {:.0} ms · 最大 {:.0} ms",
        mediana, peor
    );

    // El presupuesto de verdad: entre dos avisos no puede pasar tanto tiempo
    // como para que la barra parezca parada. Un cuarto de segundo es el umbral
    // conocido a partir del cual una interfaz «se ha quedado colgada».
    const HUECO_MAX_MS: f64 = 250.0;
    println!(
        "  性能预算          通知间隔不超过 {HUECO_MAX_MS:.0} ms → {}",
        if peor <= HUECO_MAX_MS {
            fmt::accent("达标")
        } else {
            fmt::warn("超出")
        }
    );
    if peor > HUECO_MAX_MS {
        return Err(format!("最大通知间隔为 {peor:.0} ms").into());
    }
    Ok(())
}
