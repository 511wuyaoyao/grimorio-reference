import QtQuick

Item {
    id: root
    property string link
    property string itemId
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property string dy: {
        if (!windows || !link) return ""
        if (itemId) {
            void douyinCovers.revision
            return douyinCovers.code(itemId)
        }
        const m = link.match(/^https:\/\/(?:www\.)?douyin\.com\/(?:video|note)\/([0-9]{10,22})(?:[/?#]|$)/)
        return m ? m[1] : ""
    }
    readonly property string bv: bili.bv
    readonly property string social: windows && link ? traer.socialCode(link) : ""
    property url socialPoster
    onSocialChanged: socialPoster = social ? traer.socialCover(social) : ""
    Connections {
        target: root.social ? traer : null
        function onSocialCoverReady(code) {
            if (code === root.social) root.socialPoster = traer.socialCover(code)
        }
    }
    readonly property url image: social ? socialPoster : dy ? poster : bili.image
    // Keep the underlying file URL for playback and cache validation.
    readonly property url displayImage: {
        const path = String(image)
        const pos = path.lastIndexOf("/cache/")
        return social || pos < 0 ? image : "image://grim/poster/" + path.slice(pos+1)
    }
    property url poster
    property string watched
    BiliCover { id: bili; itemId: root.itemId; link: root.dy ? "" : root.link }
    function refresh() {
        if (watched !== dy) {
            if (watched) douyinCovers.watch(watched,false)
            watched=dy
            if (watched) douyinCovers.watch(watched,true)
        }
        poster=dy ? douyinCovers.local(dy) : ""
    }
    onDyChanged: refresh()
    Component.onCompleted: refresh()
    Component.onDestruction: if (watched && typeof douyinCovers !== "undefined" && douyinCovers) douyinCovers.watch(watched,false)
    Connections {
        target: root.dy ? douyinCovers : null
        function onCoverReady(id) { if (id===root.dy) root.refresh() }
        function onCatalogChanged() { root.refresh() }
    }
}
