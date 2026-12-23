import QtQuick

// Stay in viewport coordinates even when the content moves under the pointer.
MouseArea {
    id: rail
    signal scrolled()
    required property Flickable view
    parent: view
    anchors.right: parent.right
    height: view.height
    width: Math.max(12, Math.round(tema.fuente))
    z: 100
    readonly property real extent: Math.max(0, view.contentHeight - view.height)
    readonly property real travel: height - thumb.height
    visible: extent > 0 && height > 0
    hoverEnabled: true
    preventStealing: true
    cursorShape: Qt.PointingHandCursor
    property real grabOffset: 0
    signal zoomStep(int direction)
    WheelHandler {
        parent: rail.view
        target: null
        acceptedDevices: PointerDevice.AllDevices
        acceptedModifiers: Qt.KeyboardModifierMask
        property real accumulated: 0
        onWheel: event => {
            if (event.modifiers & Qt.ControlModifier) {
                accumulated += event.angleDelta.y
                while (Math.abs(accumulated) >= 120) {
                    rail.zoomStep(accumulated > 0 ? 1 : -1)
                    accumulated += accumulated > 0 ? -120 : 120
                }
                return
            }
            const delta = event.pixelDelta.y || event.angleDelta.y / 120 * Qt.styleHints.wheelScrollLines * tema.fuente * 1.3
            if (!delta || !rail.extent) return
            const v = rail.view
            v.cancelFlick()
            v.contentY = v.originY + Math.max(0, Math.min(rail.extent, v.contentY - v.originY - delta))
            rail.scrolled()
        }
    }
    function seek(y) {
        if (travel > 0)
            view.contentY = view.originY + extent * Math.max(0, Math.min(1, (y-grabOffset)/travel))
    }
    onPressed: mouse => {
        view.cancelFlick()
        grabOffset = mouse.y >= thumb.y && mouse.y <= thumb.y + thumb.height
                   ? mouse.y - thumb.y : thumb.height / 2
        seek(mouse.y)
    }
    onPositionChanged: mouse => { if (pressed) seek(mouse.y) }
    Rectangle {
        anchors.fill: parent
        color: tema.panel
        opacity: rail.containsMouse || rail.pressed ? 0.95 : 0.65
    }
    Rectangle {
        id: thumb
        anchors.horizontalCenter: parent.horizontalCenter
        width: rail.width * (rail.pressed || rail.containsMouse ? 0.78 : 0.52)
        height: Math.min(rail.height, Math.max(tema.fuente*2, rail.height*rail.height/Math.max(1,rail.view.contentHeight)))
        y: rail.travel * Math.max(0, Math.min(1, (rail.view.contentY-rail.view.originY)/Math.max(1,rail.extent)))
        radius: width/2
        color: rail.pressed || rail.containsMouse ? tema.seleccion : tema.textoTenue
    }
}

