// Leer y escribir la línea del buscador.
//
// Los botones de filtro no llevan un estado paralelo: escriben en la misma
// línea de texto que se puede teclear a mano, y la leen de ahí. Así no hay dos
// verdades que puedan discrepar, y lo que se elige con el ratón se puede
// copiar, pegar y —el día que existan las carpetas inteligentes— guardar.
//
// El lenguaje de verdad vive en Rust, con sus pruebas. Aquí solo hace falta
// saber trocear y sustituir un campo.
.pragma library

/// Trocea respetando las comillas, igual que el lado de Rust.
function trozos(texto) {
    var out = []
    var actual = ""
    var comillas = false
    for (var i = 0; i < texto.length; ++i) {
        var c = texto.charAt(i)
        if (c === '"') {
            comillas = !comillas
        } else if (c === " " && !comillas) {
            if (actual.length > 0) { out.push(actual); actual = "" }
        } else {
            actual += c
        }
    }
    if (actual.length > 0) out.push(actual)
    return out
}

/// Los campos que escriben los botones, con todos los nombres con que el
/// núcleo los entiende (`filtro.rs`). El primero es el de dentro, con el que
/// los piden los botones; el segundo, el que se escribe con la interfaz en
/// inglés. Así quien la tiene en inglés ve `type:image` en el buscador, y una
/// carpeta dinámica guardada en un idioma se sigue leyendo en el otro.
var CAMPOS = {
    tipo: ["tipo", "type", "kind", "familia"],
    orden: ["orden", "sort"],
    fecha: ["fecha", "date", "importado", "cuando"],
    estrellas: ["estrellas", "stars"],
    orientacion: ["orientacion", "orientation", "orientación", "shape", "orient"],
    repetidos: ["repetidos", "duplicates", "repetido", "duplicados", "dupes"],
    papelera: ["papelera", "trash"],
    etiquetado: ["etiquetado", "tagged", "etiquetada"],
    etiqueta: ["etiqueta", "tag", "etiquetas", "tags"],
    adulto: ["adulto", "adult", "+18"]
}

/// Los valores que cambian de un idioma a otro, de dentro → en inglés. Los que
/// no están aquí (números, colores, `7d`) se escriben igual en los dos.
var VALORES = {
    tipo: { imagen: "image", video: "video", audio: "audio", modelo: "model",
            documento: "document", tipografia: "font", raw: "raw", web: "web" },
    orden: { recientes: "newest", antiguos: "oldest", nombre: "name", peso: "size",
             estrellas: "stars", azar: "random", manual: "manual",
             "nombre-desc": "name-desc", "peso-asc": "size-asc", "estrellas-asc": "stars-asc",
             tipo: "type", "tipo-desc": "type-desc", medidas: "dimensions", "medidas-asc": "dimensions-asc" },
    fecha: { hoy: "today", ayer: "yesterday", "año": "year" },
    orientacion: { apaisada: "landscape", vertical: "portrait", cuadrada: "square" },
    repetidos: { si: "yes", no: "no" },
    papelera: { si: "yes", no: "no" },
    etiquetado: { si: "yes", no: "no" },
    adulto: { si: "yes", no: "no" }
}

function enIngles() {
    return Qt.uiLanguage !== "es"
}

/// Cómo se escribe un campo en el buscador, en el idioma de la interfaz.
function nombreCampo(campo) {
    var c = CAMPOS[campo]
    return c && enIngles() ? c[1] : campo
}

/// Un valor de dentro, como se escribe en el buscador.
function valorEscrito(campo, valor) {
    var v = VALORES[campo]
    return v && enIngles() && v[valor] !== undefined ? v[valor] : valor
}

/// Un valor escrito en cualquiera de los dos idiomas, como se piensa dentro.
function valorDeDentro(campo, valor) {
    var v = VALORES[campo]
    if (!v) return valor
    var l = valor.toLowerCase()
    if (l === "sí") return "si"
    for (var k in v)
        if (v[k] === l || k === l) return k
    return valor
}

