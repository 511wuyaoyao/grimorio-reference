// Offline probes for DOM wakeup, stale links and a short final HTTP range.
const assert=require("node:assert/strict")
const fs=require("node:fs")
const vm=require("node:vm")
const id="7000000000000000001"
const url="https://v.douyinvod.com/sample"
const calls=[], listeners=new Map()
let mutation, disconnected=false, videos=[]
const ctx={URL,AbortSignal,innerHeight:600,innerWidth:800,
 location:{origin:"https://www.douyin.com",pathname:"/video/"+id},
 chrome:{webview:{postMessage:m=>calls.push(m)}},
 document:{body:{innerText:""},querySelectorAll:()=>videos,
  addEventListener:(k,fn)=>listeners.set(k,fn),removeEventListener:k=>listeners.delete(k)},
 MutationObserver:class{constructor(fn){mutation=fn}observe(){} disconnect(){disconnected=true}},
 setTimeout:fn=>fn(),
 fetch:async()=>({status:206,headers:{get:()=>"bytes 0-2/3"},arrayBuffer:async()=>new Uint8Array([97,98,99]).buffer})
}
const source=f=>fs.readFileSync(__dirname+"/../"+f+"/playback/media.js","utf8")
vm.createContext(ctx)
vm.runInContext('Uint8Array.prototype.toBase64=function(){return this.length===3?"YWJj":""}',ctx)
const run=vm.runInContext(source("douyin"),ctx)
assert.equal(run({id}).length,0)
assert.equal(listeners.size,5)
mutation([{target:{matches:()=>true},addedNodes:[]}])
assert.equal(calls.pop().mediaWake,id)
videos=[{src:url,readyState:0,pause(){},getBoundingClientRect:()=>({width:200,height:300,left:0,right:200,top:0,bottom:300})}]
assert.equal(run({id})[1],url)
assert(disconnected && listeners.size===1)
const next="7000000000000000002"
ctx.history={replaceState:(s,t,path)=>ctx.location.pathname=path}
ctx.PopStateEvent=class{}
ctx.dispatchEvent=()=>{}
let unloaded=0
ctx.document.documentElement={style:{setProperty(k,v){this[k]=v},removeProperty(k){delete this[k]}}}
Object.assign(videos[0],{removeAttribute(k){delete this[k]},querySelectorAll:()=>[],load(){unloaded++}})
assert.equal(run({id,rest:true})[0],"paused")
assert.equal(unloaded,1)
assert.equal(ctx.document.documentElement.style.visibility,"hidden")
assert.equal(run({id,next})[0],"switch")
assert.equal(ctx.document.documentElement.style.visibility,undefined)
videos[0].src=url
assert.equal(run({id}).length,0)
const switched={id:next,switched:true}
videos[0].closest=selector=>selector.includes(next)?{}:null
assert.equal(run(switched).length,0) // old URL under new DOM
videos[0].src=url+"new"
videos[0].closest=()=>null
assert.equal(run(switched).length,0) // unconfirmed identity
videos[0].closest=selector=>selector.includes(next)?{}:null
assert.equal(run(switched)[1],url+"new")
videos[0].src="blob:https://www.douyin.com/local"
videos[0].readyState=3
videos[0].videoWidth=1920
assert.equal(run(switched)[0],"browserOnly")
ctx.location.pathname="/video/"+id
ctx.document.body.innerText="请完成验证"
assert.equal(run({id,cached:true})[0],"restricted")
ctx.document.body.innerText=""
run({id,chunk:"a",url,start:0,end:262143})
setImmediate(async()=>{
 assert.equal(calls.pop(),"GRM1:a:3:YWJj")
 ctx.location.origin="https://api.bilibili.com"
 const bili=vm.runInContext(source("bilibili"),ctx)
 await bili({range:{url:"https://v.bilivideo.com/test",id:2,start:0,end:262143}})
 assert.equal(calls.pop(),"GRM1:2:3:YWJj")
 console.log("Media events, cached restriction and short heads passed")
})
