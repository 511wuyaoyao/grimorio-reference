// Vídeo y sonido dentro del visor.
//
// Vive en un archivo aparte a propósito. `import QtMultimedia` falla entero si
// el módulo no está instalado, y un import que falla se lleva por delante el
// archivo que lo escribe: puesto en `Visor.qml` no habría visor, ni para las
// fotos. Aquí lo peor que puede pasar es que un `Loader` se quede en `Error` y
// el visor siga enseñando el fotograma de portada, que es lo que hacía antes.
import QtQuick
import QtMultimedia
import "textos.js" as Textos

Item {
    id: reproductor

    /// La URL del archivo original, hecha por el núcleo. Construirla a mano
    /// con "file://" + ruta se rompe con los espacios y las almohadillas.
    property url fuente
    function esOnline() {
        return Qt.platform.os === "windows" && String(fuente).startsWith("https://") && (nativeBili.accepts(fuente) || nativeDouyin.accepts(fuente))
    }
    readonly property bool online: esOnline()
    readonly property bool douyin: online && nativeDouyin.accepts(fuente)
    readonly property var proveedor: !online ? null : douyin ? nativeDouyin : nativeBili
    property bool streaming: false
    property bool webFrames: false
    property int webPosition: 0
    property int webDuration: 0
    property bool webPlaying: false
    function syncWebSettings() {
        if (webFrames && proveedor)
            reproductor.proveedor.frameControl(reproduccion, {rate: velocidad, loop: bucle, muted: silencio, volume: ganancia(volumen)})
    }
    onVelocidadChanged: syncWebSettings()
    onBucleChanged: syncWebSettings()
    onVolumenChanged: syncWebSettings()
    onSilencioChanged: syncWebSettings()
    function seekMedia(ms) {
        if (webFrames) reproductor.proveedor.frameControl(reproduccion, {seek: ms})
        else reproduccion.setPosition(ms)
    }
    property int albumIndex: 0
    property int albumCount: 1
    property bool albumPicture: false
    property bool albumMusic: false
    property bool picturePaused: false
    function startAlbumMusic() {
        if (picturePaused || !enPantalla || !albumMusic) return
        pendiente=reproduccion.mediaStatus===MediaPlayer.LoadingMedia
        if (!enMarcha) reproduccion.play()
    }
    function flipPage(step) {
        if (!douyin || albumCount<2) return false
        const next=albumIndex+step
        if (next<0 || next>=albumCount) return false
        if (preparando) return true
        quitarTramo()
        quitarZoom()
        streaming=false
        preparando=true
        hayFotograma=false
        pendiente=false
        picturePaused=false
        albumPicture=false
        textoError=""
        albumIndex=next
        nativeDouyin.selectPage(reproduccion,next)
        fotogramasAntes=fotogramas.cuenta(salidaVideo.videoSink)
        return true
    }
    Connections {
        target: reproductor.proveedor
        function onFrameState(target,ms,length,playing) {
            if (target !== reproduccion || !reproductor.enPantalla) return
            reproductor.webPosition = ms
            reproductor.webDuration = length
            reproductor.webPlaying = playing
            if (!reproductor.webFrames) {
                reproductor.webFrames = true
                reproductor.pendiente = false
                reproductor.preparando = false
                reproductor.streaming = true
                reproductor.syncWebSettings()
            }
            reproductor.applyStart()
        }
    }
    Connections {
        target: reproductor.douyin ? nativeDouyin : null
        function onMusicReady(target) {
            if (target!==reproduccion || !reproductor.enPantalla || !reproductor.albumPicture) return
            reproductor.albumMusic=true
            reproductor.startAlbumMusic()
        }
        function onAlbum(target,index,count,image,hasMusic) {
            if (target!==reproduccion || !reproductor.enPantalla) return
            reproductor.albumIndex=index
            reproductor.albumCount=count
            reproductor.albumPicture=String(image).length>0
            reproductor.albumMusic=hasMusic
            if (count > 1 || reproductor.albumPicture) {
                reproductor.resumeAt = -1
                reproductor.quitarTramo()
            }
            if (!reproductor.albumPicture) return
            reproductor.pendiente=false
            reproductor.preparando=false
            reproductor.hayFotograma=true
            reproductor.streaming=true
            if (hasMusic) reproductor.startAlbumMusic()
        }
    }
    readonly property bool esperandoInicio: online && enPantalla && !roto && !hayFotograma
        && (preparando || streaming || !compacto)
    readonly property string calidadOnline: {
        if (!online || !streaming || !hayFotograma || salidaVideo.sourceRect.width <= 0) return ""
        const rate = Number(reproduccion.metaData.value(MediaMetaData.VideoFrameRate))
        return Math.round(salidaVideo.sourceRect.width) + "×" + Math.round(salidaVideo.sourceRect.height)
            + (rate > 0 ? " · " + Math.round(rate * 100) / 100 + " fps" : "")
    }
    Timer {
        interval: 30000
        running: reproductor.esperandoInicio
        onTriggered: {
            reproductor.soltarOnline()
            reproductor.textoError = "等待首帧超时，请重试或打开原网页"
        }
    }
    Timer {
        interval: 150
        running: !reproductor.webFrames && reproductor.esperandoInicio && reproductor.streaming && reproductor.resumePlaying && !reproductor.enMarcha
        onTriggered: {
            if (reproduccion.playbackState === MediaPlayer.StoppedState &&
                (reproduccion.mediaStatus === MediaPlayer.LoadedMedia ||
                 reproduccion.mediaStatus === MediaPlayer.BufferedMedia)) reproduccion.play()
        }
    }
    readonly property bool canSetPoster: Qt.platform.os === "windows" && enPantalla && !soloSonido &&
        !albumPicture && !enMarcha && !drawing && cropReady && !cambio.running &&
        idCargado === idElemento && idElemento.length > 0 && saltoPendiente < 0
    function setPoster() {
        return canSetPoster && cardStore.savePoster(idElemento, salidaVideo.videoSink, cropWindow.region, cropper.mode)
    }
    function capturarOnline() {
        return streaming && hayFotograma ? proveedor.capture(reproduccion) : ""
    }
    readonly property bool canTrim: online && idElemento.length > 0 && !albumPicture && albumCount === 1
    property var clips: []
    property bool editingClips: false
    property int editIndex: -1
    property bool scrubbing: false
    property real stepRemainder: 0
    property real previewMs: -1
    property string activeEdge: ""
    function pausePreview() {
        pendiente = false
        resumePlaying = false
        if (webFrames) reproductor.proveedor.frameControl(reproduccion, {play:false})
        else reproduccion.pause()
    }
    function startPreview(edge) {
        stepRemainder = 0
        activeEdge = edge
        scrubbing = true
        pausePreview()
    }
    function previewAt(ms) {
        let t = Math.round(Math.max(0, Math.min(duracion, ms)))
        if (activeEdge === "a") {
            t = Math.max(0, Math.min(t, (puntoB < 0 ? duracion : puntoB) - 1))
            puntoA = t
        } else if (activeEdge === "b") {
            t = Math.min(duracion, Math.max(t, Math.max(0, puntoA) + 1))
            puntoB = t
        }
        clipError = ""
        previewMs = t
        irA(Math.min(t, Math.max(0, duracion - 1)))
    }
    function endPreview() {
        if (!scrubbing) return
        if (saltoPendiente >= 0) {
            frenoSalto.stop()
            seekMedia(saltoPendiente)
            saltoPendiente = -1
        }
        scrubbing = false
        if (editingClips || timelineEditor) pausePreview()
        else previewMs = -1
    }
    function chooseClip(i) {
        editIndex = i
        puntoA = clips[i].start
        puntoB = clips[i].end
        startPreview("")
        previewAt(puntoA)
        endPreview()
    }
    onEditingClipsChanged: {
        if (editingClips) pausePreview()
        else { previewMs = -1; scrubbing = false; activeEdge = "" }
    }
    property string clipError: ""
    readonly property bool localRange: !online && !timelineEditor && conMandos &&
        !soloSonido && idElemento.length > 0 && String(fuente).startsWith("file:") && typeof clipStore !== "undefined"
    function restoreLocalRange() {
        if (!localRange || !enPantalla || cambio.running || idCargado !== idElemento) return
        clips = clipStore.read(idElemento)
        if (savedClip && sePuedeSaltar) {
            frenoSalto.stop()
            saltoPendiente = ultimoSalto = -1
            seekMedia(clips[0].start)
        }
    }
    readonly property bool savedClip: (canTrim || localRange) && !editingClips && clips.length > 0 &&
                                      clips[0].start < duracion
    function restoreClip() {
        editingClips = false
        quitarTramo()
        clips = canTrim ? clipStore.read(idElemento) : []
        resumeAt = clips.length && clips[0].start > 0 ? clips[0].start : -1
    }
    function commitClips(next) {
        if (!canTrim) return false
        if (!(next.length ? clipStore.write(idElemento, next) : clipStore.clear(idElemento))) {
            clipError = "保存失败，请检查素材库写入权限"
            return false
        }
        clips = next
        quitarTramo()
        return true
    }
    function addClip() {
        if (puntoA < 0 && puntoB < 0) return
        const start = Math.round(Math.max(0, puntoA))
        const end = puntoB < 0 ? duracion : Math.round(puntoB)
        if (start >= end || end > duracion) {
            clipError = "请选择不同的起点和终点"
            return
        }
        if (clips.some((c,i) => i !== editIndex && start < (c.end < 0 ? duracion : c.end) && end > c.start)) {
            clipError = "与已保存片段重叠，请调整起止点"
            return
        }
        const next = clips.slice()
        if (editIndex >= 0) next.splice(editIndex, 1)
        next.push({start: start, end: puntoB < 0 ? -1 : end})
        next.sort((a,b) => a.start - b.start)
        commitClips(next)
    }
    function finishClips() {
        quitarTramo()
        editingClips = false
        if (savedClip) {
            frenoSalto.stop()
            saltoPendiente = ultimoSalto = -1
            seekMedia(clips[0].start)
        }
    }
    // Return the next retained position, or -1 at the end of the last segment.
    function retainedPosition(p) {
        for (const c of clips) {
            if (c.start >= duracion) break
            if (p < c.start) return c.start
            if (c.end < 0 || p < c.end) return p < duracion ? p : -1
        }
        return -1
    }
    function applyStart() {
        if (resumeAt < 0 || !streaming || !enPantalla || duracion <= 0 || !sePuedeSaltar) return false
        const pos = resumeAt
        resumeAt = -1

        pendiente = false
        seekMedia(pos < duracion ? pos : 0)
        if (!webFrames) {
            if (resumePlaying) reproduccion.play()
            else reproduccion.pause()
        }
        return true
    }
    property real resumeAt: -1
    property bool resumePlaying: true
    function cambiarCalidad(value) {
        if (douyin || !streaming || !enPantalla || !online || nativeBili.current === value) return
        resumeAt = reproduccion.position
        resumePlaying = enMarcha
        preparando = true
        streaming = false
        hayFotograma = false
        pendiente = false
        textoError = ""
        nativeBili.selectQuality(value)
        fotogramasAntes = fotogramas.cuenta(salidaVideo.videoSink)
    }
    function iniciarOnline() {
        if (!enPantalla || preparando || streaming || !esOnline()) return
        textoError = ""
        preparando = true
        pendiente = true
        resumePlaying = true
        restoreClip()
        const overrideMode = typeof ventana !== "undefined" && !compacto ? ventana.biliOverride : -1
        directBili = !douyin && (compacto || overrideMode === 0 || (overrideMode !== 1 && !biliModule.officialPlayback))
        recovered = false
        lastPosition = 0
        lastPlaying = true
        if (!douyin && !directBili)
            nativeBili.startOfficial(reproduccion, fuente)
        else proveedor.start(reproduccion, fuente)
    }
    property bool directBili: false
    property bool recovered: false
    property real lastPosition: 0
    property bool lastPlaying: true
    onPosicionChanged: if (directBili && streaming && posicion > 0 && !recover.running) lastPosition = posicion
    onEnMarchaChanged: if (directBili && streaming && !recover.running && reproduccion.playbackState !== MediaPlayer.StoppedState)
        lastPlaying = enMarcha
    function tryRecover() {
        if (recover.running) return true
        if (!directBili || !online || !streaming || !enPantalla || recovered || !lastPosition || cambio.running) return false
        recovered = true
        recover.restart()
        return true
    }
    Timer {
        id: recover
        interval: 250
        onTriggered: {
            if (!reproductor.directBili || !reproductor.enPantalla || cambio.running || !reproductor.online) return
            const pos = reproductor.lastPosition
            const playing = reproductor.lastPlaying
            const quality = nativeBili.current
            reproductor.soltarOnline()
            reproductor.directBili = true
            reproductor.resumeAt = pos
            reproductor.resumePlaying = playing
            reproductor.preparando = true
            reproductor.textoError = ""
            nativeBili.restart(reproduccion, reproductor.fuente, quality)
        }
    }
    function soltarOnline() {
        recover.stop()
        directBili = false
        webFrames = false
        frenoSalto.stop()
        saltoPendiente = -1
        ultimoSalto = -1
        albumPicture=false
        albumMusic=false
        picturePaused=false
        albumIndex=0
        albumCount=1
        if (Qt.platform.os === "windows") {
            nativeBili.release(reproduccion)
            nativeDouyin.release(reproduccion)
        }
        streaming = false
        pendiente = false
        hayFotograma = false
        fotogramasAntes = fotogramas.cuenta(salidaVideo.videoSink)
        preparando = false
    }
    Connections {
        target: reproductor.proveedor
        function onReady(target) {
            if (target !== reproduccion || !reproductor.online) return
            reproductor.streaming = true
            reproductor.preparando = false
            if (reproductor.resumeAt >= 0) reproductor.applyStart()
            else if (reproductor.enPantalla) reproduccion.play()
        }
        function onFailed(target, message) {
            if (target !== reproduccion) return
            if (reproductor.tryRecover()) return
            reproductor.webFrames=false
            reproductor.albumCount=1
            reproductor.preparando = false
            reproductor.pendiente = false
            reproductor.streaming = false
            reproductor.textoError = message
        }
    }
    /// El id del elemento, para pedir sus derivados: la copia reproducible de
    /// un vídeo que no se abre, la onda de un sonido, la tira de fotogramas.
    property string idElemento: ""
    /// El sonido no tiene imagen: detrás de los mandos va su carátula.
    property bool soloSonido: false
    property url caratula
    /// Si lo que reproduce está a la vista. Dejar de estarlo lo calla: el
    /// reproductor sobrevive al visor que lo enseña.
    property bool enPantalla: true
    /// Volver a empezar al terminar. En la malla, siempre: un vídeo que se
    /// queda congelado en su último fotograma parece roto.
    property bool bucle: false
    property bool silencio: false
    /// Los mandos de abajo y el triángulo de en medio. En una celda de la malla
    /// no caben ni hacen falta: ahí el vídeo es una miniatura que se mueve.
    property bool conMandos: true
    property bool timelineEditor: false
    /// Si lo que llega se pone en marcha solo. El panel de detalle lo apaga
    /// si así se pide en ajustes; en la malla y en el visor, siempre.
    property bool arrancarSolo: true
    /// Arrancar lo que acaba de llegar: siempre en la malla, y con mandos
    /// solo si así se quiere.
    readonly property bool arrancaAlLlegar: !conMandos || arrancarSolo
    /// Al salir de pantalla, qué había y si estaba sonando. Volver con lo
    /// mismo lo deja como estaba: plegar el panel con el vídeo en pausa y
    /// desplegarlo lo ponía en marcha, como si nadie lo hubiera parado.
    property string fuenteAlSalir: ""
    property bool sonabaAlSalir: false
    /// Lo pide el panel de detalle. El visor no: abrirlo con doble clic es
    /// pedir verlo, y tiene que arrancar aunque la última vez se parara.
    property bool recordarPausa: false
    /// Mandos de lo justo —parar, tiempo y barra— para el panel de la
    /// derecha, donde la fila entera no cabe. El sonido se queda en carátula.
    property bool compacto: false
    /// Esconder los mandos y el cursor: lo pide el visor cuando el vídeo
    /// corre y el ratón lleva un rato quieto.
    property bool mandosOcultos: false
    /// Si la ventana está a pantalla completa, para el botón que la alterna.
    property bool enPantallaCompleta: false
    /// El vídeo encaja encima de los mandos en vez de por debajo: en el
    /// visor, con la interfaz puesta, la barra tapaba el pie del vídeo. Sin
    /// esto (pantalla completa, «solo el elemento», el panel) los mandos van
    /// encima y se apartan solos.
    property bool reservarMandos: false
    /// Lo que mide la barra de los mandos, para quien encaja cosas alrededor.
    readonly property real alturaMandos: transporte.height
    signal pedirPantallaCompleta()
    /// El ratón se ha movido encima del vídeo: quien esconde los mandos
    /// tiene que volver a enseñarlos.
    signal actividad(real x, real y)
    /// Si el ratón está sobre los mandos: ahí no se esconden.
    readonly property bool ratonEnMandos: transporte.encima
    /// Doble clic donde no hay pantalla completa que pedir (el panel de
    /// detalle): quien lo enseña decide, y el panel abre el visor.
    signal dobleClic()

    // ---------------------------------------------------- zoom del vídeo
    /// En el visor, la rueda acerca el vídeo sin pararlo, alrededor del
    /// ratón; acercado, arrastrar mueve el encuadre. Como en las fotos, hasta
    /// ver los píxeles: el tope es el mismo, 64 de pantalla por cada uno del
    /// vídeo, y de 2× en adelante se pinta sin suavizar.
    readonly property bool conZoom: conMandos && !compacto && !soloSonido
    property real zoom: 1
    property real despX: 0
    property real despY: 0
    /// Lo que ocupa un píxel del vídeo en pantalla, ajustado, sin zoom.
    readonly property real escalaAjustada: salidaVideo.sourceRect.width > 0
        ? cropWindow.factor * cropWindow.content.width / salidaVideo.sourceRect.width : 1
    /// La escala sobre el vídeo, como el número de las fotos: 100 % es un
    /// píxel del vídeo por píxel de pantalla.
    readonly property real escalaReal: zoom * escalaAjustada
    readonly property real zoomMax: Math.max(8, 64 / Math.max(0.01, escalaAjustada))

    /// Cuánto está girado el vídeo, en grados: 0, 90, 180 o 270. Lo pone
    /// quien lo enseña, con el giro guardado del elemento: es solo la vista,
    /// el archivo no se toca.
    property int giro: 0
    readonly property bool girado: giro % 180 !== 0
    onGiroChanged: quitarZoom()
    /// Girar es pedirlo: quien enseña el reproductor lo guarda en el
    /// elemento, y el giro nuevo vuelve por `giro`.
    signal pedirGiro(int grados)

    /// Un cuarto de vuelta: 1 a la derecha, -1 a la izquierda.
    function girar(sentido) {
        pedirGiro((giro + 90 * sentido + 360) % 360)
    }

    // Las cuentas del zoom van en las medidas del marco que gira (`marcoVideo`):
    // girado un cuarto, su ancho es el alto del reproductor.
    function limitarZoom() {
        const mx = (zoom - 1) * marcoVideo.width / 2
        const my = (zoom - 1) * marcoVideo.height / 2
        despX = Math.max(-mx, Math.min(mx, despX))
        despY = Math.max(-my, Math.min(my, despY))
    }

    /// Lleva el zoom a `nuevo` dejando quieto lo que hay bajo (px, py).
    function zoomA(nuevo, px, py) {
        nuevo = Math.max(1, Math.min(zoomMax, nuevo))
        const cx = marcoVideo.width / 2, cy = marcoVideo.height / 2
        const k = nuevo / zoom
        despX = (px - cx) - (px - cx - despX) * k
        despY = (py - cy) - (py - cy - despY) * k
        zoom = nuevo
        if (zoom <= 1.0001) quitarZoom()
        else limitarZoom()
    }

    function quitarZoom() { zoom = 1; despX = 0; despY = 0 }

    readonly property bool enMarcha: webFrames ? webPlaying : reproduccion.playbackState === MediaPlayer.PlayingState
    /// Roto de verdad: con error y sin una copia reproducible en camino. Mientras
    /// se prepara la copia no se dice nada alarmante —se dice que se prepara—.
    ///
    /// Con un error propio y no con `reproduccion.error`: en Qt 6.4 `play()`
    /// borra el error por dentro sin avisar, así que la propiedad que ve QML
    /// se quedaba con el último para siempre. Un fallo pasajero —«Internal data
    /// stream error» al soltar una tubería a medio montar— dejaba el rótulo
    /// encima de un vídeo que se estaba viendo perfectamente.
    readonly property bool roto: textoError.length > 0 && !preparando
    /// Lo que dijo el motor al fallar el medio cargado; vacío si va bien.
    property string textoError: ""
    readonly property real posicion: webFrames ? webPosition : reproduccion.position
    readonly property real duracion: webFrames ? webDuration : reproduccion.duration
    readonly property bool sePuedeSaltar: webFrames || reproduccion.seekable

    // ---------------------------------------------- lo que se maneja a mano
    /// De 0,1× a 2×. A cámara lenta el sonido baja de tono: el motor de
    /// multimedia de Qt 6.4 no corrige el tono al cambiar de ritmo.
    property real velocidad: 1
    readonly property var velocidades: [0.1, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 2]
    /// Dónde está la barra del volumen, de 0 a 1. Lo que se le pide a la
    /// salida sale de `ganancia()`.
    property real volumen: 1
    /// Bucle entre dos puntos, en milisegundos. -1 es «sin poner».
    property real puntoA: -1
    property real puntoB: -1
    readonly property bool hayTramo: puntoA >= 0 && puntoB > puntoA
    /// Fotogramas por segundo, para ir de uno en uno. Lo dice el archivo; si
    /// no, 30, que es lo más común y con lo que un paso se nota igual.
    readonly property real fps: {
        const f = Number(reproduccion.metaData.value(MediaMetaData.VideoFrameRate))
        return f > 1 && f < 1000 ? f : 30
    }

    // ------------------------------------------------- copia reproducible
    /// Lo que de verdad se reproduce: el original o su copia en H.264.
    property url efectiva
    property bool usandoCopia: false
    property bool preparando: false
    property string errorCopia: ""
    property string claveCopia: ""

    /// La tira de fotogramas para la vista previa de la barra, cuando llega.
    property var tira: ({})
    property string claveTira: ""
    /// El `.onda` del sonido, cuando llega.
    property string onda: ""
    property string claveOnda: ""
    property string errorOnda: ""

    /// Se ha pedido que corra, pero el medio todavía no estaba cargado.
    ///
    /// `play()` sobre un medio que aún no ha cargado no hace nada y no deja
    /// aviso, y nadie lo vuelve a intentar: era lo que dejaba el vídeo del
    /// panel de detalle parado en su portada, con el triángulo puesto,
    /// esperando un clic que no hacía falta.
    property bool pendiente: false

    function alternar() {
        if (scrubbing) return
        previewMs = -1
        activeEdge = ""
        if (esperandoInicio) return
        if (albumPicture) {
            pendiente=false
            picturePaused=!picturePaused
            nativeDouyin.pausePicture(reproduccion,picturePaused)
            if (albumMusic) {
                if (picturePaused) reproduccion.pause()
                else reproduccion.play()
            }
            return
        }
        if (online && !streaming) { iniciarOnline(); return }
        pendiente = false
        if (!enMarcha && savedClip) {
            const next = retainedPosition(posicion)
            if (next !== posicion) seekMedia(next < 0 ? clips[0].start : next)
        }
        if (webFrames) reproductor.proveedor.frameControl(reproduccion, {play: !webPlaying})
        else if (enMarcha) reproduccion.pause()
        else reproduccion.play()
    }

    // Saltar, con freno: uno cada 150 ms como mucho, y gana el último.
    //
    // Cada salto obliga al decodificador a volver al fotograma clave de antes
    // y decodificar desde ahí, y en un vídeo con claves cada diez segundos eso
    // son cientos de fotogramas. Pinchando la barra deprisa o arrastrando,
    // los saltos se amontonaban: medido, el doble de procesador que solo
    // reproduciendo, y la ventana a tirones. El primero sale en el acto, así
    // que un clic suelto no espera nada.
    property real saltoPendiente: -1
    /// A dónde se va o se acaba de ir: mientras el salto no ha llegado,
    /// `position` aún dice dónde se estaba, y contar desde ahí (un fotograma
    /// más, diez segundos más) repetiría el mismo paso.
    property real ultimoSalto: -1
    function irA(ms) {
        if (!scrubbing) { previewMs = -1; activeEdge = "" }
        if (!sePuedeSaltar) return
        const v = Math.max(0, Math.min(duracion, ms))
        ultimoSalto = v
        if (frenoSalto.running) {
            saltoPendiente = v
            return
        }
        seekMedia(v)
        frenoSalto.start()
    }
    function posicionPedida() {
        if (previewMs >= 0) return previewMs
        return frenoSalto.running && ultimoSalto >= 0 ? ultimoSalto : posicion
    }
    Timer {
        id: frenoSalto
        interval: 150
        onTriggered: {
            if (reproductor.saltoPendiente < 0) return
            reproductor.seekMedia(reproductor.saltoPendiente)
            reproductor.saltoPendiente = -1
            restart()
        }
    }

    /// Un fotograma adelante o atrás. Se para primero: avanzar de uno en uno
    /// con la película corriendo no deja ver nada.
    function paso(n) {
        if (editingClips) {
            const t = posicionPedida() + (previewMs >= 0 ? stepRemainder : 0) + n * 1000 / fps
            startPreview(activeEdge)
            previewAt(t)
            if (Math.abs(t - previewMs) <= 0.5) stepRemainder = t - previewMs
            endPreview()
            return
        }
        if (webFrames && enMarcha) reproductor.proveedor.frameControl(reproduccion, {play: false})
        else if (enMarcha) reproduccion.pause()
        pendiente = false
        irA(posicionPedida() + n * 1000 / fps)
    }

    /// Un escalón más rápido (+1) o más lento (-1) en la lista de velocidades.
    function cambiarVelocidad(d) {
        let i = velocidades.indexOf(velocidad)
        if (i < 0) i = velocidades.indexOf(1)
        velocidad = velocidades[Math.max(0, Math.min(velocidades.length - 1, i + d))]
    }

    /// Pone el principio o el final del tramo en la posición actual. Si queda
    /// al revés, se dan la vuelta: nadie quiere un bucle que no avanza.
    function marcar(cual) {
        if (canTrim) editingClips = true
        clipError = ""
        const t = Math.round(posicionPedida())
        if (cual === "a") puntoA = t
        else puntoB = t
        if (puntoA >= 0 && puntoB >= 0 && puntoB < puntoA) {
            const x = puntoA; puntoA = puntoB; puntoB = x
        }
    }

    function quitarTramo() { puntoA = -1; puntoB = -1; clipError = ""; editIndex = -1; activeEdge = "" }


    /// Adelantar o atrasar. Se pide en segundos porque es lo que piensa quien
    /// mira: «un poco atrás» son diez segundos, no cinco mil milisegundos.
    function saltar(segundos) {
        // Por `irA`, con su freno: pulsar diez veces «+10 s» seguidas son cien
        // segundos, contados desde el último salto pedido.
        irA(posicionPedida() + segundos * 1000)
    }

    // Salir de pantalla lo para; volver a entrar lo arranca.
    //
    // Cambiar de elemento con las flechas trae otra fuente: que siga sonando la
    // anterior mientras se ve la siguiente sería lo peor de los dos mundos. Y
    // la vuelta hace falta porque parar es fácil de pedir y arrancar no tenía
    // quién lo pidiera: en la malla, un reproductor que se queda sin sitio y
    // vuelve a tener el mismo se paraba y ya no volvía, porque la fuente no
    // había cambiado y era el cambio de fuente lo único que llamaba a `play`.
    // Se veía al entrar en una carpeta cuyos vídeos ya estaban en marcha: la
    // celda se quedaba en su portada para siempre.
    onEnPantallaChanged: {
        if (esOnline()) {
            if (!enPantalla) soltarOnline()
            else if (!compacto && !cambio.running && !streaming) Qt.callLater(iniciarOnline)
            return
        }
        if (enPantalla && localRange) restoreLocalRange()
        // Pausa y no `stop`: parar suelta la tubería de multimedia entera y
        // volver a arrancarla cuesta cientos de milisegundos en el hilo de
        // interfaz. Pausado no decodifica nada y vuelve al instante. Lo que sí
        // hace `stop` es soltar la memoria, y de eso se encarga `soltar`.
        if (!enPantalla) {
            fuenteAlSalir = String(fuente)
            sonabaAlSalir = enMarcha || pendiente
            // Y se olvida el arranque pendiente: si no, el medio que acaba de
            // cargar lo cumplía detrás del visor. Era el panel de detalle
            // sonando debajo del visor abierto con doble clic: el primer clic
            // le daba el vídeo, el segundo abría el visor y lo pausaba, y a
            // los cien milisegundos el vídeo terminaba de cargar y arrancaba.
            pendiente = false
            reproduccion.pause()
        } else if (cambio.running) {
            // La fuente nueva está en camino: arrancar la vieja sería oírla un
            // momento. Ya arrancará la nueva al llegar.
            pendiente = arrancaAlLlegar
        } else if (String(fuente).length > 0) {
            const misma = recordarPausa && String(fuente) === fuenteAlSalir
            if (misma ? sonabaAlSalir : arrancaAlLlegar) {
                pendiente = true
                reproduccion.play()
            }
        }
    }

    // Pausado se vuelve al instante; pausado para siempre se paga.
    //
    // Una tubería en pausa no decodifica, pero se queda con todo lo suyo: en
    // una máquina con decodificador de vídeo por GPU, cada una arrastra su
    // contexto y su memoria. Medido rodando la malla arriba y abajo cinco
    // veces: pausando y ya está, de 0,93 a 1,33 GB; soltándolas, de 0,73 a
    // 0,81. Así que se pausa primero —volver a la carpeta de la que se acaba de
    // salir no cuesta nada— y se suelta si el hueco no vuelve.
    Timer {
        interval: 3000
        running: !reproductor.conMandos && !reproductor.enPantalla
                 && String(reproductor.fuente).length > 0
        onTriggered: reproduccion.stop()
    }

    // Cambiar de fuente: se pausa ya y se cambia un poco después.
    //
    // Lo caro de cambiar no es abrir el vídeo nuevo, que va en segundo plano y
    // vuelve en un milisegundo: es soltar el viejo. Qt 6.4 lo baja a NULL y
    // espera a que acabe, en el hilo de interfaz. Medido con el banco de
    // cambiar entre dos vídeos cada segundo y medio: con `stop` y fuente
    // seguidos, 733 ms de interfaz congelada de mediana y 1,4 s de máximo;
    // sin el `stop`, 455; soltando una tubería que ya estaba en pausa, 116.
    // La pausa en sí no espera a nada (0 ms) y con 100 ms ya ha asentado: con
    // 50 todavía se notaba (170 ms), con 200 no se gana más.
    //
    // Y de paso, una ráfaga de cambios —pasar el ratón por varias celdas
    // seguidas— solo paga el último.
    onFuenteChanged: {
        if (Qt.platform.os === "windows" && String(fuenteCargada).startsWith("https://")) soltarOnline()
        quitarZoom()
        hayFotograma = false
        rescate.intentos = 0
        clips = []
        scrubbing = false
        previewMs = -1
        editingClips = false
        resumeAt = -1
        quitarTramo()
        preparando = false
        errorCopia = ""
        tira = ({})
        onda = ""
        errorOnda = ""
        // Y se olvida qué onda se pidió: si no, volver a un sonido ya visto
        // —sonido, vídeo, el mismo sonido— daba la petición por hecha con la
        // onda ya borrada, y el panel se quedaba en «analizando» para siempre.
        claveOnda = ""
        pendiente = String(fuente).length > 0 && enPantalla && arrancaAlLlegar
        if (!String(fuente).length) {
            // Clearing the selection is a release, never a new load.
            cambio.stop()
            fuenteCargada = ""
            idCargado = ""
            usandoCopia = false
            efectiva = ""
            return
        }
        if (String(efectiva).length === 0) {
            aplicarFuente()
        } else {
            reproduccion.pause()
            cambio.restart()
        }
        Qt.callLater(pedirOnda)
    }

    Timer {
        id: cambio
        interval: 100
        onTriggered: reproductor.aplicarFuente()
    }

    /// El elemento y el archivo que de verdad están cargados. Los derivados se
    /// piden con estos y no con `idElemento` y `fuente`, que pueden ir ya por
    /// el siguiente: un error o una duración que llega tarde es del que está
    /// cargado, y pedir su copia con el id del otro la guarda donde no es.
    property string idCargado: ""
    property url fuenteCargada

    function aplicarFuente() {
        hayFotograma = false
        fotogramasAntes = fotogramas.cuenta(salidaVideo.videoSink)
        idCargado = idElemento
        fuenteCargada = fuente
        textoError = ""
        // Si ya se sabe que este vídeo necesita copia —se convirtió antes en
        // esta sesión—, se va directo a ella y no se pasa otra vez por el error.
        if (esOnline()) {
            usandoCopia = false
            ponerEfectiva("")
            pendiente = false
            if (enPantalla && !compacto) Qt.callLater(iniciarOnline)
            return
        }
        const hecha = idElemento.length > 0 ? derivados.hecho("proxy:" + idElemento) : ({})
        usandoCopia = hecha.ok === true
        if (localRange && enPantalla) clips = clipStore.read(idElemento)
        ponerEfectiva(usandoCopia ? derivados.url(hecha.ruta) : fuente)
        // Fuera de pantalla se carga pero no se arranca. El visor cerrado
        // tiene su reproductor vivo —ver `hizoFalta` en Visor.qml— y le llega
        // cada vídeo que se elige en la malla: arrancando aquí sonaba por
        // detrás a la vez que el del panel de detalle, el mismo vídeo dos
        // veces, y solo se callaba al elegir algo que no fuera un vídeo.
        // Ya arrancará `onEnPantallaChanged` cuando se vea.
        pendiente = String(fuente).length > 0 && enPantalla && arrancaAlLlegar
        if (pendiente) reproduccion.play()
        corregirColor = false
        claveColor = verdeCambiado && idElemento.length > 0 && String(fuente).length > 0
                     ? derivados.pedir("color", idElemento, fuente) : ""
    }

    // Los colores del vídeo, enderezados donde Qt los tuerce.
    //
    // El Qt 6.4 de Ubuntu pasa los vídeos en BT.709 de rango limitado —casi
    // todos: OBS, YouTube, Instagram, cualquier HD sin etiqueta— con dos
    // números de la fila del verde cambiados de sitio. El rojo y el azul salen
    // bien; el verde sube donde hay rojo y baja donde hay azul, así que las
    // barbas pelirrojas se ven naranja y la piel amarillea. La miniatura la
    // hace ffmpeg y sale bien, y por eso al dar al play los colores cambiaban.
    // Medido con una grabación de OBS: el verde, de media 6 niveles de más y
    // hasta 18 en los tonos medios. Qt lo arregló en 6.5.1; en Windows va 6.8.
    //
    // No se puede tocar la matriz de Qt, pero sí deshacerla: todo es lineal,
    // así que lo pintado con la mala, pasado por buena × mala⁻¹, queda como
    // si se hubiera pintado con la buena. Eso lo hace un sombreador sobre el
    // vídeo ya pintado, en una capa de coma flotante para que lo que la
    // matriz mala saca de 0..1 no se pierda antes de volver.
    //
    // Solo para los vídeos que Qt pinta con esa matriz: el núcleo mira sus
    // etiquetas con ffprobe (`color` en derivados) y dice cuál elegirá.
    readonly property bool verdeCambiado: {
        const v = String(versionQt).split(".").map(Number)
        return v[0] === 6 && (v[1] < 5 || (v[1] === 5 && (v[2] || 0) < 1))
    }
    property bool corregirColor: false
    property string claveColor: ""
    // Las matrices de Qt 6.4 y 6.5.1 para BT.709 limitado, tal cual las tiene
    // `qvideotexturehelper.cpp`: de (Y, Cb, Cr, 1) a (R, G, B, 1).
    readonly property matrix4x4 matrizQt: Qt.matrix4x4(
        1.1644,  0.0000,  1.7928, -0.9731,
        1.1644, -0.5329, -0.2132,  0.3015,
        1.1644,  2.1124,  0.0000, -1.1335,
        0,       0,       0,       1)
    readonly property matrix4x4 matrizBuena: Qt.matrix4x4(
        1.1644,  0.0000,  1.7928, -0.9731,
        1.1644, -0.2132, -0.5329,  0.3015,
        1.1644,  2.1124,  0.0000, -1.1335,
        0,       0,       0,       1)
    readonly property matrix4x4 correccionColor: matrizBuena.times(matrizQt.inverted())

    // La onda se pide cuando están las tres cosas: la fuente, el id y saber
    // que es sonido. Llegan por separado —el visor las da con un `Binding`
    // cada una y el orden entre ellos no está dicho—, así que se pregunta
    // cada vez que cambia cualquiera, y una vez por vuelta.
    onSoloSonidoChanged: Qt.callLater(pedirOnda)
    onIdElementoChanged: {
        // The loader can bind the source before the item id on first open.
        Qt.callLater(function() {
            if (!cambio.running && String(fuente) && fuenteCargada === fuente)
                idCargado = idElemento
            pedirOnda()
        })
    }
    function pedirOnda() {
        if (!conMandos || !soloSonido || String(fuente).length === 0
                || idElemento.length === 0) return
        const clave = "onda:" + idElemento
        if (clave === claveOnda && (onda.length > 0 || errorOnda.length === 0)) return
        claveOnda = derivados.pedir("onda", idElemento, fuente)
    }

    // Cuando el reproductor no sabe abrir el vídeo —ProRes, DNxHD sin
    // `gstreamer1.0-libav`— se pide al núcleo una copia en H.264 y se cambia a
    // ella. La primera vez tarda lo que tarde ffmpeg; luego está en la caché.
    Connections {
        target: reproduccion
        function onErrorOccurred(error, texto) {
            // Con un cambio en camino, el que falla es el que se va.
            if (cambio.running || error === MediaPlayer.NoError) return
            if (reproductor.albumPicture) { reproductor.pendiente=false; reproductor.albumMusic=false; return }
            if (reproductor.tryRecover()) return
            reproductor.textoError = texto.length > 0 ? texto : qsTr("error desconocido")
            if (reproductor.online || String(reproductor.fuenteCargada).startsWith("https://")) return
            if (reproductor.usandoCopia || reproductor.soloSonido
                    || reproductor.idCargado.length === 0
                    || String(reproductor.fuenteCargada).length === 0) return
            reproductor.preparando = true
            reproductor.claveCopia = derivados.pedir("proxy", reproductor.idCargado,
                                                     reproductor.fuenteCargada)
        }
        function onDurationChanged() {
            if (reproductor.online && reproductor.resumeAt >= 0 && reproduccion.duration > 0)
                Qt.callLater(reproductor.applyStart)
            // La tira se pide con la duración, que no se sabe hasta que carga.
            if (reproductor.online || String(reproductor.fuenteCargada).startsWith("https://")) return
            if (cambio.running || !reproductor.conMandos || reproductor.compacto
                    || reproductor.soloSonido || reproduccion.duration <= 0
                    || reproductor.idCargado.length === 0) return
            reproductor.claveTira = derivados.pedir(
                "tira", reproductor.idCargado, reproductor.fuenteCargada,
                { duracion: reproduccion.duration / 1000 })
        }
    }

    Connections {
        target: derivados
        function onListo(clave, r) {
            if (clave === reproductor.claveCopia && reproductor.preparando) {
                if (r.ok) {
                    reproductor.usandoCopia = true
                    reproductor.textoError = ""
                    reproductor.ponerEfectiva(derivados.url(r.ruta))
                    reproductor.pendiente = reproductor.enPantalla && reproductor.arrancaAlLlegar
                    if (reproductor.pendiente) reproduccion.play()
                } else {
                    reproductor.errorCopia = r.error
                }
                reproductor.preparando = false
            } else if (clave === reproductor.claveTira && r.ok) {
                reproductor.tira = r
            } else if (clave === reproductor.claveOnda) {
                if (r.ok) reproductor.onda = r.ruta
                else reproductor.errorOnda = r.error
            } else if (clave === reproductor.claveColor) {
                reproductor.corregirColor = r.ok === true && r.matriz === "bt709"
                                            && r.rango === "limitado"
            }
        }
    }

    // El bucle entre A y B. Un temporizador corto y no el aviso de posición:
    // la posición avisa cuando le parece, y un bucle de medio segundo que se
    // pasa de largo cien milisegundos no es un bucle.
    Timer {
        interval: 15
        repeat: true
        running: !reproductor.scrubbing && (reproductor.savedClip || (!reproductor.canTrim && reproductor.hayTramo)) &&
                 reproductor.enMarcha && reproductor.resumeAt < 0 && reproductor.sePuedeSaltar
        property double nextSeek: 0
        onRunningChanged: nextSeek = 0
        onTriggered: {
            const p = reproductor.posicion
            if (reproductor.savedClip) {
                if (Date.now() < nextSeek || frenoSalto.running) return
                const next = reproductor.retainedPosition(p)
                if (next === p) return
                if (next < 0 && !reproductor.bucle) {
                    if (reproductor.webFrames) reproductor.proveedor.frameControl(reproduccion, {play:false})
                    else reproduccion.pause()
                    return
                }
                nextSeek = Date.now() + (reproductor.webFrames ? 350 : 0)
                reproductor.seekMedia(next < 0 ? reproductor.clips[0].start : next)
                return
            }
            const ended = reproductor.hayTramo && p >= reproductor.puntoB
            if ((ended || p < reproductor.puntoA - 100) && Date.now() >= nextSeek) {
                nextSeek = Date.now() + (reproductor.webFrames ? 350 : 0)
                reproductor.seekMedia(reproductor.puntoA)
            }
        }
    }

    // Vuelve a intentarlo cuando la tubería anda y no llega ni un fotograma.
    //
    // Qt lo avisa por la salida de errores —«Failed to start video surface due
    // to main thread blocked»— y ahí se queda: el motor de multimedia le pide
    // el relevo al hilo de interfaz para montar la salida, se cansa de esperar
    // y no vuelve a pedirlo. El reproductor sigue contando posición, pero la
    // celda es una foto quieta para siempre. Pasa al arrancar, que es cuando la
    // malla está decodificando la primera pantalla.
    //
    // Se cuentan los fotogramas que llegan a la salida. Ni la posición ni el
    // tamaño valen para esto: la posición avanza igual —lo que falla es
    // enseñar, no decodificar— y el tamaño se rellena en cuanto se conoce el
    // formato, se llegue a ver algo o no. Medido: con ocho avisos de esos, los
    // cinco reproductores decían tener tamaño y posición.
    //
    // Solo en la malla. En el visor hay un botón de play a mano y el vídeo
    // ocupa la pantalla: ahí un reintento a ciegas se ve más que el fallo.
    //
    // Se cuentan en C++ y no con un `Connections` a `videoFrameChanged`: aquí
    // cada aviso dejaba el fotograma retenido en JavaScript hasta el siguiente
    // recolector, una textura por fotograma, y en cuatro minutos de vídeo la
    // tarjeta estaba llena y el programa moría. El porqué, en `fotogramas.h`.
    Component.onCompleted: fotogramas.vigilar(salidaVideo.videoSink)

    Timer {
        id: rescate
        interval: 3000
        repeat: true
        // Un sonido no da fotogramas nunca: «no llega ninguno» no es fallo, y
        // reiniciarlo cada tres segundos lo devolvía al principio sin parar.
        running: !reproductor.conMandos && !reproductor.soloSonido && reproductor.enPantalla
                 && String(reproductor.fuente).length > 0 && intentos < 3
        /// Tres y para. Si a la tercera no llega nada, no es la carrera del
        /// arranque, y reintentar cada tres segundos sería un tic para siempre.
        property int intentos: 0
        property int vistos: 0
        onTriggered: {
            const total = fotogramas.cuenta(salidaVideo.videoSink)
            const llegados = total - vistos
            vistos = total
            // Cualquier fotograma vale. Con la pantalla apagada el compositor
            // deja de pedir dibujado y bajan a un puñado por vuelta: eso no es
            // estar roto, y reiniciar ahí sería un tic contra nadie.
            // Con error no se insiste: si la tarjeta se ha quedado sin
            // decodificadores, reintentar es pedirle otro al que no tiene.
            if (cambio.running) return
            if (reproductor.roto) {
                intentos = 3
                return
            }
            if (llegados > 0 || reproduccion.playbackState !== MediaPlayer.PlayingState) {
                intentos = 0
                return
            }
            intentos += 1
            reproduccion.stop()
            reproduccion.play()
        }
    }

    // Sonar por la salida que el sistema tenga ahora, no por la que tenía al
    // abrir el programa.
    //
    // `AudioOutput` se queda con el dispositivo por defecto de cuando se
    // crea, y en Qt 6.4 `MediaDevices.defaultAudioOutput` no cambia nunca
    // aunque el sistema cambie de salida. Cada tubería nueva abría el sonido
    // pidiendo ese dispositivo viejo por su nombre, y PipeWire lo dejaba allí
    // aunque el resto del escritorio ya sonara por otro lado. La salida buena
    // la dice `salidaSonido` (ver salida.h), que pregunta al sistema; aquí se
    // busca entre los dispositivos de Qt el que tiene ese nombre.
    //
    // Y solo se cambia con la tubería vacía. Qt 6.4 cambia el dispositivo
    // quitando el elemento de sonido y poniendo otro en cuanto la tubería
    // suelta lo que lleva entre manos, y espera a eso sin tope, en el hilo de
    // la interfaz. Con un vídeo en pausa o parado, el elemento de sonido se
    // queda sujetando el primer trozo y no lo suelta nunca; con una salida que
    // acaba de irse (unos auriculares Bluetooth que se apagan solos al rato)
    // tampoco. La ventana entera se quedaba congelada para siempre, y era lo
    // que pasaba al dejar Grimorio abierto un rato: los auriculares se
    // apagaban, el sistema cambiaba de salida y el visor tenía un vídeo
    // cargado. Visto en gdb: `QGstreamerAudioOutput::setAudioDevice` esperando
    // en `QSemaphore::acquire`.
    //
    // Con la fuente vacía la tubería está desmontada (Qt la pasa a NULL) y el
    // cambio es inmediato. Así que se cambia al poner cada fuente, vaciando
    // antes si hace falta, y un aviso del sistema con algo cargado se deja
    // para el siguiente vídeo. Lo que ya suena lo mueve `salidaSonido` por
    // fuera de Qt, pidiéndoselo al servidor de sonido (ver salida.cpp).
    //
    // También en los que van en silencio, los de la galería: su sonido sale
    // igual, a volumen cero, y dejado en la salida vieja la mantiene
    // despierta (unos auriculares que no se apagan, un altavoz conectado).
    MediaDevices {
        id: dispositivos
        onAudioOutputsChanged: reproductor.seguirSalida()
    }

    /// El dispositivo de Qt que se llama como la salida del sistema, si no es
    /// ya el que se usa.
    function salidaNueva() {
        const nombre = salidaSonido.predeterminada
        if (nombre.length === 0 || String(salidaAudio.device.id) === nombre) return null
        const lista = dispositivos.audioOutputs
        for (let i = 0; i < lista.length; ++i)
            if (String(lista[i].id) === nombre) return lista[i]
        return null
    }

    /// Pone la fuente del reproductor, y antes la salida buena si ha cambiado.
    function ponerEfectiva(url) {
        const d = salidaNueva()
        if (d !== null) {
            efectiva = ""
            salidaAudio.device = d
        }
        efectiva = url
    }

    /// Un aviso del sistema: solo se atiende con la tubería vacía.
    function seguirSalida() {
        if (String(efectiva).length > 0) return
        const d = salidaNueva()
        if (d !== null) salidaAudio.device = d
    }

    Connections {
        target: salidaSonido
        function onPredeterminadaCambiada() { reproductor.seguirSalida() }
    }

    Connections {
        target: typeof nucleo !== "undefined" ? nucleo : null
        function onReleaseTrashMedia(ids) {
            if (!ids.length || ids.includes(reproductor.idCargado)) {
                reproduccion.stop()
                reproductor.efectiva = ""
                reproductor.fuenteCargada = ""
                reproductor.idCargado = ""
            }
            if (!ids.length || ids.includes(reproductor.idElemento)) {
                cambio.stop()
                reproductor.pendiente = false
            }
        }
    }

    MediaPlayer {
        id: reproduccion
        source: reproductor.efectiva
        playbackRate: reproductor.velocidad
        // El segundo intento, cuando el medio por fin está.
        //
        // Y no basta con recordar que había uno pendiente: cambiar de fuente
        // dispara dos cosas —el manejador del que la pone y la recarga del
        // medio— y el orden entre ellas no está dicho. Con el apunte de «tenía
        // uno pendiente» se lo gastaba el medio viejo y el nuevo se quedaba
        // parado para siempre: era lo que dejaba la malla sin mover un vídeo al
        // pasar el ratón, con la tubería montada y todo.
        //
        // En la malla no hay botón de pausa: si tiene sitio y tiene fuente,
        // tiene que correr, y eso se puede preguntar en cualquier momento. En
        // el visor y en el panel sí lo hay, así que ahí se respeta lo que se
        // haya pedido a mano y solo se arranca el que estaba esperando.
        onMediaStatusChanged: {
            // Con un cambio en camino, el medio que avisa es el viejo.
            if (cambio.running) return
            if (mediaStatus === MediaPlayer.LoadedMedia && reproductor.localRange)
                reproductor.restoreLocalRange()
            if (reproductor.online && (mediaStatus === MediaPlayer.LoadedMedia ||
                mediaStatus === MediaPlayer.BufferedMedia) && reproductor.applyStart()) return
            if (mediaStatus !== MediaPlayer.LoadedMedia
                    && mediaStatus !== MediaPlayer.BufferedMedia) return
            // Si ha cargado, un error de antes ya no es de este medio.
            reproductor.textoError = ""
            const debe = reproductor.enPantalla && !reproductor.picturePaused && ((reproductor.conMandos || reproductor.timelineEditor)
                         ? reproductor.pendiente
                         : String(reproductor.fuente).length > 0)
            reproductor.pendiente = false
            if (debe && playbackState !== MediaPlayer.PlayingState) play()
        }
        onSeekableChanged: if (reproduccion.seekable && reproductor.online && reproductor.resumeAt >= 0)
            Qt.callLater(reproductor.applyStart)
        loops: reproductor.bucle ? MediaPlayer.Infinite : 1
        audioOutput: AudioOutput {
            id: salidaAudio
            muted: reproductor.silencio
            volume: reproductor.ganancia(reproductor.volumen)
        }
        videoOutput: salidaVideo
    }

    // La carátula del sonido va debajo, y el vídeo encima. Mientras el primer
    // fotograma no llega, `VideoOutput` no pinta nada y se sigue viendo la
    // previsualización que el visor ya tenía puesta detrás.
    Image {
        anchors.fill: parent
        readonly property bool toca: reproductor.soloSonido && !reproductor.conMandos
        visible: toca
        source: toca ? reproductor.caratula : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
    }

    // Con mandos, el sonido se enseña como se trabaja con él: la onda en el
    // tiempo y el espectro en frecuencia, y se elige el momento con el ratón.
    Loader {
        id: sonidoVisto
        anchors.fill: parent
        anchors.bottomMargin: transporte.height
        // También en el panel, en pequeño: sin cabecera ni zoom, pero con la
        // onda, el espectro y el cabezal, que es lo que dice qué suena.
        active: reproductor.soloSonido && reproductor.conMandos
        source: "qrc:/qml/VisorSonido.qml"
        onLoaded: item.rep = reproductor
    }
    Binding {
        target: sonidoVisto.item
        property: "compacto"
        value: reproductor.compacto
        when: sonidoVisto.status === Loader.Ready
    }

    // Si ya se ve algún fotograma del vídeo cargado ahora. Hasta entonces,
    // debajo se ve la portada que pone quien enseña el reproductor; desde
    // entonces, un fondo liso. Sin él, las franjas que deja un vídeo que no
    // tiene la forma del hueco son transparentes, y por ellas asomaba lo de
    // debajo: en el panel, un vídeo apaisado con trozos de una portada
    // vertical arriba y abajo.
    property bool hayFotograma: false
    property int fotogramasAntes: 0
    Timer {
        interval: reproductor.online ? 16 : 40
        repeat: true
        running: reproductor.conMandos && !reproductor.soloSonido
                 && !reproductor.hayFotograma && reproductor.enPantalla
                 && (reproductor.streaming || String(reproductor.efectiva).length > 0)
        onTriggered: if (!cambio.running
                         && fotogramas.cuenta(salidaVideo.videoSink) > reproductor.fotogramasAntes)
                         reproductor.hayFotograma = true
    }
    Rectangle {
        anchors.fill: parent
        color: tema.fondo
        visible: reproductor.conMandos && !reproductor.soloSonido
                 && reproductor.hayFotograma && !cambio.running
    }

    // Recortado solo con zoom: sin él el vídeo cabe entero y recortar es
    // pagar por nada en cada celda de la malla.
    Item {
        anchors.fill: parent
        anchors.bottomMargin: reproductor.reservarMandos && transporte.visible ? transporte.height : 0
        clip: reproductor.zoom > 1
        // La capa va aquí y no en el `VideoOutput`: este es del tamaño del
        // hueco, y el vídeo de dentro ya lleva su zoom. En el vídeo, la capa
        // sería de su tamaño sin zoom y al acercarse se vería borrosa.
        layer.enabled: reproductor.corregirColor && !reproductor.soloSonido
        layer.format: ShaderEffectSource.RGBA16F
        layer.effect: ShaderEffect {
            property matrix4x4 correccion: reproductor.correccionColor
            fragmentShader: "qrc:/sombreadores/color.frag.qsb"
        }

        // Lo que gira: el vídeo con su zoom. Girado un cuarto, con las
        // medidas cambiadas, para que el vídeo ajuste al hueco de pie.
        Item {
            id: marcoVideo
            anchors.centerIn: parent
            width: reproductor.girado ? parent.height : parent.width
            height: reproductor.girado ? parent.width : parent.height
            rotation: reproductor.giro

            Item {
                id: cropWindow
                // sourceRect can change a frame before Qt updates contentRect.
                // Derive the fit from the source and viewport in the same update.
                readonly property rect content: {
                    const source = salidaVideo.sourceRect
                    const w = marcoVideo.width, h = marcoVideo.height
                    if (!(source.width>0 && source.height>0)) return Qt.rect(0,0,w,h)
                    const fit = Math.min(w/source.width,h/source.height)
                    const cw = source.width*fit, ch = source.height*fit
                    return Qt.rect((w-cw)/2,(h-ch)/2,cw,ch)
                }
                readonly property rect region: reproductor.cropArea
                readonly property real factor: content.width>0 && content.height>0 ?
                    Math.min(parent.width/(content.width*region.width),parent.height/(content.height*region.height)) : 1
                width: content.width*region.width*factor
                height: content.height*region.height*factor
                anchors.centerIn: parent
                clip: region.width<1 || region.height<1
                scale: reproductor.zoom
                anchors.horizontalCenterOffset: reproductor.despX
                anchors.verticalCenterOffset: reproductor.despY
                // Move the wrapper, not VideoOutput. Its geometry changes can
                // invalidate contentRect while the offset binding is evaluating.
                Item {
                    width: marcoVideo.width
                    height: marcoVideo.height
                    transformOrigin: Item.TopLeft
                    scale: cropWindow.factor
                    x: -(cropWindow.content.x+cropWindow.content.width*cropWindow.region.x)*scale
                    y: -(cropWindow.content.y+cropWindow.content.height*cropWindow.region.y)*scale
                    VideoOutput {
                        id: salidaVideo
                        anchors.fill: parent
                        visible: !reproductor.soloSonido && !cambio.running &&
                                 (!reproductor.cropKey || reproductor.cropApplied)
                        fillMode: VideoOutput.PreserveAspectFit
                        smooth: reproductor.escalaReal < 2
                    }
                }
            }
        }
    }

    // Cuánto está acercado, mientras lo está.
    Rectangle {
        anchors { left: parent.left; top: parent.top; margins: tema.margen }
        visible: reproductor.zoom > 1 && !reproductor.mandosOcultos
        width: textoZoom.implicitWidth + tema.hueco * 1.6
        height: textoZoom.implicitHeight + tema.hueco * 0.8
        radius: tema.radio
        color: tema.panel
        border.color: tema.borde
        border.width: 1
        opacity: 0.9
        z: 1
        Text {
            id: textoZoom
            anchors.centerIn: parent
            text: Math.round(reproductor.escalaReal * 100) + " %  ·  " + qsTr("Z vuelve")
            color: tema.texto
            font.pixelSize: tema.fuente * 0.9
            font.family: "monospace"
        }
    }

    MouseArea {
        id: ratonVideo
        anchors.fill: parent
        // Apagado en la malla: ahí el clic es de la celda, que elige y arrastra.
        // Un `MouseArea` encima que no hace nada tampoco deja pasar el ratón.
        // Con la onda delante, el clic es suyo: elige el momento, no pausa.
        enabled: reproductor.conMandos && !reproductor.soloSonido
        hoverEnabled: reproductor.conZoom
        cursorShape: reproductor.mandosOcultos ? Qt.BlankCursor
                     : reproductor.zoom > 1 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                     : Qt.ArrowCursor
        property real x0: 0
        property real y0: 0
        property real dx0: 0
        property real dy0: 0
        property bool movido: false
        onPressed: function (e) {
            x0 = e.x; y0 = e.y
            dx0 = reproductor.despX; dy0 = reproductor.despY
            movido = false
        }
        onPositionChanged: function (e) {
            const g = mapToItem(null, e.x, e.y)
            reproductor.actividad(g.x, g.y)
            if (!pressed || reproductor.zoom <= 1) return
            if (Math.abs(e.x - x0) + Math.abs(e.y - y0) > 4) movido = true
            // El arrastre, en el sentido del vídeo girado.
            const a = mapToItem(marcoVideo, x0, y0)
            const b = mapToItem(marcoVideo, e.x, e.y)
            reproductor.despX = dx0 + b.x - a.x
            reproductor.despY = dy0 + b.y - a.y
            reproductor.limitarZoom()
        }
        onClicked: if (!movido) reproductor.alternar()
        // Doble clic, pantalla completa, como en cualquier reproductor. El
        // primer clic del doble ya pausó: se deshace.
        onDoubleClicked: {
            reproductor.alternar()
            if (reproductor.conZoom) reproductor.pedirPantallaCompleta()
            else reproductor.dobleClic()
        }
        // En el panel la rueda es del panel, que se desplaza.
        onWheel: function (r) {
            if (!reproductor.conZoom) { r.accepted = false; return }
            const d = r.angleDelta.y !== 0 ? r.angleDelta.y : r.angleDelta.x
            const p = mapToItem(marcoVideo, r.x, r.y)
            reproductor.zoomA(reproductor.zoom * Math.pow(1.0015, d), p.x, p.y)
        }
    }

    // Un triángulo en medio cuando está parado. Es la única señal de que eso
    // que se ve quieto se puede poner en marcha.
    Text {
        anchors.centerIn: parent
        visible: reproductor.conMandos && !reproductor.editingClips && !reproductor.scrubbing && !reproductor.albumPicture && !reproductor.enMarcha && !reproductor.roto
                 && !reproductor.soloSonido && !reproductor.preparando && !reproductor.esperandoInicio
        text: "▶"
        color: tema.texto
        opacity: 0.75
        font.pixelSize: tema.fuente * 4
        style: Text.Outline
        styleColor: tema.fondo
    }

    Text {
        anchors.centerIn: parent
        width: parent.width * 0.7
        // Solo en el visor. En una celda de la malla, un vídeo que no se puede
        // reproducir no tiene que taparla con un rótulo: se calla y deja ver la
        // portada, que es lo que había antes de que se moviera nada.
        visible: reproductor.conMandos && reproductor.roto
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: reproductor.errorCopia.length > 0
              ? qsTr("no se pudo reproducir (%1), y tampoco convertirlo: %2")
                    .arg(reproductor.textoError).arg(reproductor.errorCopia)
              : qsTr("no se pudo reproducir: %1").arg(reproductor.textoError)
        color: tema.textoTenue
        font.pixelSize: tema.fuente
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.63
        spacing: tema.hueco
        visible: reproductor.online && reproductor.roto
        Boton {
            texto: "登录 B 站"
            visible: reproductor.online && !reproductor.douyin && !reproductor.compacto && !biliModule.loggedIn
            onPulsado: biliModule.login()
        }
        Boton {
            texto: "重试"
            onPulsado: { reproductor.soltarOnline(); reproductor.iniciarOnline() }
        }
        Boton {
            texto: "打开原网页"
            onPulsado: Qt.openUrlExternally(reproductor.fuente)
        }
    }

    // Mientras se prepara la copia reproducible se dice qué pasa y por qué:
    // si no, un vídeo que no arranca durante un minuto parece colgado.
    Rectangle {
        anchors.centerIn: parent
        visible: reproductor.conMandos && (reproductor.preparando || reproductor.esperandoInicio)
        width: Math.min(parent.width * 0.8, aviso.implicitWidth + tema.margen * 2)
        height: aviso.implicitHeight + tema.margen
        radius: tema.radio
        color: tema.panel
        opacity: 0.95

        Text {
            id: aviso
            anchors.centerIn: parent
            width: Math.min(implicitWidth, reproductor.width * 0.8 - tema.margen * 2)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: reproductor.online ? (reproductor.streaming ? "正在缓冲视频…" : reproductor.douyin ? "正在连接抖音…" : "正在连接 B 站…") : qsTr("este vídeo usa un formato que el reproductor no abre:\n"
                       + "preparando una copia para verlo (solo la primera vez)…")
            color: tema.texto
            font.pixelSize: tema.fuente
        }
    }

    /// De la barra a lo que se le pide a la salida. `AudioOutput.volume` es
    /// ganancia en línea recta, y el oído oye en decibelios: con la barra a
    /// pelo, de la mitad hacia arriba casi no cambiaba nada y todo el cambio
    /// se apelotonaba en el primer cuarto. Así cada tramo igual de barra es
    /// el mismo salto en decibelios: 50 dB de punta a punta, y el último
    /// pellizco baja en línea recta hasta el silencio, que en decibelios no
    /// se alcanza nunca.
    readonly property real rangoDb: 50
    readonly property real codoSilencio: 0.05
    function ganancia(v) {
        if (v >= 1) return 1
        if (v <= 0) return 0
        const db = (Math.max(v, codoSilencio) - 1) * rangoDb
        const g = Math.pow(10, db / 20)
        return v < codoSilencio ? g * v / codoSilencio : g
    }

    // Sampling only belongs to the full player, never to grid previews.
    property var cropper: null

    property bool cropMenu: false
    property bool drawing: false
    property rect selection: Qt.rect(0,0,1,1)
    readonly property rect fullFrame: Qt.rect(0,0,1,1)
    // Restore before the first rendered frame. The frame counter only gates sampling.
    readonly property string cropKey: Qt.platform.os==="windows" && conZoom && enPantalla &&
        !albumPicture && idElemento.length ? idElemento+"#"+albumIndex : ""
    readonly property real cropAspect: cropKey && !cambio.running && !preparando &&
        salidaVideo.sourceRect.width>0 && salidaVideo.sourceRect.height>0 ?
        salidaVideo.sourceRect.width/salidaVideo.sourceRect.height : 0
    property string appliedKey: ""
    property real appliedAspect: 0
    readonly property bool cropApplied: !!cropper && appliedKey===cropKey && appliedAspect===cropAspect && cropAspect>0
    readonly property bool cropReady: cropApplied && hayFotograma && !roto &&
        cropWindow.content.height>0 && cropWindow.content.width>0
    readonly property rect cropArea: cropApplied && !drawing ? cropper.area : fullFrame
    function syncCrop() {
        if (appliedKey===cropKey && appliedAspect===cropAspect) return
        drawing=false
        cropMenu=false
        if (cropKey && !cropper) cropper=cropFactory.create(reproductor)
        if (cropper) cropper.open(cropKey,cropAspect)
        appliedKey=cropKey
        appliedAspect=cropAspect

    }
    onCropKeyChanged: syncCrop()
    onCropAspectChanged: syncCrop()
    Timer {
        interval: 350
        repeat: true
        running: reproductor.cropReady && !!reproductor.cropper && !reproductor.drawing &&
                 (reproductor.cropper.mode==="auto" || reproductor.cropper.mode==="force")
        onTriggered: reproductor.cropper.sample(salidaVideo.videoSink)
    }
    function setCrop(mode) {
        quitarZoom()
        cropMenu=false
        if (mode==="manual" && !drawing) {
            selection=cropArea
            drawing=true
            return
        }
        cropper.choose(mode,mode==="manual"?selection:fullFrame)
        drawing=false
    }
    Item {
        visible: reproductor.drawing && reproductor.cropReady
        z: 7
        width: marcoVideo.width
        height: marcoVideo.height
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -(reproductor.reservarMandos && transporte.visible ? transporte.height/2 : 0)
        rotation: reproductor.giro
        MouseArea { anchors.fill: parent }
        MouseArea {
            id: drawArea
            x: salidaVideo.contentRect.x
            y: salidaVideo.contentRect.y
            width: salidaVideo.contentRect.width
            height: salidaVideo.contentRect.height
            cursorShape: Qt.CrossCursor
            property point start
            onPressed: e=>start=Qt.point(e.x/width,e.y/height)
            onPositionChanged: e=>{
                if (!pressed) return
                const x1=Math.max(0,Math.min(1,e.x/width)),y1=Math.max(0,Math.min(1,e.y/height))
                reproductor.selection=Qt.rect(Math.min(start.x,x1),Math.min(start.y,y1),
                                             Math.abs(x1-start.x),Math.abs(y1-start.y))
            }
            Rectangle {
                x: reproductor.selection.x*parent.width
                y: reproductor.selection.y*parent.height
                width: reproductor.selection.width*parent.width
                height: reproductor.selection.height*parent.height
                color: "transparent"
                border.color: tema.seleccion
                border.width: 2
            }
        }
    }
    Rectangle {
        z: 8
        visible: reproductor.cropReady && !!reproductor.cropper &&
                 (!reproductor.mandosOcultos || reproductor.drawing || reproductor.cropMenu)
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: tema.hueco
        anchors.bottomMargin: transporte.height+tema.hueco
        width: cropOptions.width+tema.hueco
        height: cropOptions.height+tema.hueco
        radius: tema.radio
        color: tema.panel
        Column {
            id: cropOptions
            anchors.centerIn: parent
            spacing: tema.hueco/2
            Repeater {
                model: reproductor.cropMenu ? ["自动识别黑边","原始画面","强制去黑边","手动框选","重新识别"] : []
                delegate: Boton {
                    required property int index
                    centrado: false
                    required property string modelData
                    property string option: ["auto","original","force","manual","auto"][index]
                    texto: modelData
                    activo: index<4 && !!reproductor.cropper && reproductor.cropper.mode===option
                    onPulsado: reproductor.setCrop(option)
                }
            }
            Boton {
                centrado: false
                visible: !reproductor.drawing
                texto: !reproductor.cropper ? "裁切" : !reproductor.cropper.saved ? "裁切未保存" :
                       ({"original":"原始画面","manual":"手动裁切","auto":"自动裁切","force":"强制裁切"})[reproductor.cropper.mode]+" ▾"
                activo: reproductor.cropArea.width<1 || reproductor.cropArea.height<1
                onPulsado: reproductor.cropMenu=!reproductor.cropMenu
            }
            Row {
                visible: reproductor.drawing
                spacing: tema.hueco
                Boton { texto: "取消"; onPulsado: reproductor.drawing=false }
                Boton {
                    texto: "应用框选"
                    enabled: reproductor.selection.width>=.05 && reproductor.selection.height>=.05
                    onPulsado: reproductor.setCrop("manual")
                }
            }
        }
    }

    Transporte {
        id: transporte
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        rep: reproductor
        compacto: reproductor.compacto
        escondido: reproductor.mandosOcultos && !reproductor.editingClips
        visible: reproductor.conMandos && !reproductor.roto && !reproductor.albumPicture
    }
    Rectangle {
        visible: reproductor.douyin && (reproductor.albumCount>1 || (reproductor.albumPicture && reproductor.albumMusic && !reproductor.compacto))
                 && !reproductor.mandosOcultos && !reproductor.roto
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: tema.hueco + (transporte.visible ? transporte.height : 0)
        z: 5
        width: albumRow.width + 2*tema.hueco
        height: albumRow.height + tema.hueco
        radius: tema.radio
        color: tema.panel
        Row {
            id: albumRow
            anchors.centerIn: parent
            spacing: tema.hueco
            Boton { texto: "‹"; visible: albumCount>1; enabled: albumIndex>0 && !preparando; onPulsado: reproductor.flipPage(-1) }
            Text {
                visible: albumCount>1
                anchors.verticalCenter: parent.verticalCenter
                color: tema.texto
                text: (albumIndex+1)+" / "+albumCount
                font.pixelSize: tema.fuente
            }
            Boton { texto: "›"; visible: albumCount>1; enabled: albumIndex+1<albumCount && !preparando; onPulsado: reproductor.flipPage(1) }
            Boton {
                visible: reproductor.albumPicture && reproductor.albumMusic && !reproductor.compacto
                texto: reproductor.silencio || reproductor.volumen<=0 ? "开启配乐" : "静音"
                onPulsado: {
                    if (reproductor.volumen<=0) {
                        reproductor.volumen=0.7
                        reproductor.silencio=false
                    } else reproductor.silencio=!reproductor.silencio
                    if (!reproductor.silencio) reproductor.startAlbumMusic()
                }
            }
        }
    }
}
