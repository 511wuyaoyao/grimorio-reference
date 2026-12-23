import QtQuick

Rectangle {
    id: card
    required property string title
    required property string status
    required property bool linked
    property bool failed: false
    default property alias controls: actions.data
    height: contentStack.height + tema.hueco * 1.5
    radius: tema.radio * 1.5
    color: card.linked ? tema.fondo : "transparent"
    border.color: tema.borde
    property Item dot: Rectangle {
        parent: card
        anchors { horizontalCenter: parent.left; verticalCenter: parent.verticalCenter }
        width: Math.round(tema.fuente * 0.7)
        height: width
        radius: width / 2
        color: card.linked ? border.color : tema.panel
        border.color: card.linked && !card.failed ? tema.seleccion : tema.textoTenue
    }
    property Item body: Column {
        parent: card
        id: contentStack
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
        anchors.margins: tema.hueco * 1.3
        spacing: tema.hueco * 0.4
        Row {
            spacing: tema.hueco * 0.6
            Icono {
                nombre: "video"
                color: tema.seleccion
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: card.title
                font.pixelSize: tema.fuente
                font.weight: Font.DemiBold
                color: tema.texto
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: card.status
            color: card.failed ? tema.texto : tema.textoTenue
            font.pixelSize: tema.fuente * 0.8
        }
        Flow {
            id: actions
            width: parent.width
            spacing: tema.hueco * 0.5
        }
    }
}
