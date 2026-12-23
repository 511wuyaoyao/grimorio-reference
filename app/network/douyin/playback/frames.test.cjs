const assert=require("node:assert/strict")
const vm=require("node:vm")
const source=require("node:fs").readFileSync(__dirname+"/media.js","utf8")
const id="7000000000000000003"
const listeners={},events={},messages=[]
let tick,copies=0
const video={
    currentSrc:"blob:https://www.douyin.com/test",readyState:4,videoWidth:1920,
    currentTime:0,duration:80,isConnected:true,paused:false,closest:()=>({}),
    getBoundingClientRect:()=>({}),pause(){this.paused=true},async play(){this.paused=false},
    addEventListener(name,fn){(events[name]??=[]).push(fn)},
    requestVideoFrameCallback(fn){tick=fn}
}
const page={URL,location:{origin:"https://www.douyin.com",pathname:"/video/"+id},
    document:{body:{innerText:""},querySelectorAll:()=>[video]},
    chrome:{webview:{addEventListener:(name,fn)=>listeners[name]=fn,postMessage:m=>messages.push(m)}},
    VideoFrame:class{
        format="NV12";visibleRect={width:1920,height:1064};colorSpace={matrix:"bt709"}
        allocationSize(){return 3064320}
        async copyTo(){copies++}
        close(){}
    }}
const run=vm.runInNewContext(source,page)
const command=opts=>listeners.message({data:{dyFrames:id,...opts}})
async function test(){
    video.mediaKeys={}
    assert.equal(run({id})[0],"browserOnly")
    video.mediaKeys=null
    video.paused=false
    assert.equal(run({id})[0],"frames")
    listeners.sharedbufferreceived({additionalData:{dyFrames:id},getBuffer:()=>new ArrayBuffer(3064320)})
    await new Promise(resolve=>setImmediate(resolve))
    assert.equal(messages[0].format,"NV12")
    tick();tick()
    assert.equal(copies,1)
    command({ack:true})
    await new Promise(resolve=>setImmediate(resolve))
    assert.equal(copies,2)
    command({play:true,volume:0.4,muted:false,loop:true,rate:1.5})
    assert.equal(video.paused,false)
    assert.equal(video.playbackRate,1.5)
    assert.equal(video.volume,0.4)
    command({dyFrames:"wrong",seek:15000})
    assert.equal(video.currentTime,0)
    command({play:false,seek:10000})
    events.seeked.forEach(fn=>fn())
    assert.equal(messages.at(-1).ms,10000)
    assert.equal(messages.at(-1).playing,false)
    page.location.pathname="/video/1234567890123456789"
    tick()
    assert.equal(messages.at(-1).error,true)
    assert.equal(copies,2)
    console.log("Douyin shared frames, controls and item isolation passed")
}
test().catch(err=>{console.error(err);process.exitCode=1})
