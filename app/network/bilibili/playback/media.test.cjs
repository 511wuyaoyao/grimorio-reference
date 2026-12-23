// Offline regression tests. Only synthetic WebView responses are used.
const fs = require("node:fs")
const assert = require("node:assert/strict")
const vm = require("node:vm")
const script = fs.readFileSync(__dirname + "/media.js","utf8")
const bv = "BV1Test00003"
const pic = "https://i0.hdslb.com/test.jpg"
async function run(plan, replies, decision="allow", body="") {
    const calls = [], messages = []
    const action = vm.runInNewContext(script, {
        location:{origin:"https://api.bilibili.com"},
        document:{body:{innerText:body}},
        chrome:{webview:{addEventListener(_,fn){this.fn=fn},removeEventListener(){},postMessage(m){if(m.permit)this.fn({data:{decision}});else messages.push(JSON.parse(JSON.stringify(m)))}}},
        URL, URLSearchParams, AbortSignal,
        fetch:async (url,options)=>{
            calls.push({url,options})
            const result = replies.shift()
            if (result?.status===206) return result
            if (typeof result === "number") return {ok:false,status:result,headers:{get:()=>result===429?"9000":null}}
            return {ok:true,json:async()=>result}
        }
    })
    await action(plan)
    if(messages[0]?.view) messages.shift()
    assert.equal(messages.length,1)
    return {answer:messages[0],calls}
}
const ok = data=>({code:0,data})
async function main() {
    const account=await run({},[ok({isLogin:true,mid:123,uname:"test",vipStatus:1})])
    assert.equal(account.answer.profile,"123/1")
    assert.equal(account.calls[0].options.credentials,"same-origin")
    assert.equal((await run({},[{code:-101}])).answer.loginRequired,true)
    const range={range:{url:"https://test.bilivideo.com/stream",start:20,end:29,id:1}}
    const malformed={status:206,headers:{get:()=>"bytes 21-30/100"}}
    assert.equal((await run(range,[malformed])).answer.error,416)
    assert.equal((await run(range,[{status:206,headers:{get:()=>null}}])).answer.error,416)
    for (const status of [403,412,429]) assert.equal((await run(range,[status])).answer.pause,true)
    const plan={bvid:bv,part:2}
    const view=ok({bvid:bv,pages:[{cid:11},{cid:22}],pic})
    const track={id:120,width:3840,height:2160,frameRate:"60000/1001",codecs:"avc1",baseUrl:"video"}
    const dash={video:[{...track,id:80,width:1920,height:1080,frameRate:"30"},track,{...track,codecs:"hev1"}],
        audio:[{codecs:"mp4a",base_url:"audio"}]}
    const cached=await run({...plan,view:view.data},[ok({dash})])
    assert.equal(cached.calls.length,1)
    assert.match(cached.calls[0].url,/cid=22/)
    const playback=await run(plan,[view,ok({dash})])
    assert.match(playback.calls[1].url,/cid=22/)
    assert.deepEqual(playback.answer.choices.map(t=>t.id),[120,80])
    assert.equal(playback.answer.choices[0].label,"3840×2160 · 60 fps")
    assert.equal(playback.answer.pic,pic)
    assert.equal(playback.answer.audio,"audio")
    assert.equal((await run(plan,[view,ok({dash,is_preview:1})])).answer.unavailable,true)
    assert.equal((await run(plan,[view,ok({dash,is_drm:1})])).answer.unavailable,true)
    assert.equal((await run(plan,[],"deny")).calls.length,0)
    assert.equal((await run(plan,[429])).answer.retryAfter,"9000")
    const rejected=await run({},[],"allow",JSON.stringify({code:-352}))
    assert.equal(rejected.answer.pause,true)
    assert.equal(rejected.calls.length,0)
    const limited=await run(plan,[412])
    assert.equal(limited.answer.pause,true)
    assert.equal(limited.calls.length,1)
    const old=await run({covers:{[bv]:"12"}},[ok([{id:12,cover:pic},{id:99,cover:"ignore"}])])
    assert.deepEqual(old.answer.covers,{[bv]:pic})
    assert.match(old.calls[0].url,/resources=12%3A2/)
    assert.equal(old.calls[0].options.credentials,"same-origin")
    assert.deepEqual((await run({covers:{[bv]:""}},[view])).answer.covers,{[bv]:pic})
    assert.equal((await run({covers:{[bv]:"12"}},[429])).answer.pause,true)
    console.log("Bili playback, account and cover tests passed")
}
main().catch(e=>{console.error(e);process.exitCode=1})
