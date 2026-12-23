import QtQuick

Rectangle {
    id: scope
    required property var folders
    required property string description
    required property string emptyText
    property bool syncing: false
    signal save(var changes)
    readonly property real pad: tema.hueco * 1.35
    height: stack.height + pad * 2
    color: tema.fondo
    border.color: tema.borde
    radius: tema.radio * 1.5
    component Note: Text {
        width: parent.width
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pixelSize: tema.fuente * 0.87
        color: tema.textoTenue
    }
    component Heading: Text {
        textFormat: Text.PlainText
        font.pixelSize: tema.fuente
        font.weight: Font.DemiBold
        color: tema.texto
        elide: Text.ElideRight
    }

    property var draft: ({})
    readonly property var ids: Object.keys(folders).sort((a,b) => folders[a].title.localeCompare(folders[b].title))
    readonly property var matches: ids.filter(k => folders[k].title.toLowerCase().includes(find.text.trim().toLowerCase()))
    readonly property int count: ids.filter(k => !hidden(k)).length
    readonly property bool dirty: Object.keys(draft).length > 0
    function hidden(k) { return draft[k] === undefined ? folders[k]?.hidden : draft[k] }
    function change(keys, hide) {
        const next = Object.assign({},draft)
        for (const k of keys) {
            if (folders[k].pending) continue
            if (folders[k].hidden === hide) delete next[k]
            else next[k] = hide
        }
        draft = next
    }
    onFoldersChanged: {
        const next = {}
        for (const k of Object.keys(draft || {}))
            if (folders[k] && !folders[k].pending && folders[k].hidden !== draft[k]) next[k] = draft[k]
        draft = next
    }

    Column {
        id: stack
        x: scope.pad
        y: scope.pad
        width: parent.width - scope.pad * 2
        spacing: tema.hueco
        Heading { text: "纳入参考库的收藏夹   " + scope.count + " / " + scope.ids.length }
        Note { text: scope.ids.length ? scope.description : scope.emptyText }
        Rectangle {
            visible: scope.ids.length > 0
            width: parent.width
            height: tema.fuente * 2.35
            radius: tema.radio
            color: tema.fondo
            border.color: find.activeFocus ? tema.seleccion : tema.borde
            TextInput {
                id: find
                anchors.fill: parent
                anchors.margins: tema.hueco * 0.65
                verticalAlignment: TextInput.AlignVCenter
                font.pixelSize: tema.fuente
                color: tema.texto
                clip: true
                selectByMouse: true
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !find.text && !find.activeFocus
                    text: "搜索收藏夹"
                    font: find.font
                    color: tema.textoTenue
                }
            }
        }
        Flow {
            visible: scope.ids.length > 0
            width: parent.width
            spacing: tema.hueco
            Boton { centrado: false; texto: find.text ? "选中匹配项" : "全选"; onPulsado: scope.change(scope.matches,false) }
            Boton { centrado: false; texto: find.text ? "取消匹配项" : "全不选"; onPulsado: scope.change(scope.matches,true) }
            Boton {
                centrado: false
                texto: scope.dirty ? "保存选择" : "已保存"
                enabled: scope.dirty
                activo: enabled
                opacity: enabled ? 1 : 0.55
                onPulsado: scope.save(scope.draft)
            }
        }
        Note {
            visible: scope.dirty && scope.syncing
            text: "同步中也可保存。标有「待同步」的收藏夹需先完成同步或撤销移动。"
        }
        Note { visible: scope.ids.length > 0 && !scope.matches.length; text: "没有匹配的收藏夹" }
        ListView {
            id: selection
            width: parent.width
            height: Math.min(count,7) * Math.round(tema.fuente * 2.35)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: scope.matches
            delegate: Rectangle {
                required property string modelData
                readonly property bool checked: !scope.hidden(modelData)
                readonly property var folder: scope.folders[modelData]
                width: selection.width
                height: Math.round(tema.fuente * 2.35)
                radius: tema.radio
                color: hit.containsMouse ? Qt.alpha(tema.seleccion,0.09) : tema.fondo
                Text {
                    id: mark
                    anchors.left: parent.left
                    anchors.leftMargin: tema.hueco * 0.6
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.checked ? "☑" : "☐"
                    color: parent.checked ? tema.seleccion : tema.textoTenue
                    font.pixelSize: tema.fuente * 1.25
                }
                Text {
                    anchors.left: mark.right
                    anchors.leftMargin: tema.hueco
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.folder ? parent.folder.title + (parent.folder.pending ? "  ·  待同步" : "") : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: parent.checked ? tema.texto : tema.textoTenue
                    font.pixelSize: tema.fuente
                }
                MouseArea {
                    id: hit
                    anchors.fill: parent
                    enabled: !!parent.folder && !parent.folder.pending
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: scope.change([parent.modelData],parent.checked)
                }
            }
        }
    }
}
