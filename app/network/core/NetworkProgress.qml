import QtQuick

Item {
    id: root
    required property real available
    signal openSettings()
    required property string platform
    property string folderId: ""
    readonly property bool checkingFolder: {
        if (!busy || !folderId) return false
        const remote = (showingDouyin ? nucleo.douyinFolders : biliSync.folders)[folderId]?.remote
        return !!remote && remote === (showingDouyin ? nucleo.douyinReading : biliSync.readingFolder)
    }
    readonly property bool showingDouyin: platform === "douyin"
    readonly property bool linked: Qt.platform.os === "windows" && (showingDouyin || platform === "bilibili")
    readonly property bool busy: linked && (showingDouyin ? nucleo.douyinBusy : biliSync.biliBusy)
    readonly property int total: !linked ? 0 : showingDouyin ? douyinCovers.total : biliModule.coverTotal
    readonly property int cached: !linked ? 0 : showingDouyin ? douyinCovers.cached : biliModule.coverCount
    readonly property int folderTotal: !linked ? 0 : showingDouyin ? douyinCovers.folderTotal : biliModule.folderTotal
    readonly property int folderCached: !linked ? 0 : showingDouyin ? douyinCovers.folderCached : biliModule.folderCached
    readonly property string covers: "封面 " + cached + "/" + total
    readonly property string status: {
        if (!linked) return ""
        if (showingDouyin) return nucleo.douyinPaused ? "已暂停" :
            (nucleo.douyinStatus || (busy ? "同步中…" : "等待同步")).replace(/^抖音\s*·\s*/, "")
        if (biliModule.offline) return "离线"
        if (!biliSync.biliEnabled || biliModule.backgroundPaused) return "已暂停"
        return biliSync.biliStatus || (busy ? "同步中…" : "等待同步")
    }
    readonly property string summary: (showingDouyin ? "抖音" : "B 站") + (checkingFolder ? " · 正在核对本夹 · 封面 " : " · 本夹封面 ") +
        folderCached + "/" + folderTotal + "    全部" + covers + "    " + status
    readonly property real fraction: !showingDouyin && busy ? biliSync.stageProgress : -1
    visible: linked && available >= tema.fuente * 4
    width: visible ? Math.min(available, label.implicitWidth + tema.hueco * 2) : 0
    Accessible.role: Accessible.Button
    Accessible.name: label.text + "，查看同步任务"
    Accessible.onPressAction: root.toggleQueue()
    property bool expanded: false
    onVisibleChanged: if (!visible) expanded = false
    onPlatformChanged: expanded = false
    function toggleQueue() {
        ventana.pistas.ocultar(root)
        expanded = !expanded
    }

    readonly property var tasks: {
        if (!expanded || !linked) return []
        const dy = showingDouyin
        const folders = dy ? nucleo.douyinFolders : biliSync.folders
        const moves = (dy ? nucleo.douyinMoves : biliSync.pendingMoves) || {}
        const queue = (dy ? nucleo.douyinQueued : biliSync.queuedFolders) || []
        const reading = dy ? nucleo.douyinReading : biliSync.readingFolder
        const names = {}
        for (const f of Object.values(folders)) names[f.remote] = f.title
        const name = id => names[id] || String(id)
        const rows = []
        if (busy && reading) rows.push({state:"核对中", title:name(reading), info:"读取收藏夹成员"})
        for (const id of queue)
            rows.push({state:"排队中", title:name(id), info:"核对收藏夹"})
        for (const id of Object.keys(moves)) {
            const m = moves[id]
            const from = [], to = []
            if (dy) {
                from.push(name(m.from))
                to.push(name(m.next || m.to))
            } else {
                for (const key of Object.keys(m.desired))
                    (m.desired[key] ? to : from).push(name(key))
            }
            const route = from.length && to.length ? from.join("、") + "  →  " + to.join("、")
                         : from.length ? "移出 " + from.join("、") : "加入 " + to.join("、")
            const issued = dy ? m.issued : m.issued?.length
            rows.push({state:m.conflict ? "冲突" : issued ? "待核对" : "待同步",
                       title:m.title || id, info:m.conflict ? route + " · " + m.conflict : route})
        }
        return rows
    }

    Item {
        id: overlay
        parent: root.Window.window ? root.Window.window.contentItem : null
        anchors.fill: parent
        z: 10000
        visible: root.visible && root.expanded
        Shortcut {
            enabled: overlay.visible
            sequence: "Escape"
            onActivated: root.expanded = false
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.expanded = false
            onWheel: event => event.accepted = true
        }
        Rectangle {
            id: panel
            objectName: "syncPanel"
            readonly property real pad: tema.hueco * 1.6
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: tema.hueco
            anchors.bottomMargin: root.height + tema.hueco / 2
            width: Math.min(parent.width - tema.hueco * 2, tema.fuente * 35)
            height: Math.min(parent.height - root.height - tema.hueco * 2,
                             header.height + footer.height + Math.max(1, Math.min(7, root.tasks.length)) * list.rowHeight)
            color: tema.panel
            border.color: tema.borde
            radius: tema.radio * 1.5
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
            Column {
                id: header
                x: panel.pad
                width: parent.width - x * 2
                spacing: tema.hueco
                topPadding: panel.pad
                bottomPadding: tema.hueco
                Item {
                    width: parent.width
                    height: actions.height
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: actions.x
                        elide: Text.ElideRight
                        text: (root.showingDouyin ? "抖音" : "B 站") + "同步任务"
                        font.pixelSize: tema.fuente * 1.18
                        font.bold: true
                        color: tema.texto
                    }
                    Row {
                        id: actions
                        anchors.right: parent.right
                        spacing: tema.hueco / 2
                        Boton { texto: "设置"; onPulsado: { root.expanded = false; root.openSettings() } }
                        Boton { texto: "×"; pista: "关闭"; onPulsado: root.expanded = false }
                    }
                }
                Text {
                    width: parent.width
                    text: root.status
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: tema.fuente
                    color: tema.seleccion
                }
                Rectangle {
                    width: parent.width
                    height: root.fraction >= 0 ? 3 : 1
                    color: tema.borde
                    Rectangle {
                        width: parent.width * Math.max(0,Math.min(1,root.fraction))
                        height: parent.height
                        color: tema.seleccion
                    }
                }
            }
            ListView {
                id: list
                objectName: "syncList"
                anchors { top: header.bottom; bottom: footer.top; left: parent.left; right: parent.right }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                readonly property real rowHeight: Math.round(tema.fuente * 4.1)
                model: root.tasks
                Text {
                    anchors.centerIn: parent
                    visible: !list.count
                    text: root.busy ? "暂无其他排队任务" : "暂无待处理的收藏变更"
                    color: tema.textoTenue
                    font.pixelSize: tema.fuente
                }
                delegate: Item {
                    required property var modelData
                    width: list.width
                    height: list.rowHeight
                    Text {
                        x: panel.pad
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.state
                        font.pixelSize: tema.fuente * 0.9
                        color: modelData.state === "核对中" || modelData.state === "冲突" ? tema.seleccion : tema.textoTenue
                    }
                    Column {
                        x: panel.pad + tema.fuente * 4.2
                        width: parent.width - x - panel.pad
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: tema.hueco * 0.3
                        Text {
                            width: parent.width
                            text: modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: tema.texto
                            font.pixelSize: tema.fuente
                        }
                        Text {
                            width: parent.width
                            text: modelData.info
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: tema.textoTenue
                            font.pixelSize: tema.fuente * 0.9
                        }
                    }
                    Rectangle {
                        x: panel.pad
                        width: parent.width - 2*x
                        height: 1
                        anchors.bottom: parent.bottom
                        color: tema.borde
                    }
                }
                Rectangle {
                    visible: list.contentHeight > list.height
                    width: 6
                    radius: 3
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    y: list.visibleArea.yPosition * (list.height - height) / Math.max(0.001,1 - list.visibleArea.heightRatio)
                    height: Math.max(20, list.visibleArea.heightRatio * list.height)
                    color: grip.containsMouse || grip.pressed ? tema.seleccion : tema.textoTenue
                    MouseArea {
                        id: grip
                        anchors.fill: parent
                        anchors.margins: -3
                        hoverEnabled: true
                        preventStealing: true
                        property real offset
                        onPressed: event => offset = event.y
                        onPositionChanged: event => {
                            if (!pressed) return
                            const y = parent.y + event.y - offset
                            const f = Math.max(0,Math.min(1,y / Math.max(1,list.height - parent.height)))
                            list.contentY = list.originY + f * (list.contentHeight - list.height)
                        }
                    }
                }
            }
            Column {
                id: footer
                anchors.bottom: parent.bottom
                x: panel.pad
                width: parent.width - 2*x
                topPadding: tema.hueco
                bottomPadding: panel.pad
                spacing: tema.hueco
                Repeater {
                    model: [{label:"本夹封面",done:root.folderCached,total:root.folderTotal},
                            {label:"全部封面",done:root.cached,total:root.total}]
                    delegate: Item {
                        required property var modelData
                        width: footer.width
                        height: tema.fuente * 1.5
                        Text {
                            id: caption
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            font.pixelSize: tema.fuente * 0.9
                            color: tema.textoTenue
                        }
                        Rectangle {
                            anchors { left: caption.right; right: amount.left; verticalCenter: parent.verticalCenter }
                            anchors.margins: tema.hueco
                            height: 4
                            radius: 2
                            color: tema.borde
                            Rectangle {
                                width: modelData.total ? parent.width * Math.min(1,modelData.done / modelData.total) : 0
                                height: parent.height
                                radius: 2
                                color: tema.seleccion
                            }
                        }
                        Text {
                            id: amount
                            width: tema.fuente * 7
                            horizontalAlignment: Text.AlignRight
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.done + "/" + modelData.total
                            font.pixelSize: tema.fuente * 0.9
                            color: tema.texto
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        color: tema.seleccion
        opacity: mouse.containsMouse ? 0.12 : 0
        radius: tema.hueco / 2
    }
    Text {
        id: label
        anchors.centerIn: parent
        width: Math.max(0, parent.width - tema.hueco * 2)
        textFormat: Text.PlainText
        text: root.summary
        elide: Text.ElideRight
        font.pixelSize: tema.fuente * 0.92
        color: mouse.containsMouse ? tema.texto : root.busy || (root.linked && !root.showingDouyin && biliSync.biliError)
              ? tema.seleccion : tema.textoTenue
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 2
        visible: root.fraction >= 0
        color: tema.borde
        Rectangle {
            height: parent.height
            width: parent.width * Math.max(0, Math.min(1, root.fraction))
            color: tema.seleccion
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onContainsMouseChanged: containsMouse && !root.expanded ? ventana.pistas.mostrar(root,root.summary + " · 点击查看同步任务") : ventana.pistas.ocultar(root)
        onClicked: root.toggleQueue()
    }
}
