// La barra lateral: la biblioteca, las vistas fijas, las carpetas dinámicas
// y el árbol de carpetas, con el peso de la biblioteca al pie.
//
// Una carpeta aquí es una etiqueta con jerarquía, no un sitio donde vive el
// archivo: un elemento puede estar en varias. Pero arrastrar de una carpeta a
// otra **mueve**, porque eso es lo que quiere decir quien arrastra.
//
// De arriba abajo:
//
//   * el nombre de la biblioteca, que es también la puerta a las demás. Vive
//     aquí y no en la barra de arriba porque la barra de arriba es de lo que se
//     mira, y esto es de dónde se mira.
//   * las vistas fijas: «Todo», «Sin etiquetar», «Recientes» y la papelera.
//     Son búsquedas escritas en el buscador como cualquier otra —el buscador
//     sigue siendo lo único que decide qué se ve—, pero con sitio fijo porque
//     son las cuatro que se usan todos los días. No parecen carpetas a
//     propósito: no se renombran ni se arrastran.
//
//     Solo «Todo» abandona explícitamente el árbol.
//   * las carpetas dinámicas, que son filtros guardados con nombre: lo que
//     hay dentro se calcula al abrirlas.
//   * el árbol. Cada carpeta lleva su punto de color, que se elige en su menú.
//     Crear es el «+» de la cabecera, el «+» que asoma al pasar por una
//     carpeta (la crea dentro) o Ctrl+Mayús+N, y se escribe en una fila que
//     sale donde va a quedar (ver `FilaNueva.qml`).
//   * el pie: cuánto hay y cuánto pesa, con el reparto por tipo en una raya.
//
// El hueco de debajo del árbol no es decoración: soltar ahí es la única manera
// de sacar algo de una carpeta sin meterlo en otra, y de devolver una carpeta a
// la raíz.

import QtQuick
import "consulta.js" as Consulta
import "textos.js" as Textos