/// Si el trozo es ese campo, con cualquiera de sus nombres.
function esCampo(trozo, campo) {
    var l = trozo.toLowerCase()
    var nombres = CAMPOS[campo] || [campo]
    for (var i = 0; i < nombres.length; ++i)
        if (l.indexOf(nombres[i] + ":") === 0) return true
    return false
}

/// Lo que va detrás de los dos puntos.
function valorDe(trozo) {
    return trozo.substring(trozo.indexOf(":") + 1)
}

/// El valor de un campo, o "" si no está. Como se piensa dentro: `si`, y no
/// `yes`, aunque esté escrito en inglés.
function leer(texto, campo) {
    var t = trozos(texto)
    for (var i = 0; i < t.length; ++i) {
        if (esCampo(t[i], campo)) return valorDeDentro(campo, valorDe(t[i]))
    }
    return ""
}

/// Un filtro entero como se escribe en el buscador: `tipo:video`, o
/// `type:video` con la interfaz en inglés.
function filtro(campo, valor) {
    return nombreCampo(campo) + ":" + valorEscrito(campo, valor)
}

/// Pone un campo, lo cambia o lo quita si el valor va vacío.
///
/// El campo se escribe al final y en el sitio donde estaba si ya existía: que
/// pulsar un botón no le reordene a nadie lo que estaba escribiendo.
function poner(texto, campo, valor) {
    var t = trozos(texto)
    var salida = []
    var puesto = false
    var escrito = valorEscrito(campo, valor)
    var nuevo = valor.length === 0 ? "" : nombreCampo(campo) + ":"
                + (escrito.indexOf(" ") >= 0 ? '"' + escrito + '"' : escrito)
    for (var i = 0; i < t.length; ++i) {
        if (esCampo(t[i], campo)) {
            if (nuevo.length > 0 && !puesto) { salida.push(nuevo); puesto = true }
        } else {
            salida.push(t[i].indexOf(" ") >= 0 ? '"' + t[i] + '"' : t[i])
        }
    }
    if (nuevo.length > 0 && !puesto) salida.push(nuevo)
    return salida.join(" ")
}

/// Añade o quita un valor de un campo que admite varios, como `etiqueta:`.
function alternar(texto, campo, valor) {
    var t = trozos(texto)
    var salida = []
    var estaba = false
    for (var i = 0; i < t.length; ++i) {
        var esta = esCampo(t[i], campo) && valorDe(t[i]) === valor
        if (esta) { estaba = true; continue }
        salida.push(t[i].indexOf(" ") >= 0 ? '"' + t[i] + '"' : t[i])
    }
    if (!estaba) {
        salida.push(nombreCampo(campo) + ":" + (valor.indexOf(" ") >= 0 ? '"' + valor + '"' : valor))
    }
    return salida.join(" ")
}

/// Si un trozo es una sola etiqueta, `{nombre, fuera}`; si no, null. Vale
/// `#x`, `etiqueta:x` (o `tag:x`) y lo mismo con `-` delante, que la deja
/// fuera. Las de «cualquiera de» (`#a|b`) no cuentan como una sola: esas las
/// escribió alguien a mano y los clics no las tocan.
function etiquetaDe(trozo) {
    var fuera = trozo.charAt(0) === "-"
    var t = fuera ? trozo.substring(1) : trozo
    var nombre = null
    if (t.charAt(0) === "#") nombre = t.substring(1)
    else if (esCampo(t, "etiqueta")) nombre = valorDe(t)
    if (nombre === null || nombre.length === 0 || nombre.indexOf("|") >= 0) return null
    return { nombre: nombre, fuera: fuera }
}

/// 1 si se filtra por la etiqueta, -1 si se deja fuera, 0 si no está.
function estadoEtiqueta(texto, nombre) {
    var t = trozos(texto)
    for (var i = 0; i < t.length; ++i) {
        var e = etiquetaDe(t[i])
        if (e && e.nombre === nombre) return e.fuera ? -1 : 1
    }
    return 0
}

