$ErrorActionPreference="Stop"
$dir=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("grim-prefs-"+[guid]::NewGuid()))
Copy-Item -LiteralPath $PSScriptRoot/../core/NetworkProgress.qml,$PSScriptRoot/BiliSettings.qml,$PSScriptRoot/../core/FolderScope.qml,$PSScriptRoot/../core/NetworkSource.qml,$PSScriptRoot/BiliSource.qml,$PSScriptRoot/../douyin/DouyinSettings.qml,$PSScriptRoot/../douyin/DouyinSource.qml -Destination $dir
Copy-Item -LiteralPath $PSScriptRoot/../../qml/Boton.qml,$PSScriptRoot/../../qml/Icono.qml,$PSScriptRoot/../../qml/iconos.js -Destination $dir
$env:QT_QPA_FONTDIR='C:/Windows/Fonts'
@'
import QtQuick
Window {
  id:win; width:760; height:900; visible:true
  property var ventana: ({pistas:{ocultar:()=>{},mostrar:()=>{}}})
  property var tema: ({fondo:Qt.rgba(0,0,0,1),panel:"black",realce:0.1,ejeY:"green",borde:"gray",seleccion:"blue",texto:"white",textoTenue:"gray",fuente:16,radio:4,hueco:8})
  property var biliModule: ({refresh:()=>{},loggedIn:true,folderTotal:9,folderCached:6,coverCount:18,coverTotal:42,notice:"",confirmed:"",coverWarning:"",offline:false,checking:false,cooling:false,backgroundPaused:false})
  property var biliSync: {
    const folders={}
    for(let i=0;i<36;++i) folders["id"+i]={title:"参考"+i,hidden:false,pending:false}
    folders.id0.remote="1";folders.id1.remote="2"
    return {readingFolder:"1",queuedFolders:["2"],pendingMoves:{BV1:{desired:{"1":false,"2":true},issued:["2"]}},biliEnabled:true,biliBusy:true,biliError:false,biliStatus:'核对收藏夹 · 已完成 2/4 · 参考',stageProgress:0.5,folders:folders,setFolders:changes=>{ savedCount=Object.keys(changes).length }}
  }
  property var nucleo: ({douyinFolders:biliSync.folders,douyinMoves:{"506":{from:"2",to:"1"}},douyinStatus:"",douyinPaused:false,douyinBusy:false,setDouyinFolders:changes=>{dySaved=Object.keys(changes).length}})
  property var douyinCovers: ({warning:"",total:8,cached:4,folderTotal:3,folderCached:2})
  NetworkProgress {id:indicator; platform:"bilibili"; available:page.width*0.6; height:36}
  BiliSettings {id:page; width:560}
  DouyinSettings {id:dy; width:page.width}
  BiliSource {id:bsrc; width:page.width}
  DouyinSource {id:dsrc; width:page.width}
  property int dySaved:0
  property int savedCount:0
  property int step:0
  Timer {interval:210;running:true;repeat:true;onTriggered:{
    const s=page.children[2], stack=s.children[0], flow=stack.children[3], list=stack.children[6]
    const bs=flow.children
    let valid=dy.children[1].count===36 && dsrc.included===36 && dsrc.height>40 && bsrc.height>40 && flow.height>0 && flow.y>=stack.children[2].y+stack.children[2].height && list.y>=flow.y+flow.height && list.count===36
    valid=valid && indicator.visible && indicator.width<=indicator.available && indicator.width>0
        && indicator.fraction===0.5 && indicator.covers==="封面 18/42"
        && indicator.status.includes("2/4") && indicator.summary.includes("本夹封面 6/9")
    indicator.toggleQueue()
    valid=valid && indicator.tasks.length===3 && indicator.tasks[1].title==="参考1" && indicator.tasks[2].info==="参考0  →  参考1"
    indicator.platform="local"
    valid=valid && !indicator.expanded
    valid=valid && !indicator.visible
    indicator.platform="index"
    valid=valid && !indicator.visible
    indicator.platform="douyin"
    valid=valid && indicator.visible && indicator.summary.includes("本夹封面 2/3") && indicator.summary.includes("全部封面 4/8")
    indicator.toggleQueue()
    valid=valid && indicator.tasks.length===1 && indicator.tasks[0].info==="参考1  →  参考0"
    indicator.platform="bilibili"
    for(let i=0;i<3;++i) {
      const b=bs[i]
      valid=valid && b.y>=0 && b.y+b.height<=flow.height && b.x+b.width<=flow.width
      for(let j=0;j<i;++j) valid=valid && (b.y>=bs[j].y+bs[j].height || b.x>=bs[j].x+bs[j].width)
    }
    if (step===1) {
      valid=valid && bs[2].enabled && s.count===18
      bs[2].pulsado()
      const ds=dy.children[1]
      ds.change(ds.ids.slice(0,7),true)
      ds.children[0].children[3].children[2].pulsado()
      valid=valid && savedCount===18 && dySaved===7 && ds.count===29
      ds.change(ds.ids,false)
    }
    win.contentItem.width=page.width
    const rows={}
    for(let j=0;j<40;j++) rows["BV"+j]={desired:{"1":false,"2":true},issued:[]}
    const old=biliSync
    biliSync=Object.assign({},old,{pendingMoves:rows})
    indicator.toggleQueue()
    const panel=win.contentItem.children.find(c=>c.z===10000).children.find(c=>c.objectName==="syncPanel")
    const tasks=panel.children.find(c=>c.objectName==="syncList")
    tasks.forceLayout()
    tasks.positionViewAtEnd()
    valid=valid && tasks.count===42 && tasks.contentY>0 && panel.width<=page.width && panel.height<=win.height
    indicator.toggleQueue()
    biliSync=old
    console.log("layout",page.width,flow.height,s.count,list.count,valid?"PASS":"FAIL")
    if(step===0){s.change(s.ids.slice(0,18),true);page.width=320}
    else if(step===1){page.width=440}
    else if(step===2){page.width=720}
    else Qt.quit()
    step++
  }}
}
'@ | Set-Content (Join-Path $dir Main.qml)
$qml=(Get-Command qml.exe -ErrorAction Stop).Source
$p=Start-Process -WindowStyle Hidden -FilePath $qml -ArgumentList @('-platform','offscreen',('"{0}"' -f (Join-Path $dir Main.qml))) -RedirectStandardError (Join-Path $dir err.log) -RedirectStandardOutput (Join-Path $dir out.log) -PassThru
if (!$p.WaitForExit(10000)) { throw 'Qt test timeout' }
$lines=Get-Content (Join-Path $dir err.log),(Join-Path $dir out.log)
$lines
if ($p.ExitCode -ne 0 -or @($lines -match 'layout .* PASS').Count -ne 4 -or ($lines -match 'Cannot specify anchors|layout .* FAIL|Unable to assign|TypeError|ReferenceError')) {throw 'Layout regression'}

