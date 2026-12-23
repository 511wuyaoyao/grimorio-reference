import QtQuick

Column {
    id: page
    objectName: "biliSettings"
    signal manageFolders()
    spacing: tema.hueco * 1.6
    readonly property real pad: tema.hueco * 1.35
    readonly property color success: tema.fondo.hslLightness > 0.5 ? Qt.darker(tema.ejeY,1.8) : tema.ejeY
    Component.onCompleted: biliModule.refresh()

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
        Item {
            width: parent.width
            height: Math.max(accountName.height,controls.height)
            Heading {
                id: accountName
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - controls.width - tema.hueco
                text: biliModule.account || "B 站账号"
            }
            Row {
                id: controls
                anchors.right: parent.right
                spacing: tema.hueco * 0.65
                Rectangle {
                    objectName: "biliLoggedIn"
                    visible: biliModule.loggedIn
                    height: refresh.height
                    width: label.width + tema.hueco * 2
                    radius: tema.radio
                    color: Qt.alpha(page.success,0.13)
                    border.color: Qt.alpha(page.success,0.45)
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: "✓  已登录"
                        color: page.success
                        font.pixelSize: tema.fuente * 0.94
                        font.weight: Font.DemiBold
                    }
                }
                Boton {
                    objectName: "biliLogin"
                    visible: !biliModule.loggedIn
                    enabled: !biliModule.offline && !biliModule.cooling
                    texto: "登录 B 站"
                    onPulsado: biliModule.login()
                }
                Boton {
                    id: refresh
                    texto: biliModule.checking ? "检查中…" : "刷新状态"
                    enabled: !biliModule.offline && !biliModule.checking && !biliModule.cooling
                    opacity: enabled ? 1 : 0.5
                    onPulsado: biliModule.refresh()
                }
            }
        }
        Note {
            text: "收藏夹同步与播放共用此账号，登录仅在本机生效。"
        }
        Note {
            visible: text.length > 0
            text: biliModule.notice
            color: tema.texto
        }
    }
    Section {
        Heading { text: "网络与同步" }
        Flow {
            width: parent.width
            spacing: tema.hueco
            Boton {
                centrado: false
                texto: biliModule.offline ? "退出离线模式" : "离线模式"
                activo: biliModule.offline
                onPulsado: biliModule.offline = !biliModule.offline
            }
            Boton {
                centrado: false
                texto: biliModule.backgroundPaused ? "恢复后台任务" : "暂停后台任务"
                activo: biliModule.backgroundPaused
                enabled: !biliModule.offline
                onPulsado: biliModule.backgroundPaused = !biliModule.backgroundPaused
            }
        }
        Note { text: biliModule.offline ? "已停止新的在线请求，可浏览本地收藏和封面。" :
            biliModule.backgroundPaused ? "同步和封面已暂停，仍可在线播放。" : "播放优先，后台分批同步收藏和补齐封面。" }
        Note { text: "同步 · " + (biliSync.biliStatus || (biliSync.biliEnabled ? "等待同步" : "未启用")) }
        Note { visible: !!biliModule.confirmed; text: "账号上次确认  " + biliModule.confirmed }
    }
    FolderScope {
        width: page.width
        folders: biliSync.folders
        syncing: biliSync.biliBusy
        description: "取消勾选后停止同步，并隐藏该夹和它独有的视频。其他已选收藏夹或索引中的视频仍保留。不会取消 B 站收藏。"
        emptyText: "关联 B 站并同步目录后，可在这里选择参考收藏夹。"
        onSave: changes => biliSync.setFolders(changes)
    }
    Section {
        Heading { text: "默认播放器" }
        Flow {
            width: parent.width
            spacing: tema.hueco
            Boton {
                texto: "官方播放 · 记录历史"
                activo: biliModule.officialPlayback
                onPulsado: biliModule.officialPlayback = true
            }
            Boton {
                texto: "原生直连"
                activo: !biliModule.officialPlayback
                onPulsado: biliModule.officialPlayback = false
            }
        }
        Note { text: "两种模式共用 Grimorio 控制栏。官方播放的观看历史和清晰度由 B 站管理，直连播放不提交历史。" }
    }
    Section {
        Heading { text: "原生播放器默认清晰度" }
        Flow {
            width: parent.width
            spacing: tema.hueco * 0.55
            Repeater {
                model: [{n:"最高可用",q:0},{n:"4K",q:120},{n:"1080P 60",q:116},
                        {n:"1080P",q:80},{n:"720P",q:64},{n:"480P",q:32},{n:"360P",q:16}]
                delegate: Boton {
                    required property var modelData
                    centrado: false
                    texto: modelData.n
                    activo: biliModule.quality === modelData.q
                    onPulsado: biliModule.quality = modelData.q
                }
            }
        }
        Note { text: "下次打开视频时生效。播放中可以单独切换画质。" }
    }
    Section {
        Item {
            width: parent.width
            height: Math.max(cacheTitle.height,manage.height)
            Heading {
                id: cacheTitle
                width: parent.width - manage.width - tema.hueco
                anchors.verticalCenter: parent.verticalCenter
                text: "封面缓存  " + biliModule.coverCount + " / " + biliModule.coverTotal
            }
            Boton {
                id: manage
                anchors.right: parent.right
                texto: "管理关联收藏夹"
                onPulsado: page.manageFolders()
            }
        }
        Note { text: "优先显示本地封面。空闲时补齐缺图，图片和地址随素材库同步。视频仅在播放时缓冲。" }
        Note { visible: !!biliModule.coverWarning; text: biliModule.coverWarning }
    }
}