/// Pone la etiqueta en ese estado (1 filtrar, -1 dejar fuera, 0 quitar).
/// Va en el sitio donde ya estaba, o al final; cualquier otra aparición de la
/// misma etiqueta se quita, para que no queden `#x -#x` a la vez.
function ponerEtiqueta(texto, nombre, estado) {
    var t = trozos(texto)
    var salida = []
    var nuevo = estado === 0 ? "" : (estado < 0 ? "-" : "") + comoEtiqueta(nombre)
    var puesto = false
    for (var i = 0; i < t.length; ++i) {
        var e = etiquetaDe(t[i])
        if (e && e.nombre === nombre) {
            if (nuevo.length > 0 && !puesto) { salida.push(nuevo); puesto = true }
        } else {
            salida.push(t[i].indexOf(" ") >= 0 ? '"' + t[i] + '"' : t[i])
        }
    }
    if (nuevo.length > 0 && !puesto) salida.push(nuevo)
    return salida.join(" ")
}

/// Quita del buscador todas las etiquetas sueltas, dentro y fuera. Las de
/// «cualquiera de» se quedan: no las puso ningún clic.
function quitarEtiquetas(texto) {
    var t = trozos(texto)
    var salida = []
    for (var i = 0; i < t.length; ++i)
        if (!etiquetaDe(t[i])) salida.push(t[i].indexOf(" ") >= 0 ? '"' + t[i] + '"' : t[i])
    return salida.join(" ")
}

/// Cuántas etiquetas hay puestas en el buscador, dentro y fuera.
function cuantasEtiquetas(texto) {
    var t = trozos(texto)
    var n = 0
    for (var i = 0; i < t.length; ++i)
        if (etiquetaDe(t[i])) ++n
    return n
}

/// Las muestras del filtro de color. Son valores que se buscan, no colores de
/// la interfaz: por eso viven aquí como datos y no en el tema. Doce tonos que
/// cubren la rueda y los neutros, que es lo que se busca de verdad —«algo
/// azul», «algo oscuro»—; para afinar está el campo de al lado.
var MUESTRAS = [
    "#d93636", "#e8862a", "#e8c82a", "#3fae4a", "#2ab3b0", "#2f6fd6",
    "#8a46c9", "#e05aa8", "#8a5a36", "#141414", "#8a8a8a", "#f2f2f2"
]

/// Las muestras con una vacía delante: «sin color», para el color de carpeta.
function muestrasConNinguna() {
    return [""].concat(MUESTRAS)
}

/// Si hay palabras sueltas (texto que buscar), no solo filtros y etiquetas.
function tieneTextoLibre(texto) {
    var t = trozos(texto)
    for (var i = 0; i < t.length; ++i)
        if (t[i].indexOf(":") < 0 && t[i].charAt(0) !== "#" && t[i].charAt(0) !== "-") return true
    return false
}

/// La palabra que se está escribiendo: el último trozo, o "" si el texto acaba
/// en espacio (se empieza una nueva).
function ultimaPalabra(texto) {
    if (texto.length === 0 || texto.charAt(texto.length - 1) === " ") return ""
    var t = trozos(texto)
    return t.length > 0 ? t[t.length - 1] : ""
}

/// Cambia la palabra que se está escribiendo por `nuevo` y deja un espacio
/// detrás, para seguir. Si `nuevo` va vacío, la quita.
function cambiarUltima(texto, nuevo) {
    var t = trozos(texto)
    var empieza = texto.length === 0 || texto.charAt(texto.length - 1) === " "
    if (!empieza && t.length > 0) t.pop()
    var salida = []
    for (var i = 0; i < t.length; ++i)
        salida.push(t[i].indexOf(" ") >= 0 ? '"' + t[i] + '"' : t[i])
    if (nuevo.length > 0) salida.push(nuevo)
    var s = salida.join(" ")
    return s.length > 0 ? s + " " : ""
}

