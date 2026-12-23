import QtQuick

Item {
    id: preview
    property string link
    property string itemId: ""
    readonly property string bv: {
        if (itemId && link && Qt.platform.os === "windows") {
            void biliModule.catalogVersion
            const code = biliModule.videoCode(itemId)
            if (code) return code
        }
        const match = link.match(/(?:^|[\/ ·-])(BV[A-Za-z0-9]{10})(?:[\/?#]|$)/)
        return match ? match[1] : ""
    }
    property url image
    function update() { image = bv ? biliModule.cover(bv) : "" }
    property string watched: ""
    onBvChanged: {
        if (watched) biliModule.watch(watched,false)
        watched = bv
        wait.stop()
        image = ""
        if (bv) {
            biliModule.watch(bv,true)
            image = biliModule.cachedCover(bv)
            if (!String(image)) wait.restart()
        }
    }
    Component.onDestruction: if (watched && typeof biliModule !== "undefined" && biliModule) biliModule.watch(watched,false)
    Component.onCompleted: if (bv && !String(image)) wait.restart()
    Timer { id: wait; interval: 300; onTriggered: preview.update() }
    Connections {
        target: preview.bv ? biliModule : null
        function onCoverReady(code) { if (code === preview.bv) preview.update() }
    }
}
