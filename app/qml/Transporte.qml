// Los mandos de vídeo y sonido: la barra y la fila de botones.
//
// No importa QtMultimedia: manda a través de `rep`, el reproductor, que es el
// que sabe de tuberías. Así este archivo se puede revisar con qmllint sin el
// módulo de multimedia, y el reproductor sigue siendo el único sitio donde un
// import que falta puede romper algo.
//
// Todo con rectángulos, texto y `MouseArea`, sin `Controls`: el estilo sale
// entero del tema, como en el resto de la aplicación.
import QtQuick
import "textos.js" as Textos

Rectangle {
    id: transporte
    /// El reproductor (`Reproductor.qml`).
    property var rep: null
    /// Solo parar, tiempo y barra: para el panel de la derecha.
    property bool compacto: false
    /// Fuera de la vista: el vídeo corre y el ratón lleva un rato quieto.
    property bool escondido: false

    /// El ratón está encima de los mandos.
    readonly property bool encima: raton.containsMouse || barraRaton.containsMouse
    readonly property bool hayRep: rep !== null && rep !== undefined
    readonly property real dur: hayRep ? rep.duracion : 0
    readonly property real pos: !hayRep ? 0 : rep.previewMs >= 0 ? rep.previewMs : rep.posicion
    function stamp(ms) {
        const t = Math.round(Math.max(0, ms))
        return Math.floor(t/60000) + ":" + String(Math.floor(t/1000)%60).padStart(2,"0") +
               "." + String(t%1000).padStart(3,"0")
    }
    readonly property bool esVideo: hayRep && !rep.soloSonido
    readonly property real fila: Math.round(tema.fuente * 2.2)

    readonly property bool editing: hayRep && rep.canTrim && rep.editingClips && !compacto
    readonly property bool splitRows: !compacto && hayRep && rep.canTrim &&
                                      izquierda.width + derecha.width + tema.hueco * 3 > width
    height: barra.height + fila + tema.hueco * 1.5 + editor.height + (splitRows ? fila + tema.hueco / 2 : 0)
    color: tema.panel
    opacity: editing || (hayRep && rep.scrubbing) ? 0.98 : escondido ? 0
             : raton.containsMouse || barraRaton.containsMouse || !(hayRep && rep.enMarcha)
             ? 0.96 : 0.55
    enabled: opacity > 0
    Behavior on opacity { NumberAnimation { duration: tema.aparicionS * 1000 } }

    MouseArea {
        id: raton
        anchors.fill: parent
        hoverEnabled: true
        // Se traga el clic: aquí abajo se maneja, no se pausa.
        acceptedButtons: Qt.LeftButton | Qt.RightButton
    }

    /// El volumen: arrastrar, clic en un punto, o la rueda encima. Mueve la
    /// barra, y el reproductor la pasa a decibelios (`Reproductor.ganancia`):
    /// cada paso de rueda es el mismo salto de oído arriba que abajo.
    component BarraVolumen: Item {
        id: volumen
        anchors.verticalCenter: parent.verticalCenter
        height: transporte.fila
        readonly property real v: transporte.hayRep && !transporte.rep.silencio ? transporte.rep.volumen : 0
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: barra.grosor
            radius: height / 2
            color: tema.marcador
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width * volumen.v
            height: barra.grosor
            radius: height / 2
            color: tema.textoTenue
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            function poner(x) {
                transporte.rep.silencio = false
                transporte.rep.volumen = Math.max(0, Math.min(1, x / volumen.width))
            }
            onPressed: function (e) { poner(e.x) }
            onPositionChanged: function (e) { if (pressed) poner(e.x) }
            onWheel: function (r) {
                transporte.rep.silencio = false
                transporte.rep.volumen = Math.max(0, Math.min(1,
                    transporte.rep.volumen + (r.angleDelta.y > 0 ? 0.05 : -0.05)))
            }
        }
    }

    Column {
        id: editor
        visible: transporte.editing
        x: tema.hueco
        width: parent.width - 2 * x
        height: visible ? implicitHeight : 0
        spacing: tema.hueco / 2
        topPadding: tema.hueco
        Flow {
            width: parent.width
            spacing: tema.hueco / 2
            Boton {
                centrado: false
                texto: "设起点" + (activo ? "  " + transporte.stamp(rep.puntoA) : "")
                activo: transporte.editing && rep.puntoA >= 0
                pista: "从当前画面开始 (I)"
                onPulsado: rep.marcar("a")
            }
            Boton {
                centrado: false
                texto: "设终点" + (activo ? "  " + transporte.stamp(rep.puntoB) : "")
                activo: transporte.editing && rep.puntoB >= 0
                pista: "在当前画面结束 (O)"
                onPulsado: rep.marcar("b")
            }
            Boton {
                centrado: false
                texto: transporte.editing && rep.editIndex >= 0 ? "保存修改" : "添加片段"
                principal: true
                enabled: transporte.editing && (rep.puntoA >= 0 || rep.puntoB >= 0)
                opacity: enabled ? 1 : 0.45
                onPulsado: rep.addClip()
            }
            Boton {
                centrado: false
                texto: "清除标记"
                onPulsado: rep.quitarTramo()
            }
            Boton {
                centrado: false
                texto: "恢复原片"
                visible: transporte.editing && rep.clips.length > 0
                onPulsado: rep.commitClips([])
            }
            Boton {
                centrado: false
                texto: "完成"
                activo: true
                onPulsado: rep.finishClips()
            }
        }
        Text {
            width: parent.width
            color: transporte.editing && rep.clipError ? tema.seleccion : tema.textoTenue
            font.pixelSize: tema.fuente * 0.9
            text: !transporte.editing ? "" : rep.clipError ||
                  (rep.puntoA >= 0 || rep.puntoB >= 0
                   ? "拖动左右手柄调整范围，逐帧按钮微调选中端点。请先保存，再点完成。"
                   :  "拖动左右手柄选段，点击已保存片段可修改。已保存 " + rep.clips.length + " 段，完成后按时间顺序播放。")
            wrapMode: Text.Wrap
        }
        ListView {
            visible: count > 0
            width: parent.width
            height: transporte.fila
            orientation: ListView.Horizontal
            clip: true
            spacing: tema.hueco
            model: transporte.editing ? transporte.rep.clips : []
            WheelHandler {
                onWheel: event => {
                    const list = parent
                    list.contentX = Math.max(0, Math.min(list.contentWidth - list.width,
                        list.contentX - (event.angleDelta.y || event.angleDelta.x)))
                }
            }
            delegate: Row {
                required property var modelData
                required property int index
                Boton {
                    texto: (index + 1) + "   " + Textos.tiempoFino(modelData.start / 1000) +
                           " – " + (modelData.end < 0 ? "片尾" : Textos.tiempoFino(modelData.end / 1000))
                    activo: transporte.editing && transporte.rep.editIndex === index
                    pista: "定位并编辑片段"
                    onPulsado: transporte.rep.chooseClip(index)
                }
                Boton {
                    texto: "×"
                    pista: "删除第 " + (index + 1) + " 段"
                    onPulsado: {
                        const next = transporte.rep.clips.slice()
                        next.splice(index, 1)
                        transporte.rep.commitClips(next)
                    }
                }
            }
        }
    }

    Item {
        id: barra
        anchors { left: parent.left; right: parent.right; top: parent.top }
        anchors.leftMargin: tema.hueco
        anchors.rightMargin: tema.hueco
        anchors.topMargin: tema.hueco / 2 + editor.height
        height: Math.round(tema.fuente * 1.6)

        readonly property real avance: transporte.dur > 0 ? transporte.pos / transporte.dur : 0
        readonly property real grosor: Math.max(3, Math.round(tema.fuente * 0.28))

        Rectangle {
            id: carril
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: !transporte.editing && barraRaton.containsMouse ? barra.grosor * 1.8 : barra.grosor
            radius: height / 2
            color: tema.marcador
            Behavior on height { NumberAnimation { duration: 90 } }
        }
        Repeater {
            model: transporte.hayRep && transporte.rep.canTrim && transporte.dur > 0 ? transporte.rep.clips : []
            delegate: Rectangle {
                required property var modelData
                required property int index
                visible: !transporte.editing || index !== transporte.rep.editIndex
                x: barra.width * modelData.start / Math.max(1, transporte.dur)
                width: Math.max(0, barra.width * Math.min(1, modelData.end < 0 ? 1 : modelData.end / Math.max(1, transporte.dur)) - x)
                anchors.verticalCenter: parent.verticalCenter
                height: carril.height + barra.grosor * 2
                radius: tema.radio / 2
                color: tema.seleccion
                opacity: 0.6
            }
        }
        Rectangle {
            visible: transporte.hayRep && transporte.dur > 0 && (transporte.rep.puntoA >= 0 || transporte.rep.puntoB >= 0)
            x: transporte.hayRep ? barra.width * Math.max(0,transporte.rep.puntoA) / Math.max(1, transporte.dur) : 0
            width: transporte.editing ? Math.max(0, (transporte.rep.puntoB < 0 ? barra.width : barra.width * transporte.rep.puntoB / Math.max(1,transporte.dur)) - x)
                   : transporte.hayRep && transporte.rep.puntoB > transporte.rep.puntoA
                   ? barra.width * (transporte.rep.puntoB - transporte.rep.puntoA) / Math.max(1, transporte.dur)
                   : Math.max(2, barra.grosor / 2)
            anchors.verticalCenter: parent.verticalCenter
            height: carril.height + barra.grosor * 2
            radius: tema.radio / 2
            color: tema.seleccion
            opacity: 0.3
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width * barra.avance
            height: carril.height
            radius: height / 2
            color: tema.seleccion
        }
        Rectangle {
            x: parent.width * barra.avance - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: tema.fuente * 0.9
            height: width
            radius: width / 2
            color: tema.texto
            border.color: tema.seleccion
            border.width: 2
            visible: transporte.hayRep && transporte.rep.sePuedeSaltar
        }

        MouseArea {
            id: barraRaton
            objectName: "seekStrip"
            preventStealing: true
            enabled: transporte.hayRep && transporte.rep.sePuedeSaltar && transporte.dur > 0
            anchors.fill: parent
            anchors.topMargin: -tema.hueco / 2
            anchors.bottomMargin: -tema.hueco / 2
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            // Atado a `mouseX` y no apuntado al moverse: al entrar sin
            // moverse, la vista previa salía en el principio y con 0:00.
            readonly property real sobre: Math.max(0, Math.min(1, mouseX / barra.width))
            // Arrastrar es buscar: el vídeo sigue al ratón punto a punto, y
            // soltar deja la reproducción como estaba.
            //
            // En pausa mientras se arrastra. Saltar con el vídeo corriendo
            // obliga a vaciar la tubería y volver a ponerla en marcha en cada
            // salto, y el visor iba a tirones donde el editor —que salta con
            // el vídeo parado— iba fino. Al soltar sigue si estaba siguiendo.
            property bool seguia: false
            function llevar(x) {
                if (transporte.hayRep && transporte.dur > 0)
                    transporte.rep.previewAt(Math.max(0, Math.min(1, x / barra.width)) * transporte.dur)
            }
            onPressed: function (e) {
                seguia = transporte.hayRep && transporte.rep.enMarcha
                transporte.rep.startPreview("")
                llevar(e.x)
            }
            onPositionChanged: function (e) { if (pressed) llevar(e.x) }
            function finish() {
                if (!transporte.hayRep || !transporte.rep.scrubbing) return
                transporte.rep.endPreview()
                if (seguia && !transporte.editing && !transporte.rep.enMarcha) transporte.rep.alternar()
            }
            onReleased: e => { llevar(e.x); finish() }
            onCanceled: finish()
        }

        Repeater {
            model: transporte.editing && barraRaton.enabled ? ["a","b"] : []
            delegate: MouseArea {
                id: handle
                required property string modelData
                readonly property bool start: modelData === "a"
                readonly property real ms: start ? Math.max(0, transporte.rep.puntoA)
                    : transporte.rep.puntoB < 0 ? transporte.dur : transporte.rep.puntoB
                readonly property real edgeX: barra.width * ms / Math.max(1, transporte.dur)
                objectName: start ? "trimLeft" : "trimRight"
                width: Math.max(14,tema.fuente * 1.2)
                height: barra.height
                x: edgeX - (start ? width * 0.8 : width * 0.2)
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeHorCursor
                property real grab: 0
                onPressed: e => {
                    grab = mapToItem(barra,e.x,e.y).x - edgeX
                    transporte.rep.startPreview(modelData)
                    transporte.rep.previewAt(ms)
                }
                function moveEdge(e) {
                    const px = mapToItem(barra,e.x,e.y).x - grab
                    transporte.rep.previewAt(px * transporte.dur / barra.width)
                }
                onPositionChanged: e => { if (pressed) moveEdge(e) }
                onReleased: e => { moveEdge(e); transporte.rep.endPreview() }
                onCanceled: if (transporte.hayRep) transporte.rep.endPreview()
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width * 0.68
                    height: parent.height
                    radius: 3
                    color: handle.containsMouse || transporte.rep.activeEdge === handle.modelData ? tema.texto : tema.seleccion
                    Rectangle {
                        anchors.centerIn: parent
                        width: 2
                        height: parent.height * 0.55
                        color: tema.panel
                    }
                }
            }
        }

        // La vista previa: el tiempo exacto, y en un vídeo el fotograma de la
        // tira más cercano. Recortar de la tira no decodifica nada mientras
        // el ratón se mueve: la imagen entera ya está cargada.
        Rectangle {
            id: previa
            visible: !transporte.editing && barraRaton.containsMouse && transporte.dur > 0
            readonly property var t: transporte.hayRep ? transporte.rep.tira : ({})
            readonly property bool conFoto: transporte.esVideo && t.ok === true && tiraImagen.status === Image.Ready
            readonly property real fotoAncho: conFoto ? tiraImagen.sourceSize.width / t.columnas : 0
            readonly property real fotoAlto: conFoto ? tiraImagen.sourceSize.height / t.filas : 0
            readonly property real segundos: barraRaton.sobre * transporte.dur / 1000
            readonly property int indice: conFoto ? Math.min(t.n - 1, Math.floor(segundos / t.cadaS)) : 0

            width: Math.max(hora.implicitWidth + tema.hueco * 2, conFoto ? fotoAncho + 4 : 0)
            height: (conFoto ? fotoAlto + 4 : 0) + hora.implicitHeight + tema.hueco / 2
            x: Math.max(0, Math.min(barra.width - width, barraRaton.sobre * barra.width - width / 2))
            y: -height - tema.hueco / 2
            radius: tema.radio
            color: tema.fondo
            border.color: tema.borde

            Item {
                x: 2; y: 2
                width: previa.fotoAncho
                height: previa.fotoAlto
                clip: true
                visible: previa.conFoto
                Image {
                    id: tiraImagen
                    source: previa.t.ok === true ? derivados.url(previa.t.ruta) : ""
                    asynchronous: true
                    cache: true
                    x: -(previa.indice % Math.max(1, previa.t.columnas || 1)) * previa.fotoAncho
                    y: -Math.floor(previa.indice / Math.max(1, previa.t.columnas || 1)) * previa.fotoAlto
                }
            }
            Text {
                id: hora
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: tema.hueco / 4
                text: Textos.tiempoFino(previa.segundos)
                color: tema.texto
                font.pixelSize: tema.fuente * 0.9
            }
        }
    }

    // ------------------------------------------------------------- los botones
    Item {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        anchors.leftMargin: tema.hueco
        anchors.rightMargin: tema.hueco
        anchors.bottomMargin: tema.hueco / 2
        height: transporte.fila

        Row {
            id: izquierda
            anchors.verticalCenterOffset: transporte.splitRows ? -transporte.fila - tema.hueco / 2 : 0
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: tema.hueco / 2

            Boton {
                texto: "−10 s"
                pista: qsTr("10 segundos atrás (Mayús+←)")
                visible: !transporte.compacto
                onPulsado: transporte.rep.saltar(-10)
            }
            Boton {
                visible: !transporte.compacto
                // Un fotograma atrás. En el sonido no hay fotogramas: una décima.
                texto: transporte.esVideo ? "上一帧" : "‹ " + Textos.decimal(0.1) + " s"
                pista: transporte.esVideo ? qsTr("un fotograma atrás (,)") : qsTr("una décima atrás (,)")
                onPulsado: transporte.esVideo ? transporte.rep.paso(-1) : transporte.rep.irA(transporte.pos - 100)
            }
            Boton {
                texto: transporte.hayRep && transporte.rep.enMarcha ? "❚❚" : "▶"
                principal: true
                pista: transporte.hayRep && transporte.rep.enMarcha ? qsTr("pausa (Espacio)")
                                                                    : qsTr("reproducir (Espacio)")
                onPulsado: transporte.rep.alternar()
            }
            Boton {
                visible: !transporte.compacto
                texto: transporte.esVideo ? "下一帧" : Textos.decimal(0.1) + " s ›"
                pista: transporte.esVideo ? qsTr("un fotograma adelante (.)") : qsTr("una décima adelante (.)")
                onPulsado: transporte.esVideo ? transporte.rep.paso(1) : transporte.rep.irA(transporte.pos + 100)
            }
            Boton {
                visible: !transporte.compacto
                texto: "+10 s"
                pista: qsTr("10 segundos adelante (Mayús+→)")
                onPulsado: transporte.rep.saltar(10)
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: tema.hueco / 2
                text: transporte.editing ? transporte.stamp(transporte.pos) + " / " + transporte.stamp(transporte.dur)
                     : Textos.tiempoFino(transporte.pos / 1000) + "  /  " + Textos.tiempoFino(transporte.dur / 1000)
                color: tema.textoTenue
                font.pixelSize: tema.fuente * 0.95
                font.family: "monospace"
            }
            // En el panel, el sonido sí: es lo que más se cambia ahí, y el
            // resto de la fila no cabe.
            Boton {
                visible: transporte.compacto && transporte.esVideo
                discreto: true
                texto: transporte.hayRep && transporte.rep.silencio ? "🔇" : "🔊"
                pista: transporte.hayRep && transporte.rep.silencio ? qsTr("con sonido") : qsTr("silencio")
                onPulsado: transporte.rep.silencio = !transporte.rep.silencio
            }
            BarraVolumen {
                visible: transporte.compacto && transporte.esVideo
                width: tema.fuente * 4.5
            }
        }

        Row {
            id: derecha
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: tema.hueco / 2
            visible: !transporte.compacto

            // La velocidad: clic sube un escalón, clic derecho o rueda abajo
            // lo baja. Es un número que se lee, no un menú que se abre.
            Boton {
                id: botonVelocidad
                readonly property real v: transporte.hayRep ? transporte.rep.velocidad : 1
                texto: Textos.decimal(v) + "×"
                activo: v !== 1
                pista: qsTr("velocidad: clic sube, clic derecho baja, rueda ([ y ])")
                onPulsado: transporte.rep.cambiarVelocidad(1)
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton | Qt.MiddleButton
                    onClicked: function (e) {
                        if (e.button === Qt.MiddleButton) transporte.rep.velocidad = 1
                        else transporte.rep.cambiarVelocidad(-1)
                    }
                    onWheel: function (r) { transporte.rep.cambiarVelocidad(r.angleDelta.y > 0 ? 1 : -1) }
                }
            }

            Item { width: tema.hueco / 2; height: 1 }

            Boton {
                visible: transporte.hayRep && transporte.rep.canTrim
                texto: !visible || !transporte.rep.clips.length ? "裁剪" : "裁剪 · " + transporte.rep.clips.length
                activo: transporte.editing || (visible && transporte.rep.savedClip)
                pista: "保留一个或多个视频片段"
                enabled: transporte.dur > 0 && transporte.rep.sePuedeSaltar
                onPulsado: {
                    if (transporte.editing) transporte.rep.finishClips()
                    else transporte.rep.editingClips = true
                }
            }
            Boton {
                visible: transporte.hayRep && !transporte.rep.canTrim
                texto: "A"
                pista: qsTr("principio del tramo que se repite (I)")
                activo: transporte.hayRep && transporte.rep.puntoA >= 0
                onPulsado: transporte.rep.marcar("a")
            }
            Boton {
                visible: transporte.hayRep && !transporte.rep.canTrim
                texto: "B"
                pista: qsTr("final del tramo que se repite (O)")
                activo: transporte.hayRep && transporte.rep.puntoB >= 0
                onPulsado: transporte.rep.marcar("b")
            }
            Boton {
                texto: "×"
                pista: qsTr("quitar el tramo (X)")
                visible: transporte.hayRep && !transporte.rep.canTrim && (transporte.rep.puntoA >= 0 || transporte.rep.puntoB >= 0)
                onPulsado: transporte.rep.quitarTramo()
            }
            Boton {
                texto: qsTr("bucle")
                pista: qsTr("volver a empezar al terminar (L)")
                activo: transporte.hayRep && transporte.rep.bucle
                onPulsado: transporte.rep.bucle = !transporte.rep.bucle
            }

            Item { width: tema.hueco / 2; height: 1 }

            Boton {
                texto: transporte.hayRep && (transporte.rep.silencio || transporte.rep.volumen === 0)
                       ? "🔇" : "🔊"
                pista: transporte.hayRep && transporte.rep.silencio ? qsTr("con sonido (M)") : qsTr("silencio (M)")
                onPulsado: transporte.rep.silencio = !transporte.rep.silencio
            }
            BarraVolumen { width: tema.fuente * 6 }

            Item { width: tema.hueco / 2; height: 1 }

            BotonIcono {
                visible: transporte.esVideo
                icono: "girarIzq"
                pista: qsTr("girar a la izquierda (Mayús+R)")
                onPulsado: transporte.rep.girar(-1)
            }
            BotonIcono {
                visible: transporte.esVideo
                icono: "girarDer"
                pista: qsTr("girar a la derecha (R)")
                onPulsado: transporte.rep.girar(1)
            }
            Boton {
                icono: "pantalla"
                activo: transporte.hayRep && transporte.rep.enPantallaCompleta
                pista: transporte.hayRep && transporte.rep.enPantallaCompleta
                       ? qsTr("salir de pantalla completa (F o Esc)")
                       : qsTr("pantalla completa (F o doble clic)")
                onPulsado: transporte.rep.pedirPantallaCompleta()
            }
        }
    }
}
