import QtQuick

NetworkSource {
    readonly property var keys: Object.keys(nucleo.douyinFolders)
    readonly property int included: keys.filter(k => !nucleo.douyinFolders[k].hidden).length
    title: "抖音收藏夹"
    linked: included > 0
    status: (nucleo.douyinPaused ? "同步已暂停" : nucleo.douyinStatus ? nucleo.douyinStatus : "双向同步 · 已纳入 " + included + " / " + keys.length + " 个收藏夹")
    Boton {
        centrado: false
        texto: "抖音设置"
        onPulsado: { panelVinculos.cerrar(); ventana.abrirAjustes("douyin") }
    }
    Boton {
        centrado: false
        texto: "同步收藏夹"
        enabled: !nucleo.douyinBusy && !nucleo.douyinPaused
        activo: true
        onPulsado: nucleo.syncDouyin()
    }
}
