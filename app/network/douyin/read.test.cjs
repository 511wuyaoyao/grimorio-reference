const assert=require("node:assert/strict")
const vm=require("node:vm")
const src=require("node:fs").readFileSync(__dirname+"/read.js","utf8")
const messages=[],requests=[]
const body='{"status_code":0,"collects_list":[{"collects_id":7531234567890123456}]}'
let status=200
const ctx={location:{origin:"https://www.douyin.com",pathname:"/user/self"},
    document:{body:{innerText:""},readyState:"complete",querySelector:()=>null},
    window:{chrome:{webview:{postMessage:m=>messages.push(m)}}},URL,AbortController,setTimeout,clearTimeout,
    fetch:async(url,options)=>{
        requests.push({url:new URL(url),options})
        return {ok:status===200,status,headers:{get:()=>null},text:async()=>body}
    }}
const read=vm.runInNewContext(src,ctx)
const wait=()=>new Promise(resolve=>setImmediate(resolve))
async function test(){
    const args={read:"1",cursor:"0",id:""}
    assert.equal(read(args)[0],"started")
    await wait()
    assert.equal(requests[0].url.pathname,"/aweme/v1/web/collects/list/")
    assert.equal(requests[0].options.mode,"same-origin")
    assert.equal(messages[0].body,body)
    const id="7531234567890123456"
    read({...args,id,cursor:"20"})
    await wait()
    assert.equal(requests[1].url.searchParams.get("collects_id"),id)
    assert.equal(requests[1].url.searchParams.get("cursor"),"20")
    assert.equal(requests[1].url.pathname,"/aweme/v1/web/collects/video/list/")
    status=429
    read(args)
    await wait()
    assert.equal(messages.at(-1).status,429)
    ctx.document.querySelector=()=>({innerText:"扫码登录"})
    assert.equal(read(args)[0],"login")
    ctx.document.querySelector=()=>({innerText:""})
    assert.equal(read({checkLogin:true})[0],"ready")
    ctx.document.body.innerText="安全验证"
    assert.equal(read(args)[0],"restricted")
    ctx.location.origin="https://example.org"
    assert.equal(read(args)[0],"wait")
    assert.equal(requests.length,3)
    ctx.location.origin="https://www.douyin.com"
    ctx.document.body.innerText=""
    ctx.fetch=async()=>{throw new TypeError("simulated")}
    read(args)
    await wait()
    assert.equal(messages.at(-1).failure,"fetch")
    ctx.setTimeout=fn=>{fn();return 0}
    read(args)
    await wait()
    assert.equal(messages.at(-1).failure,"timeout")
    console.log("Mock directory, works, login and restriction OK")
}
test().catch(e=>{console.error(e);process.exitCode=1})
