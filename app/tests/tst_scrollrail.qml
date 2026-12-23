import QtQuick
import QtTest
import "../qml"
Item {
    width: 300; height: 300
    property var tema: ({fuente:14,panel:"#111111",seleccion:"#33dddd",textoTenue:"#aaaaaa"})
    ListView {
        id: list
        anchors.fill: parent
        model: 100
        delegate: Item { width: 240; height: 30 }
        ScrollRail { id: rail; view: list; onZoomStep: direction => test.zoom += direction }
    }
    TestCase {
        id: test
        property int zoom: 0
        name: "ScrollRail"
        when: windowShown
        function test_drag() {
            tryCompare(rail,"visible",true)
            compare(rail.parent,list)
            mouseDrag(rail,6,10,0,140,Qt.LeftButton)
            verify(list.contentY > 1200 && list.contentY < 1600)
            const y = list.contentY
            wait(950)
            compare(list.contentY,y)
            verify(rail.visible)
            mouseClick(rail,6,299)
            compare(list.contentY,2700)
            mouseClick(rail,6,1)
            compare(list.contentY,0)
            mouseWheel(list,50,50,0,-120)
            const step = list.contentY
            verify(step > 0)
            wait(350)
            compare(list.contentY,step)
            mouseWheel(list,50,50,0,120,Qt.NoButton,Qt.ControlModifier)
            compare(zoom,1)
            compare(list.contentY,step)
            for (let i=0; i<12; ++i) mouseWheel(list,50,50,0,-120)
            fuzzyCompare(list.contentY,step*13,0.01)
            mouseWheel(list,50,50,0,120)
            wait(350)
            fuzzyCompare(list.contentY,step*12,0.01)
            list.model = 2
            tryCompare(rail,"visible",false)
        }
    }
}