/// Un nombre para una carpeta dinámica hecho con sus filtros: «comida · sin
/// picante · vídeos». Se pone de partida; quien quiera otro, la renombra.
function nombreDe(texto) {
    var en = Qt.uiLanguage === "en"
    var zh = Qt.uiLanguage === "zh_CN"
    var FAMILIAS = zh
        ? { imagen: "图片", video: "视频", audio: "音频", modelo: "3D 模型",
            documento: "文档", tipografia: "字体", raw: "RAW", web: "网页" }
        : en
        ? { imagen: "images", video: "videos", audio: "audio", modelo: "3D",
            documento: "documents", tipografia: "fonts", raw: "RAW", web: "web pages" }
        : { imagen: "imágenes", video: "vídeos", audio: "audio", modelo: "3D",
            documento: "documentos", tipografia: "fuentes", raw: "RAW", web: "páginas web" }
    var o = zh ? "或" : (en ? " or " : " o ")
    var partes = []
    var t = trozos(texto)
    for (var i = 0; i < t.length; ++i) {
        var trozo = t[i]
        var fuera = trozo.charAt(0) === "-" && trozo.length > 1
        if (fuera) trozo = trozo.substring(1)
        var dicho = ""
        var sug = null
        for (var k = 0; k < SUGERENCIAS.length; ++k)
            if (esSugerencia(trozo, SUGERENCIAS[k])) sug = SUGERENCIAS[k]
        if (sug) {
            dicho = textoDe(sug).replace(/^(tipo|type|forma|shape): |^(类型|形状)：/, "")
        } else if (trozo.charAt(0) === "#") {
            dicho = trozo.substring(1).split("|").join(o)
        } else if (esCampo(trozo, "etiqueta")) {
            dicho = valorDe(trozo).split("|").join(o)
        } else if (esCampo(trozo, "tipo") || esCampo(trozo, "ext")) {
            var v = valorDeDentro("tipo", valorDe(trozo).toLowerCase())
            dicho = FAMILIAS[v] || v
        } else if (esCampo(trozo, "estrellas")) {
            dicho = valorDe(trozo).replace(">=", "≥").replace("<=", "≤") + " ★"
        } else if (esCampo(trozo, "orden")) {
            continue
        } else {
            dicho = trozo.replace(":", " ")
        }
        if (dicho.length > 0) partes.push((fuera ? (zh ? "不含" : (en ? "without " : "sin ")) : "") + dicho)
    }
    var n = partes.join(" · ")
    if (n.length > 60) n = n.substring(0, 59) + "…"
    return n.length > 0 ? n : (zh ? "智能文件夹" : (en ? "smart folder" : "carpeta dinámica"))
}

/// `#etiqueta` como se escribe en el buscador: entre comillas si lleva
/// espacios, que si no serían dos palabras.
function comoEtiqueta(nombre) {
    return nombre.indexOf(" ") >= 0 ? '#"' + nombre + '"' : "#" + nombre
}

