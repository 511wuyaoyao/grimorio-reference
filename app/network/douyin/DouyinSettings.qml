import QtQuick

Column {
    id: page
    signal manageFolders()
    spacing: tema.hueco * 1.6
    readonly property real pad: tema.hueco * 1.35
    component Section: Rectangle {
        default property alias content: stack.data
        width: page.width
        height: stack.height + page.pad * 2
        color: tema.fondo
        border.color: tema.borde
        radius: tema.radio * 1.5
        Column {
            id: stack
            x: page.pad
            y: page.pad
            width: parent.width - page.pad * 2
            spacing: tema.hueco
        }
    }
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

    Section {
        Heading { text: "抖音账号与播放" }
        Note { text: "在抖音网页中登录，等目录出现后勾选要同步的收藏夹。同步期间请保持窗口打开。" }
        Flow {
            width: parent.width
            spacing: tema.hueco
            Boton {
                centrado: false
                activo: true
                enabled: !nucleo.douyinBusy && !nucleo.douyinPaused
                texto: nucleo.douyinBusy ? "处理中…" : "登录并同步收藏夹"
                onPulsado: nucleo.syncDouyin()
            }
            Boton {
                centrado: false
                enabled: !nucleo.douyinBusy
                texto: nucleo.douyinPaused ? "恢复同步" : "暂停同步"
                onPulsado: nucleo.douyinPaused = !nucleo.douyinPaused
            }
            Boton { centrado: false; texto: "管理关联收藏夹"; onPulsado: page.manageFolders() }
        }
        Note { text: "在两个已绑定的抖音收藏夹之间移动作品会写回真实账号。只想分类时，请添加到索引。" }
        Note { text: "每小时检查已启用的收藏夹，优先读取新增作品。每 24 小时复核全部分页，手动同步也会完整读取。" }
        Note { text: Qt.platform.os === "windows" ? "已缓存封面 " + douyinCovers.cached + " / " + douyinCovers.total + " · 空闲时自动补齐" : "" }
        Note { visible: text.length > 0; text: Qt.platform.os === "windows" ? douyinCovers.warning : "" }
        Note { visible: text.length > 0; text: nucleo.douyinStatus; color: tema.texto }
    }
    Section {
        Heading { text: "默认清晰度" }
        Flow {
            width: parent.width
            spacing: tema.hueco * 0.55
            Repeater {
                model: [0,2160,1440,1080,720,540,480,360,-1]
                delegate: Boton {
                    required property int modelData
                    objectName: "douyin-quality-" + modelData
                    centrado: false
                    texto: modelData === 0 ? "最高可用" : modelData === -1 ? "智能" :
                           modelData === 2160 ? "4K" : modelData === 1440 ? "2K" : modelData + "P"
                    activo: nativeDouyin.quality === modelData
                    onPulsado: nativeDouyin.quality = modelData
                }
            }
        }
        Note { text: "下次打开普通视频时生效。优先选择不超过指定清晰度的最高档。可选画质取决于作品和抖音登录状态。图集沿用网页画质。" }
    }
    FolderScope {
        width: page.width
        folders: nucleo.douyinFolders
        syncing: nucleo.douyinBusy
        description: "取消勾选后隐藏该夹和它独有的作品。其他可见收藏夹或索引中的作品仍保留。"
        emptyText: "点击「登录并同步收藏夹」读取抖音目录。"
        onSave: changes => nucleo.setDouyinFolders(changes)
    }
}
