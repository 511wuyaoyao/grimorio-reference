import QtQuick

NetworkSource {
    title: "B 站收藏夹"
    linked: biliSync.biliEnabled
    failed: biliSync.biliError
    status: biliSync.biliStatus || (linked ? "已启用双向同步" : "同步会修改 B 站收藏，本地素材不会上传")
    Boton {
        centrado: false
        texto: "B 站设置"
        visible: Qt.platform.os === "windows"
        onPulsado: { panelVinculos.cerrar(); ventana.abrirAjustes("bilibili") }
    }
    Boton {
        centrado: false
        texto: biliSync.biliBusy ? "同步中…" : biliSync.biliEnabled ? "立即同步" : "关联并双向同步"
        activo: true
        enabled: !biliSync.biliBusy && !biliModule.offline && !biliModule.backgroundPaused
        pista: "同步会修改 B 站收藏，本地素材不会上传"
        onPulsado: biliSync.activarBili(true)
    }
    Boton {
        centrado: false
        visible: biliSync.biliEnabled
        texto: "暂停"
        pista: "停止双向同步，保留本地内容和收藏夹映射"
        onPulsado: biliSync.activarBili(false)
    }
}
