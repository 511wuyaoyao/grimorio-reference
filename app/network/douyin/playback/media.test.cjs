const assert=require("node:assert/strict")
const vm=require("node:vm")
const src=require("node:fs").readFileSync(__dirname+"/media.js","utf8")
const url="https://v11-weba.douyinvod.com/clip.mp4"
const id="7000000000000000004"
let paused=0,video={videoWidth:720,currentSrc:url,readyState:2,paused:false,
    getBoundingClientRect:()=>({left:0,top:0,bottom:800,right:400,width:400,height:800}),pause(){paused++}}
let videos=[video], reply, requests=0
const ctx={URL,innerHeight:900,innerWidth:1000,AbortSignal,
    location:{origin:"https://www.douyin.com",pathname:"/video/"+id},
    document:{body:{innerText:""},querySelectorAll:()=>videos},
    chrome:{webview:{postMessage:o=>reply=o}},
    FileReader:class{readAsDataURL(){this.result="data:video/mp4;base64,AA==";this.onload()}},
    fetch:async (_,o)=>{requests++;assert.equal(o.headers.Range,"bytes=0-0")
        return {status:206,headers:{get:()=>"bytes 0-0/1234"},blob:async()=>({size:1})}}}
const run=vm.runInNewContext(src,ctx)
assert.equal(run({id:"1"}).length,0)
videos.push(video)
assert.equal(run({id}).length,0)
videos.pop()
assert.equal(run({id})[1],url)
assert.equal(paused,1)
video.readyState=0
video.videoWidth=0
assert.equal(run({id})[1],url)
assert.equal(run({id,cached:true})[0],"cached")
video.readyState=2
video.videoWidth=720
ctx.location.pathname="/note/"+id
const track={clientWidth:0,currentSrc:"https://lf9-music-east.douyinstatic.com/clip",pause(){}}
video.closest=()=>({querySelectorAll:()=>[video,track]})
video.muted=true
const motion=run({id})
assert.equal(motion[1],url)
assert.equal(motion[3],track.currentSrc)
assert.equal(motion[4],true)
assert.equal(run({id:"42"}).length,0)
videos=[]
assert.equal(run({id}).length,0)
videos=[video]
const clip2={...video,currentSrc:"https://v11-weba.douyinvod.com/second.mp4"}
const album=[video,null,clip2].map(v=>({
    querySelector:type=>type==="video"?v:{currentSrc:"https://p3.douyinpic.com/test.webp"},
    querySelectorAll:()=>v?[v]:[]
}))
ctx.document.querySelector=()=>({querySelectorAll:s=>s===".dySwiperSlide"?album:[track]})
assert.equal(run({id,index:0})[1],url)
assert.equal(run({id,index:1,settled:true})[0],"image")
assert.equal(run({id,index:2})[1],clip2.currentSrc)
assert.equal(run({id,index:2})[5],3)
assert.equal(run({id,index:3}).length,0)
assert.equal(run({id,index:0})[1],url)
clip2.src=clip2.currentSrc
clip2.currentSrc=""
clip2.readyState=0
clip2.videoWidth=0
assert.equal(run({id,index:2})[1],clip2.src)
clip2.src="https://invalid.example/video.mp4"
assert.equal(run({id,index:2}).length,0)
let tracks=[]
ctx.document.querySelector=()=>({querySelectorAll:()=>tracks})
assert.equal(run({id,musicOnly:true})[0],"")
const late={tagName:"AUDIO",clientWidth:200,src:track.currentSrc,pause(){}}
tracks=[late,track]
assert.equal(run({id,musicOnly:true})[0],track.currentSrc)
tracks.push({...late,src:late.src+"2"})
assert.equal(run({id,musicOnly:true})[0],"")
tracks=[{...late,src:"https://invalid.example/audio"}]
assert.equal(run({id,musicOnly:true})[0],"")
delete ctx.document.querySelector
video.currentSrc="https://v.douyinvod.com.invalid/test"
assert.equal(run({id}).length,0)
const plan={chunk:"one",start:0,end:0,url,id}
assert.equal(run({...plan,end:2097152}).length,0)
assert.equal(run({...plan,url:video.currentSrc}).length,0)
assert.equal(run(plan)[0],"started")
ctx.document.body.innerText="请完成验证"
assert.equal(run(plan)[0],"restricted")
setImmediate(()=>{
    assert.equal(reply,"GRM1:one:1234:AA==")
    assert.equal(requests,1)
    console.log("Douyin video routing, source selection, range and restriction checks passed")
})