Rectangle {
    id: lateral
    /// Para que el tutorial pueda señalarlo.
    readonly property Item botonDeAjustes: botonAjustes
    // El relleno lo pone el cristal de debajo (Ventana.qml).
    color: "transparent"

    Rectangle {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: 1
        color: tema.borde
        z: 3
        // Flotando, el panel ya tiene su filo; la raya sobra.
        visible: tema.aire === 0
    }

    // ------------------------------------------------ renombrar la biblioteca
    /// El nombre de arriba se está escribiendo (desde el menú de la biblioteca).
    property bool renombrando: false

    function renombrarBiblioteca() {
        campoNombre.text = nucleo.nombre
        renombrando = true
        campoNombre.forceActiveFocus()
        campoNombre.selectAll()
    }

    // ------------------------------------------------------ crear carpetas
    /// Si se está escribiendo el nombre de una carpeta nueva, y de quién
    /// colgará ("" es la raíz).
    property bool creando: false
    property string creandoDentro: ""

    property string editGroup: ""
    property string referenceGroup: "index"
    function nuevaCarpeta(padre, indice) {
        lateral.forceActiveFocus()
        const folder = nucleo.carpetas.find(c => c.id === padre)
        editGroup = folder ? folder.source : indice ? referenceGroup : "local"
        if (editGroup === "index" || editGroup === "project") {
            referenceGroup = editGroup
            ajustes.verIndice = true
        }
        else source = editGroup
        if (folder && estaPlegada(folder)) alternarCarpeta(folder)
        creandoDentro = padre
        creando = true
        Qt.callLater(() => (editGroup === referenceGroup ? indices : sources).startEditing())
    }
    // 只折叠显示，不改变素材库中的文件夹层级或当前选择。
    property var carpetasPlegadas: ({})
    readonly property var padresConHijos: {
        const padres = ({})
        for (const carpeta of nucleo.carpetas)
            if (carpeta.padre) padres[carpeta.padre] = true
        return padres
    }
    readonly property var carpetasVisibles: {
        const visibles = []
        const ocultas = ({})
        for (const carpeta of nucleo.carpetas) {
            if (ocultas[carpeta.padre]) {
                ocultas[carpeta.id] = true
                continue
            }
            visibles.push(carpeta)
            if (estaPlegada(carpeta)) ocultas[carpeta.id] = true
            else if (padresConHijos[carpeta.id] && carpeta.propios > 0)
                visibles.push({id: carpeta.id, source: carpeta.source, direct: true,
                               nivel: carpeta.nivel + 1, cuenta: carpeta.propios,
                               nombre: "本层素材", padre: carpeta.id})
        }
        return visibles
    }
    property string focusFolderId: ""
    readonly property string renameTarget: (sources.activeFocus || indices.activeFocus) &&
        ventana.folderLookup[focusFolderId]?.source === (indices.activeFocus ? referenceGroup : source)
        ? focusFolderId : ""
    // 索引默认全部展开，来源只展开根节点。手动操作按 ID 保存。
    function estaPlegada(carpeta) {
        const elegida = carpetasPlegadas[carpeta.id]
        return elegida === undefined ? !carpeta.indice && carpeta.nivel > 0 : elegida
    }
    function expandBranch(id) {
        const branch = ventana.folderLookup[id]
        if (branch && estaPlegada(branch)) alternarCarpeta(branch)
    }
    function alternarCarpeta(carpeta) {
        const plegadas = Object.assign({}, carpetasPlegadas)
        plegadas[carpeta.id] = !estaPlegada(carpeta)
        carpetasPlegadas = plegadas
    }
    readonly property real altoFila: Math.round(tema.fuente * 2.3)
    /// Las filas no van de borde a borde: con su margen y sus esquinas se leen
    /// como cosas que se pinchan, no como renglones de una tabla.
    readonly property real sangria: Math.round(tema.hueco * 0.6)

    /// Soltar en «Todo» o en el hueco: una carpeta vuelve a la raíz, unos
    /// elementos salen de la carpeta que se está mirando sin entrar en ninguna.
    /// Qué viaja se lee de la ventana: en un arrastre interno el `mimeData` no
    /// llega al otro lado. El porqué, en `Ventana.qml`.
    function soltarFuera(caida) {
        if (ventana.arrastreCarpeta.length > 0) {
            nucleo.moverCarpeta(ventana.arrastreCarpeta, "")
            caida.accept()
            return
        }
        // Sin carpeta de la que venir no hay de dónde sacarlos.
        if (ventana.arrastreOrigen.length === 0) return
        if (ventana.arrastreIds.length === 0) return
        nucleo.sacarDeCarpeta(ventana.arrastreIds, ventana.arrastreOrigen)
        caida.accept()
    }

    // Una fila de las de arriba: vista fija o carpeta dinámica.
    component Fila: Rectangle {
        id: fila
        property string icono: ""
        property string texto: ""
        property string cuenta: ""
        property bool elegida: false
        /// Se tapa la cuenta cuando asoma algo en su sitio (el «×» de borrar).
        property bool cuentaTapada: false
        readonly property bool encima: sobreFila.containsMouse
        signal pulsada()
        signal dobleClic()
        /// Clic derecho, con el punto en coordenadas de la ventana. Solo lo
        /// atienden las carpetas dinámicas: las vistas fijas no tienen menú.
        signal menu(real px, real py)

        x: lateral.sangria
        width: lateral.width - lateral.sangria * 2 - 1
        height: lateral.altoFila
        radius: tema.radio
        color: elegida ? tema.marcador : (encima ? tema.borde : "transparent")
        Behavior on color { ColorAnimation { duration: 120 } }
        scale: sobreFila.pressed ? 0.97 : 1
        Behavior on scale {
            NumberAnimation {
                duration: sobreFila.pressed ? 60 : 220
                easing.type: sobreFila.pressed ? Easing.OutQuad : Easing.OutBack
                easing.overshoot: 2
            }
        }

        Icono {
            id: iconoFila
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: tema.hueco * 0.7
            width: Math.round(tema.fuente * 1.15)
            height: width
            nombre: fila.icono
            color: fila.elegida ? tema.texto : tema.textoTenue
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: iconoFila.right
            anchors.leftMargin: tema.hueco * 0.7
            anchors.right: cuentaFila.left
            anchors.rightMargin: tema.hueco * 0.5
            elide: Text.ElideRight
            text: fila.texto
            color: tema.texto
            font.pixelSize: tema.fuente
            font.weight: fila.elegida ? Font.DemiBold : Font.Normal
        }
        Text {
            id: cuentaFila
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            anchors.rightMargin: tema.hueco * 0.7
            text: fila.cuenta
            color: tema.textoTenue
            opacity: fila.cuentaTapada ? 0 : 1
            font.pixelSize: tema.fuente * 0.88
        }
        MouseArea {
            id: sobreFila
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: function (evento) {
                // Tocar el panel se lleva el foco de la malla: si no, las
                // teclas siguen hablándole a las fotos.
                lateral.forceActiveFocus()
                if (evento.button === Qt.RightButton) {
                    const p = mapToItem(ventana.contentItem, evento.x, evento.y)
                    fila.menu(p.x, p.y)
                    return
                }
                fila.pulsada()
            }
            onDoubleClicked: function (evento) {
                if (evento.button === Qt.LeftButton) fila.dobleClic()
            }
        }
    }

    // Una cabecera de sección: rótulo en versalitas y, si se dice, un «+».
    component Cabecera: Item {
        id: cab
        property string texto: ""
        property string pista: ""
        property bool conMas: true
        signal mas()
        width: lateral.width
        height: Math.round(tema.fuente * 2.5)

        Text {
            anchors.left: parent.left
            anchors.leftMargin: lateral.sangria + tema.hueco * 0.7
            anchors.bottom: parent.bottom
            anchors.bottomMargin: tema.hueco * 0.45
            text: cab.texto.toUpperCase()
            color: tema.textoTenue
            font.pixelSize: tema.fuente * 0.78
            font.weight: Font.Medium
            font.letterSpacing: tema.fuente * 0.06
        }
        BotonIcono {
            visible: cab.conMas
            anchors.right: parent.right
            anchors.rightMargin: lateral.sangria
            anchors.bottom: parent.bottom
            anchors.bottomMargin: tema.hueco * 0.1
            icono: "mas"
            pista: cab.pista
            onPulsado: cab.mas()
        }
    }

    // --------------------------------------------------------- la biblioteca
    // Con el alto de la barra de arriba, para que las dos rayas de debajo sean
    // una sola raya que cruza la ventana.
    Item {
        id: cabeza
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: ventana.altoBarra

        // Los ajustes, arriba a la izquierda y del alto del nombre: a la
        // derecha, al final de una fila de iconos del mismo tamaño, no se
        // encontraban. El punto avisa de que hay una versión nueva, que se
        // instala desde ahí.
        BotonIcono {
            id: botonAjustes
            anchors.verticalCenter: parent.verticalCenter
            x: lateral.sangria
            altura: Math.round(tema.fuente * 2.6)
            icono: "engranaje"
            pista: novedades.nueva.length > 0 ? qsTr("ajustes: hay una versión nueva (Ctrl+,)")
                                               : qsTr("ajustes (Ctrl+,)")
            onPulsado: ventana.abrirAjustes()

            Rectangle {
                visible: novedades.nueva.length > 0
                anchors { top: parent.top; right: parent.right; margins: Math.round(tema.hueco * 0.2) }
                width: Math.round(tema.fuente * 0.75)
                height: width
                radius: width / 2
                color: tema.seleccion
                border.color: tema.panel
                border.width: Math.max(1, Math.round(tema.fuente * 0.12))
            }
        }

        Rectangle {
            id: nombreBiblio
            anchors.verticalCenter: parent.verticalCenter
            x: botonAjustes.x + botonAjustes.width + tema.hueco * 0.3
            // Al renombrar, todo el ancho que haya: el nombre nuevo puede ser
            // más largo que el de ahora.
            width: lateral.renombrando
                   ? parent.width - x - lateral.sangria - 1
                   : Math.min(parent.width - x - lateral.sangria - 1,
                              rotuloBiblio.implicitWidth + flecha.width + tema.hueco * 2)
            height: Math.round(tema.fuente * 2.3)
            radius: tema.radio
            color: lateral.renombrando ? tema.fondo
                                       : (sobreNombre.containsMouse ? tema.borde : "transparent")
            border.color: lateral.renombrando ? tema.seleccion : "transparent"
            border.width: lateral.renombrando ? 1 : 0

            // El nombre nuevo. Intro lo guarda, Esc lo deja como estaba, y
            // salir del campo también guarda, como al crear una carpeta.
            TextInput {
                id: campoNombre
                visible: lateral.renombrando
                anchors.fill: parent
                anchors.leftMargin: tema.hueco * 0.7
                anchors.rightMargin: tema.hueco * 0.7
                verticalAlignment: TextInput.AlignVCenter
                clip: true
                color: tema.texto
                selectionColor: tema.seleccion
                selectedTextColor: tema.fondo
                font.pixelSize: tema.fuente * 1.05
                font.weight: Font.DemiBold
                onAccepted: focus = false
                Keys.onEscapePressed: {
                    text = nucleo.nombre
                    focus = false
                }
                onActiveFocusChanged: {
                    if (activeFocus || !lateral.renombrando) return
                    lateral.renombrando = false
                    const nuevo = text.trim()
                    if (nuevo.length > 0 && nuevo !== nucleo.nombre) nucleo.renombrarBiblioteca(nuevo)
                }
            }

            Text {
                id: rotuloBiblio
                visible: !lateral.renombrando
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: tema.hueco * 0.7
                width: Math.min(implicitWidth, nombreBiblio.width - flecha.width - tema.hueco * 1.6)
                elide: Text.ElideRight
                text: nucleo.nombre.length > 0 ? nucleo.nombre : qsTr("sin biblioteca")
                color: tema.texto
                font.pixelSize: tema.fuente * 1.05
                font.weight: Font.DemiBold
            }
            Icono {
                id: flecha
                visible: !lateral.renombrando
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: rotuloBiblio.right
                anchors.leftMargin: tema.hueco * 0.35
                nombre: "abajo"
                color: tema.textoTenue
                width: Math.round(tema.fuente * 0.9)
                height: width
            }
            MouseArea {
                id: sobreNombre
                anchors.fill: parent
                enabled: !lateral.renombrando
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    const p = nombreBiblio.mapToItem(ventana.contentItem, 0, nombreBiblio.height)
                    ventana.abrirMenuBiblioteca(p.x, p.y + tema.hueco * 0.3)
                }
            }
        }

        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 1
            color: tema.borde
        }
    }

    // ------------------------------------------------------ las vistas fijas
    Column {
        id: vistas
        anchors { top: cabeza.bottom; left: parent.left; right: parent.right }
        anchors.topMargin: tema.hueco * 0.6
        spacing: 1

        Fila {
            id: todo
            icono: "todo"
            texto: qsTr("Todo")
            cuenta: nucleo.total > 0 ? Textos.numero(nucleo.total) : ""
            elegida: ventana.vistaFija === "todo"
            // Desde una carpeta dinámica o una vista fija, «Todo» es quitar
            // su búsqueda; desde una carpeta, salir de ella.
            onPulsada: {
                if (ventana.carpetaActual.length > 0) ventana.irACarpeta("")
                else ventana.aplicarBusqueda("")
            }
            color: soltarTodo.containsDrag ? tema.borde
                                           : (elegida ? tema.marcador : (encima ? tema.borde : "transparent"))

            DropArea {
                id: soltarTodo
                anchors.fill: parent
                keys: ["application/x-grimorio-ids", "application/x-grimorio-carpeta"]
                onDropped: function (caida) { lateral.soltarFuera(caida) }
            }
        }
        Fila {
            icono: "etiqueta"
            texto: qsTr("Sin etiquetar")
            elegida: ventana.vistaFija === "sinEtiquetar"
            onPulsada: ventana.aplicarBusqueda(elegida ? "" : ventana.consultaSinEtiquetar)
        }
        Fila {
            icono: "reloj"
            texto: qsTr("Recientes")
            elegida: ventana.vistaFija === "recientes"
            onPulsada: ventana.aplicarBusqueda(elegida ? "" : ventana.consultaRecientes)
        }
        Fila {
            icono: "papelera"
            texto: qsTr("Papelera")
            cuenta: nucleo.tirados > 0 ? Textos.numero(nucleo.tirados) : ""
            elegida: ventana.enPapelera
            onPulsada: ventana.verPapelera(!ventana.enPapelera)
        }
    }

    // ---------------------------------------------------- carpetas dinámicas
    //
    // Búsquedas con nombre (busquedas.rs). Encima de las carpetas porque se
    // usan igual —un clic y se ve lo que hay dentro— pero no son un árbol: ni
    // se anidan ni se arrastran, así que van en lista y aparte.
    property bool guardando: false
    /// La carpeta dinámica que se está renombrando, o "" si la fila de
    /// escribir es para una nueva.
    property string renombrandoDinamica: ""
    /// Pide el nombre de una carpeta dinámica nueva en la fila donde va a
    /// quedar. Nace con los filtros de ahora si los hay, o vacía; los filtros
    /// se le ponen o se le cambian ya dentro.
    function guardarDinamica() {
        renombrandoDinamica = ""
        guardando = true
        // Un tick después: la fila tiene que estar visible para darle el foco.
        empezarNombre.start()
    }
    function renombrarDinamica(id, nombre) {
        renombrandoDinamica = id
        guardando = true
        empezarNombre.start()
    }
    Timer {
        id: empezarNombre
        interval: 0
        onTriggered: {
            const d = ventana.dinamica(lateral.renombrandoDinamica)
            nombreBusqueda.empezar(d ? d.nombre
                                     : ventana.hayFiltroGuardable ? Consulta.nombreDe(ventana.textoBusqueda) : "")
        }
    }
    readonly property string busquedaActual: ventana.dinamicaAbierta

    Cabecera {
        id: cabeceraDinamicas
        anchors.top: vistas.bottom
        texto: qsTr("carpetas dinámicas")
        // Sin nada escrito no hay qué guardar, y el botón lo dice en vez de no
        // hacer nada.
        pista: ventana.hayFiltroGuardable
               ? qsTr("nueva carpeta dinámica con lo que se ve")
               : qsTr("nueva carpeta dinámica: los filtros se le ponen dentro")
        onMas: lateral.guardarDinamica()
    }

    Flickable {
        id: smart
        ScrollRail { view: smart }
        anchors { top: cabeceraDinamicas.bottom; left: parent.left; right: parent.right }
        height: Math.min(contentHeight, Math.max(lateral.guardando ? lateral.altoFila : 0, (pie.y-y)*0.22))
        contentHeight: dinamicas.height
        contentWidth: width
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        onContentHeightChanged: if (lateral.guardando) contentY = Math.max(0,contentHeight-height)
    }
    Column {
        id: dinamicas
        parent: smart.contentItem
        width: smart.width
        spacing: 1

        Repeater {
            model: nucleo.busquedas
            delegate: Fila {
                id: filaB
                required property var modelData
                icono: "dinamica"
                texto: modelData.nombre
                cuenta: Textos.numero(modelData.cuenta)
                elegida: lateral.busquedaActual === modelData.id
                cuentaTapada: quitarB.visible
                // Pinchar la elegida vuelve a «Todo», como una carpeta.
                onPulsada: elegida ? ventana.aplicarBusqueda("") : ventana.abrirDinamica(modelData.id)
                onDobleClic: lateral.renombrarDinamica(modelData.id)
                onMenu: function (px, py) {
                    ventana.abrirMenuDinamica(px, py, filaB.modelData.id, filaB.modelData.nombre)
                }

                BotonIcono {
                    id: quitarB
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    anchors.rightMargin: tema.hueco * 0.2
                    visible: filaB.encima || encima
                    icono: "cerrar"
                    pista: qsTr("borrar «%1» (no borra nada de dentro)").arg(filaB.modelData.nombre)
                    onPulsado: nucleo.borrarBusqueda(filaB.modelData.id)
                }
            }
        }

        FilaNueva {
            id: nombreBusqueda
            x: lateral.sangria
            width: lateral.width - lateral.sangria * 2 - 1
            visible: lateral.guardando
            height: visible ? lateral.altoFila : 0
            seguir: false
            pista: qsTr("nombre de la carpeta…")
            onNombrado: function (nombre) {
                if (lateral.renombrandoDinamica.length > 0)
                    nucleo.renombrarBusqueda(lateral.renombrandoDinamica, nombre)
                else
                    ventana.crearDinamica(nombre, ventana.hayFiltroGuardable ? ventana.textoBusqueda.trim() : "")
            }
            onAcabada: { lateral.guardando = false; lateral.renombrandoDinamica = "" }
        }
    }

    required property Item indexHost
    property string source: "local"

    Item {
        id: sourceTitle
        anchors.top: smart.bottom
        width: lateral.width
        height: lateral.altoFila
        Text {
            x: lateral.sangria + tema.hueco*0.7
            anchors.verticalCenter: parent.verticalCenter
            text: "素材来源"
            font.pixelSize: tema.fuente
            font.weight: Font.DemiBold
            color: tema.texto
        }
        BotonIcono {
            id: addLocal
            anchors.right: parent.right
            anchors.rightMargin: lateral.sangria
            visible: lateral.source === "local"
            anchors.verticalCenter: parent.verticalCenter
            icono: "mas"
            pista: "新建本地文件夹  Ctrl+Shift+N"
            onPulsado: lateral.nuevaCarpeta("")
        }
    }

    Grid {
        columns: 3
        id: tabs
        anchors.top: sourceTitle.bottom
        x: lateral.sangria
        width: lateral.width - 2*x
        height: lateral.altoFila*2 + 2
        spacing: 2
        Repeater {
            model: [{key:"local", title:"本地"}, {key:"bilibili", title:"B 站"}, {key:"douyin", title:"抖音"}, {key:"youtube", title:"YouTube"}, {key:"instagram", title:"Instagram"}]
            delegate: Rectangle {
                id: tab
                required property var modelData
                readonly property bool selected: lateral.source === modelData.key
                objectName: "source-" + modelData.key
                width: (tabs.width - tabs.spacing*2)/3
                height: lateral.altoFila
                radius: tema.radio
                color: Qt.alpha(tema.seleccion, selected ? 0.16 : hit.containsMouse ? 0.07 : 0)
                Text {
                    anchors.centerIn: parent
                    text: tab.modelData.title
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                    font.pixelSize: tema.fuente * 0.92
                    font.weight: tab.selected ? Font.DemiBold : Font.Normal
                    color: tab.selected ? tema.seleccion : tema.textoTenue
                }
                MouseArea {
                    id: hit
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        lateral.forceActiveFocus()
                        lateral.source = tab.modelData.key
                    }
                }
            }
        }
    }

    FolderTree {
        id: sources
        objectName: "sourceTree"
        anchors.top: tabs.bottom
        anchors.bottom: pie.top
        group: lateral.source
    }
    FolderTree {
        id: indices
        objectName: "referenceTree"
        parent: lateral.indexHost
        anchors.fill: parent
        group: lateral.referenceGroup
    }

    component FolderTree: Item {
        id: tree
        required property string group
        width: parent.width
        clip: true
        property var offsets: ({})
        property string displayedGroup: ""
        function restoreOffset() {
            arbol.forceLayout()
            if (!arbol.count || !group) return
            displayedGroup = group
            const maxY = Math.max(0,arbol.contentHeight - arbol.height)
            arbol.contentY = arbol.originY + Math.min(maxY, offsets[group] || 0)
        }
        onGroupChanged: Qt.callLater(tree.restoreOffset)
        readonly property bool editing: lateral.creando && lateral.editGroup === group
        readonly property var rows: lateral.carpetasVisibles.filter(c => c.source === group)
        function startEditing() { editor.empezar() }

        FilaNueva {
            id: editor
            visible: tree.editing
            x: lateral.sangria
            width: tree.width - 2*x - 1
            height: visible ? lateral.altoFila : 0
            padre: lateral.creandoDentro
            pista: tree.group === "project" ? "项目文件夹名称…" : tree.group === "index" ? "索引文件夹名称…" : padre.length ? "子文件夹名称…" : "文件夹名称…"
            onNombrado: nombre => {
                if (tree.group === "project" && !padre.length) nucleo.crearProyecto(nombre)
                else if (tree.group === "index" && !padre.length) nucleo.crearIndice(nombre)
                else nucleo.crearCarpeta(nombre, padre)
            }
            onAcabada: if (tree.editing) lateral.creando = false
        }

        ListView {
            id: arbol
            ScrollRail { id: folderRail; view: arbol; onScrolled: tree.offsets[tree.group] = Math.max(0,arbol.contentY-arbol.originY) }
            anchors.top: editor.bottom
            width: tree.width
            height: Math.max(0, Math.min(count * (lateral.altoFila + spacing) - spacing, tree.height - editor.height))
            clip: true
            spacing: 1
            // Count changes must not recreate delegates or reset the scroll offset.
            model: tree.rows.length
            currentIndex: -1
            highlightFollowsCurrentItem: false
            keyNavigationEnabled: false
            onContentYChanged: {
                if (tree.displayedGroup === tree.group && count && (moving || folderRail.pressed))
                    tree.offsets[tree.group] = Math.max(0,contentY-originY)
            }
            onCountChanged: Qt.callLater(tree.restoreOffset)
            boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                id: ranura
                required property int index
                readonly property var modelData: tree.rows[index] || {id:"",nombre:"",cuenta:0,nivel:0,padre:""}
                width: Math.max(0, ListView.view.width - (folderRail.visible ? folderRail.width : 0))
                height: fila.height

                FilaCarpeta {
                    id: fila
                    x: lateral.sangria
                    width: parent.width - lateral.sangria * 2 - 1
                    height: lateral.altoFila
                    direct: !!ranura.modelData.direct
                    nombre: ranura.modelData.nombre
                    indice: !!ranura.modelData.indice
                    cuenta: ranura.modelData.cuenta
                    nivel: ranura.modelData.nivel
                    idCarpeta: ranura.modelData.id
                    padre: ranura.modelData.padre
                    tieneHijos: !direct && !!lateral.padresConHijos[ranura.modelData.id]
                    plegada: lateral.estaPlegada(ranura.modelData)
                    onTakeTreeFocus: {
                        lateral.focusFolderId = direct ? "" : idCarpeta
                        tree.offsets[tree.group] = Math.max(0,arbol.contentY-arbol.originY)
                        tree.forceActiveFocus()
                    }
                    onAlternarPlegado: Qt.callLater(lateral.alternarCarpeta, ranura.modelData)
                    colorCarpeta: ranura.modelData.color || ""
                    elegida: !tieneHijos && ventana.carpetaActual === ranura.modelData.id && !ventana.enPapelera
                    onPulsada: {
                        if (tieneHijos) {
                            if (plegada) Qt.callLater(lateral.expandBranch, idCarpeta)
                            return
                        }
                        if (!elegida && idCarpeta.length) ventana.irACarpeta(idCarpeta, direct)
                    }
                    onFolderDroppedInside: targetId => Qt.callLater(lateral.expandBranch, targetId)
                    onNuevaDentro: lateral.nuevaCarpeta(ranura.modelData.id)
                }
            }
        }

        // El hueco: «Todo» sin escribirlo.
        Item {
            id: hueco
            anchors {
                top: arbol.bottom
                bottom: parent.bottom
                left: parent.left
                right: parent.right
            }

            Text {
                anchors.centerIn: parent
                width: parent.width - tema.hueco * 2
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                // Solo con el árbol vacío. Con carpetas ya creadas, el gesto está
                // aprendido y el rótulo sobra.
                visible: !tree.rows.length && !tree.editing
                         && parent.height > tema.fuente * 3
                text: tree.group === "project" ? "点 + 新建项目，拖入素材收集参考"
                    : tree.group === "index" ? "点 + 新建索引，来源拖入添加引用，索引间拖动移走引用"
                    : tree.group === "local" ? "点 + 新建本地文件夹" : tree.group === "youtube" || tree.group === "instagram" ? "请在「设置 → " + (tree.group === "youtube" ? "YouTube" : "Instagram") + "」登录并读取列表" : "暂无可见收藏夹，请在关联文件夹中设置"
                color: tema.textoTenue
                font.pixelSize: tema.fuente * 0.9
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: function (evento) {
                    // Pinchar el panel se lleva el foco de la malla. Si no, seguir
                    // escribiendo después de tocar aquí le hablaba a la malla, que
                    // es la que tiene las teclas de estrellas y de papelera.
                    lateral.forceActiveFocus()
                    // El botón derecho sobre el hueco sigue creando, que es lo que
                    // ya se sabía hacer, pero ahora en su sitio y sin menú.
                    if (evento.button === Qt.RightButton) {
                        if (tree === indices || tree.group === "local") lateral.nuevaCarpeta("", tree === indices)
                        return
                    }
                    // Blank space only takes keyboard focus.
                }
            }

            // Soltar en el hueco: una carpeta vuelve a la raíz, unos elementos
            // salen de la carpeta que se está mirando sin entrar en ninguna.
            DropArea {
                id: soltarHueco
                anchors.fill: parent
                enabled: ventana.arrastreCarpeta.length > 0
                         ? tree.rows.some(c => c.id === ventana.arrastreCarpeta)
                         : tree.group === "local" && tree.rows.some(c => c.id === ventana.arrastreOrigen)
                keys: ["application/x-grimorio-ids", "application/x-grimorio-carpeta"]
                onDropped: function (caida) { lateral.soltarFuera(caida) }
            }

            // Que se vea que aquí se puede soltar: sin esto, el hueco parece el
            // final del panel y no un sitio.
            Rectangle {
                anchors.fill: parent
                color: tema.seleccion
                opacity: soltarHueco.containsDrag ? tema.realce * 2 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: 90 } }
            }
        }

    }
    // --------------------------------------------------------------- el pie
    // Cuánto hay y cuánto pesa. La raya reparte por tipo: se ve de un vistazo
    // si la biblioteca es de fotos o de vídeos, que es lo que explica el peso.
    Item {
        id: pie
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Math.round(tema.fuente * 3.6)

        readonly property var reparto: nucleo.reparto
        readonly property real bytes: {
            let b = 0
            for (let i = 0; i < reparto.length; i++) b += reparto[i].bytes
            return b
        }

        Rectangle {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 1
            color: tema.borde
        }

        Text {
            id: rotuloPie
            anchors.left: parent.left
            anchors.leftMargin: lateral.sangria + tema.hueco * 0.7
            anchors.right: parent.right
            anchors.rightMargin: lateral.sangria + tema.hueco * 0.7
            y: tema.hueco * 0.8
            elide: Text.ElideRight
            text: pie.bytes > 0 ? Textos.elementos(nucleo.total) + " · " + Textos.peso(pie.bytes)
                                : Textos.elementos(nucleo.total)
            color: tema.textoTenue
            font.pixelSize: tema.fuente * 0.85
        }

        // Una pieza por tipo, del más al menos numeroso. Todas del color de
        // selección, cada una más tenue: el tema tiene un acento, no una paleta,
        // y lo que importa aquí es la proporción, no qué tipo es cuál —eso lo
        // dice la pista al pasar—.
        Row {
            id: raya
            anchors.left: rotuloPie.left
            anchors.right: rotuloPie.right
            anchors.top: rotuloPie.bottom
            anchors.topMargin: tema.hueco * 0.55
            height: Math.max(3, Math.round(tema.fuente * 0.3))
            spacing: 1

            Repeater {
                model: pie.reparto
                delegate: Rectangle {
                    id: pieza
                    required property var modelData
                    required property int index
                    width: nucleo.total > 0
                           ? Math.max(2, (raya.width - (pie.reparto.length - 1)) * modelData.n / nucleo.total)
                           : 0
                    height: raya.height
                    radius: height / 2
                    color: tema.seleccion
                    opacity: Math.max(0.25, 1 - index * 0.22)

                    MouseArea {
                        id: sobrePieza
                        anchors.fill: parent
                        anchors.margins: -tema.hueco * 0.4
                        hoverEnabled: true
                        onContainsMouseChanged: containsMouse
                            ? ventana.pistas.mostrar(pieza,
                                                     Textos.nombreFamiliaPorClave(pieza.modelData.familia) + " · "
                                                     + Textos.numero(pieza.modelData.n) + " · "
                                                     + Textos.peso(pieza.modelData.bytes), true)
                            : ventana.pistas.ocultar(pieza)
                    }
                }
            }
        }
    }
}
