//! En qué idioma habla lo que el núcleo le dice a una persona: los avisos de
//! «hecho», lo que se deshace con Ctrl+Z, los errores que llegan a la pantalla.
//!
//! Un interruptor global y no un parámetro en cada llamada: el idioma lo elige
//! quien está delante al abrir el programa y no cambia mientras corre. El
//! español es el de siempre; inglés y chino se eligen desde la interfaz
//! (`grim_idioma` en el puente).

use std::sync::atomic::{AtomicU8, Ordering};

// 0: español; 1: inglés; 2: chino simplificado.
static IDIOMA: AtomicU8 = AtomicU8::new(0);

pub fn poner_idioma(idioma: u8) {
    IDIOMA.store(idioma.min(2), Ordering::Relaxed);
}

pub fn ingles() -> bool {
    IDIOMA.load(Ordering::Relaxed) != 0
}

pub fn chino() -> bool {
    IDIOMA.load(Ordering::Relaxed) == 2
}

/// Mensajes sin parámetros que ya tienen una traducción china revisada.
fn en_chino(en: &str) -> Option<&'static str> {
    Some(match en {
        "a smart folder needs a name" => "智能文件夹需要名称",
        "the library name can't be empty" => "素材库名称不能为空",
        "couldn't create a temporary file" => "无法创建临时文件",
        "it's a Blender video editing project, with nothing 3D to show here" => "这是 Blender 视频剪辑工程，没有可预览的 3D 内容",
        "not a Grimorio id; nothing is deleted" => "不是有效的 Grimorio 素材 ID；没有删除任何内容",
        "the page has no screenshot inside" => "网页文件中没有截图",
        "the name can't be empty" => "名称不能为空",
        "the tool ended without writing anything" => "工具未生成任何输出",
        "the video doesn't say how long it is" => "视频文件未提供时长信息",
        "the clip ends before it starts" => "结束点不能早于起始点",
        "ffmpeg got nothing out of that clip" => "ffmpeg 未输出剪辑内容",
        "ffmpeg got no frame out of there" => "ffmpeg 未提取到画面",
        "ffprobe found no image in that file" => "ffprobe 未在文件中找到画面",
        "the file has no sound" => "文件没有音轨",
        "pdfinfo gave no page size" => "pdfinfo 未返回任何页面尺寸",
        "Blender is needed to open this file, and it's not installed" => "打开此文件需要安装 Blender",
        "Blender ended without exporting anything" => "Blender 未导出任何内容",
        "no image came out" => "未生成图片",
        "the file has no preview inside" => "文件中没有内嵌预览图",
        "the file is not a zip" => "此文件不是 ZIP 压缩包",
        "the zip index is broken" => "ZIP 索引已损坏",
        "the zip is truncated" => "ZIP 文件不完整",
        "path is not UTF-8" => "路径不是 UTF-8 编码",
        "temporary path is not UTF-8" => "临时路径不是 UTF-8 编码",
        "not a readable font" => "无法读取此字体文件",
        "could not read or write" => "无法读取或写入",
        "input/output error" => "输入/输出错误",
        "the index returned an error" => "索引返回错误",
        "invalid JSON in" => "JSON 格式错误，位置：",
        "could not decode the image" => "无法解码图片",
        "is not a Grimorio library" => "不是 Grimorio 素材库",
        "already exists" => "已存在",
        "is not installed" => "未安装",
        "took too long and was stopped" => "运行超时，已停止",
        "ended with an error" => "运行出错",
        "wrote nothing" => "未生成内容",
        "a folder needs a name" => "文件夹需要名称",
        "a folder can't go inside itself" => "文件夹不能放进自身",
        "a group needs a name" => "标签组需要名称",
        "done" => "完成",
        "untitled" => "未命名",
        "no image" => "没有图片",
        "repeated id" => "素材 ID 重复",
        "change a folder's color" => "更改文件夹颜色",
        "remove a folder's color" => "移除文件夹颜色",
        "move a folder" => "移动文件夹",
        "change folder" => "更换文件夹",
        "remove from the folder" => "从文件夹中移除",
        "add to the folder" => "添加到文件夹",
        "the raw file has no preview inside" => "RAW 文件中没有内嵌预览图",
        "ffmpeg is needed to see videos" => "查看视频需要 ffmpeg",
        "couldn't get a frame" => "无法提取画面",
        "the file has no cover art inside and its sound couldn't be read" => "文件中没有封面图，也无法读取音频",
        "poppler-utils is needed to see PDFs" => "查看 PDF 需要 poppler-utils",
        "couldn't draw the first page" => "无法渲染第一页",
        "the model has no triangles" => "模型中没有三角面",
        "Blender returned a truncated mesh" => "Blender 返回的网格数据不完整",
        "Blender returned no mesh" => "Blender 未返回网格",
        "the scene has nothing visible with a surface" => "场景中没有可见的实体表面",
        "text STL with a broken vertex" => "文本 STL 中的顶点数据已损坏",
        "text PLY with a broken number" => "文本 PLY 中的数值已损坏",
        "PLY cut off early" => "PLY 文件提前结束",
        "PLY without a header" => "PLY 文件缺少文件头",
        "PLY with a broken count" => "PLY 文件中的数量信息已损坏",
        "PLY with an unknown type" => "PLY 文件包含未知类型",
        "PLY without a format" => "PLY 文件缺少格式信息",
        "PLY with a face pointing out of range" => "PLY 面片引用了范围外的顶点",
        "broken base64 inside the glTF" => "glTF 中的 Base64 数据已损坏",
        "truncated GLB" => "GLB 文件不完整",
        "data: URI with no data" => "data: URI 中没有数据",
        "glTF with a buffer that doesn't exist" => "glTF 引用了不存在的缓冲区",
        "glTF with an accessor outside its buffer" => "glTF 访问器超出了缓冲区范围",
        "glTF with indices outside the buffer" => "glTF 索引超出了缓冲区范围",
        "no material" => "没有材质",
        "glTF with an index pointing out of range" => "glTF 索引超出范围",
        "the 3MF is not a zip" => "此 3MF 文件不是 ZIP 压缩包",
        "the 3MF has no model inside" => "3MF 文件中没有模型",
        "the main one is in the trash" => "主版本在回收站中",
        "stack as a version" => "合并为版本组",
        "take out of the stack" => "从版本组中分离",
        "change the main one of the stack" => "更改版本组的主版本",
        "restore from the trash" => "从回收站恢复",
        "move to the trash" => "移至回收站",
        "only videos and sounds can be trimmed" => "只有视频和音频可以剪辑",
        "the import rejected it" => "导入操作拒绝了此文件",
        "remove the background" => "移除背景",
        "save a frame" => "保存画面",
        "trim" => "剪辑",
        "create a version" => "创建版本",
        "no background" => "无背景",
        "frame" => "画面",
        "not an .onda file" => "不是 .onda 文件",
        "id too long" => "ID 过长",
        "can't watch the library or a folder that contains it" => "不能监视素材库本身或包含素材库的文件夹",
        "that folder is not linked" => "该文件夹未关联",
        _ => return None,
    })
}

/// Texto en el idioma elegido. Los mensajes aún no traducidos usan el inglés.
pub fn t<'a>(es: &'a str, en: &'a str) -> &'a str {
    if chino() {
        en_chino(en).unwrap_or(en)
    } else if ingles() {
        en
    } else {
        es
    }
}