/// Filtros que se sugieren al escribir: lo que se teclea, y lo que se pone.
var SUGERENCIAS = [
    { claves: ["imagen", "imágenes", "foto", "fotos", "image", "images", "photo", "photos", "picture", "图片", "图像", "照片"], texto: "tipo: imágenes", zh: "图片", en: "type: images", token: "tipo:imagen", icono: "cuadricula" },
    { claves: ["video", "vídeo", "vídeos", "videos", "clip", "视频", "影片"], texto: "tipo: vídeos", zh: "视频", en: "type: videos", token: "tipo:video", icono: "video" },
    { claves: ["audio", "sonido", "música", "musica", "sound", "music", "音频", "音乐", "声音"], texto: "tipo: audio", zh: "音频", en: "type: audio", token: "tipo:audio", icono: "orden" },
    { claves: ["3d", "modelo", "stl", "malla", "model", "mesh", "模型", "三维模型"], texto: "tipo: 3D", zh: "3D 模型", en: "type: 3D", token: "tipo:modelo", icono: "forma" },
    { claves: ["pdf", "documento", "document", "文档"], texto: "tipo: documentos", zh: "文档", en: "type: documents", token: "tipo:documento", icono: "pegar" },
    { claves: ["fuente", "tipografía", "tipografia", "letra", "font", "typeface", "字体"], texto: "tipo: fuentes", zh: "字体", en: "type: fonts", token: "tipo:tipografia", icono: "etiqueta" },
    { claves: ["web", "webs", "página", "páginas", "pagina", "paginas", "html", "page", "pages", "website", "网页"], texto: "tipo: páginas web", zh: "网页", en: "type: web pages", token: "tipo:web", icono: "externo" },
    { claves: ["hoy", "today"], texto: "importado hoy", zh: "今天导入", en: "imported today", token: "fecha:hoy", icono: "fecha" },
    { claves: ["ayer", "yesterday"], texto: "importado ayer", zh: "昨天导入", en: "imported yesterday", token: "fecha:ayer", icono: "fecha" },
    { claves: ["semana", "reciente", "recientes", "week", "recent", "本周"], texto: "importado esta semana", zh: "近 7 天导入", en: "imported this week", token: "fecha:7d", icono: "fecha" },
    { claves: ["mes", "month", "本月"], texto: "importado este mes", zh: "近 30 天导入", en: "imported this month", token: "fecha:30d", icono: "fecha" },
    { claves: ["repetidos", "duplicados", "copias", "duplicates", "dupes", "重复项", "重复"], texto: "solo repetidos", zh: "仅显示重复项", en: "duplicates only", token: "repetidos:si", icono: "repetidos" },
    { claves: ["estrellas", "favoritos", "mejores", "stars", "rating", "favorites", "best", "收藏", "高评分"], texto: "4 estrellas o más", zh: "4 星及以上", en: "4 stars or more", token: "estrellas:>=4", icono: "estrella" },
    { claves: ["apaisada", "horizontal", "landscape", "横向"], texto: "forma: apaisada", zh: "形状：横向", en: "shape: landscape", token: "orientacion:apaisada", icono: "forma" },
    { claves: ["vertical", "retrato", "portrait", "纵向"], texto: "forma: vertical", zh: "形状：纵向", en: "shape: portrait", token: "orientacion:vertical", icono: "forma" },
    { claves: ["cuadrada", "square", "正方形"], texto: "forma: cuadrada", zh: "形状：正方形", en: "shape: square", token: "orientacion:cuadrada", icono: "forma" },
    { claves: ["papelera", "tirado", "trash", "deleted", "回收站"], texto: "la papelera", zh: "回收站", en: "the trash", token: "papelera:si", icono: "papelera" },
    { claves: ["+18", "adulto", "adult", "nsfw", "成人内容"], texto: "marcado +18", zh: "标记为 18+", en: "marked 18+", token: "adulto:si", icono: "escudo" }
]

/// Lo que escribe una sugerencia en el buscador, en el idioma de la interfaz.
function tokenDe(sug) {
    var i = sug.token.indexOf(":")
    return filtro(sug.token.substring(0, i), sug.token.substring(i + 1))
}

/// Si un trozo del buscador es esa sugerencia, escrita en cualquier idioma.
function esSugerencia(trozo, sug) {
    var i = sug.token.indexOf(":")
    var campo = sug.token.substring(0, i)
    return esCampo(trozo, campo)
           && valorDeDentro(campo, valorDe(trozo)) === sug.token.substring(i + 1)
}

/// Lo que se enseña de una sugerencia, en el idioma de la interfaz. El token
/// que se escribe en el buscador es el mismo en los dos: el núcleo los
/// entiende todos (ver `filtro.rs`).
function textoDe(sug) {
    return Qt.uiLanguage === "zh_CN" ? sug.zh : (Qt.uiLanguage === "en" ? sug.en : sug.texto)
}
