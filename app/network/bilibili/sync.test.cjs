const assert = require("node:assert/strict")
const vm = require("node:vm")
const source = require("node:fs").readFileSync(__dirname + "/sync.js","utf8")
const bv = "BV1xx411c7mD"
async function run(mode, plan = {}) {
    const progress = [], writes = [], checkpoints = [], calls = [], delays = []
    let message
    const f = {id:1, mid:23, title:"A", media_count:1, attr:1, intro:"original", cover:"cover"}
    const count = mode === "batch" || mode === "interrupt" ? 21 : 1
    f.media_count = mode === "filtered" ? 478 : count
    const job = vm.runInNewContext(source, {
        location:{origin:"https://api.bilibili.com"},
        window:{chrome:{webview:{
            addEventListener(_,fn){this.listener=fn},
            removeEventListener(){this.listener=null},
            postMessage(m){
            if(m.permit) return this.listener({data:{granted:true,...(mode==="refocus" && progress.length ? {focus:"3"} : {})}})
            const data = JSON.parse(JSON.stringify(m))
            if(data.checkpoint) checkpoints.push(data.checkpoint)
            else if(data.progress) progress.push(data)
            else message = data
        }}}},
        document:{body:{innerText:JSON.stringify(mode==="navRejected"?{code:-412}:{code:0,data:{mid:23,isLogin:true}})},cookie:"bili_jct=test"}, URLSearchParams, setTimeout:(fn,ms)=>{ delays.push(ms); fn() },
        fetch:async (url, opts)=>{
            calls.push(url)
            if (mode==="limited") return {ok:false,status:412}
            if (mode==="offline") throw Error("offline")
            let data
            if (opts.method==="POST") {
                writes.push([url,Object.fromEntries(opts.body)])
                if(mode==="fail") return {ok:true,json:async()=>({code:-403,message:"failed"})}
            } else if(url.includes("/nav?")) data = {isLogin:mode!=="logout",mid:23}
            else if(url.includes("/list-all") && mode==="refocus") data={count:3,list:[f,{...f,id:2,title:"B"},{...f,id:3,title:"C"}]}
            else if(url.includes("/list-all") && mode==="noFolders") data={count:0,list:[]}
            else if(url.includes("/list-all") && mode==="shortDir") data={count:2,list:[f]}
            else if(url.includes("/list-all")) data = mode==="shared" || (mode==="unstable" && calls.filter(x=>x.includes("/list-all")).length===2) ? {count:2,list:[f,{...f,id:2,title:"B"}]} : {count:1,list:[f]}
            else if(url.includes("/resource/ids?")) {
                const item={id:4,type:2,bvid:bv}
                data=Array.from({length:count},(_,i)=>i?{id:i+4,type:2}:item)
                if(mode==="repeat") data.push(item)
                if(mode==="broken") data=null
                if(mode==="empty") data=[]
            } else if(url.includes("/resource/infos?")) {
                const query = new URL(url,"https://api.bilibili.com").searchParams
                const ids=query.get("resources").split(",")
                if(mode==="interrupt" && ids.length===1) return {ok:false,status:429}
                data=ids.map(k=>{
                    const [id,type]=k.split(":").map(Number)
                    return {id,type,bvid:id===4?bv:"BV"+String(id).padStart(10,"0"),title:"film",attr:mode==="invalid"?1:0}
                })
            } else if(url.includes("/view?")) data={aid:4,bvid:bv}
            else if(url.includes("/folder/info")) data=f
            else throw Error(url)
            return {ok:true,json:async()=>({code:0,data})}
        }
    })
    await job(plan)
    return {message,writes,calls,checkpoints,delays,progress}
}
;(async()=>{
    const plan={uid:"23", actions:[
        {kind:"membership",bv,add:["2"],del:["1"]},
        {kind:"rename",id:"1",old:"A",title:"B"},
        {kind:"create",title:"C"}
    ]}
    const prior={bound:"23",previous:{1:{checked_ms:Date.now(),reported:1},2:{}},auto:true}
    const quick=await run("shared",{...prior,refresh:"1",focus:"2"})
    assert.equal(quick.message.snapshot.refresh,"1")
    assert.equal(quick.message.snapshot.targets,undefined)
    assert.deepEqual(quick.calls.filter(x=>x.includes("/resource/ids?")),["/x/v3/fav/resource/ids?media_id=1"])
    assert.equal(quick.message.snapshot.folders.find(f=>f.id==="2").skip,true)
    assert.ok((await run("shared",{...prior,refresh:"2",excluded:["2"]})).message.error)
    const filteredFolders=await run("shared",{...prior,auto:false,excluded:["1"]})
    assert.deepEqual(filteredFolders.calls.filter(x=>x.includes("/resource/ids?")),["/x/v3/fav/resource/ids?media_id=2"])
    assert.equal(filteredFolders.message.snapshot.folders.find(f=>f.id==="1").skip,true)
    assert.ok((await run("shared",{...prior,targets:["1"],excluded:["1"]})).message.error)
    const focused=await run("shared",{...prior,targets:["2"]})
    assert.deepEqual(focused.message.snapshot.targets,["2"])
    assert.deepEqual(focused.calls.filter(x=>x.includes("/resource/ids?")),["/x/v3/fav/resource/ids?media_id=2"])
    assert.equal(focused.message.snapshot.folders.find(f=>f.id==="1").skip,true)
    const move=await run("ok",{uid:"23",actions:[plan.actions[0]],confirmedAids:focused.message.confirmedAids})
    assert.equal(move.writes[0][1].rid,"4")
    assert.equal(move.calls.some(x=>x.includes("/view?")),false)
    const changedThird=await run("refocus",{bound:"23",targets:["1","2"],previous:{1:{},2:{},3:{checked_ms:1,reported:0}}})
    assert.equal(changedThird.message.snapshot.folders.find(f=>f.id==="3").skip,undefined)
    const gone=await run("ok",{...prior,targets:["2"]})
    assert.ok(gone.message.error)
    assert.equal(gone.writes.length,0)
    const deletion=await run("ok",prior)
    assert.deepEqual(deletion.message.snapshot.removed,["2"])
    assert.equal(deletion.calls.filter(x=>x.includes("/list-all")).length,2)
    assert.equal(deletion.writes.length,0)
    for (const mode of ["unstable","noFolders","shortDir"]) {
        const aborted=await run(mode,prior)
        assert.ok(aborted.message.error && !aborted.message.snapshot)
        assert.equal(aborted.writes.length,0)
    }
    const first=await run("ok")
    assert.deepEqual(first.message.snapshot,{uid:"23", folders:[{id:"1",title:"A",reported:1,videos:{[bv]:"film"}}]})
    assert.equal((await run("limited")).message.pause,true)
    const filtered = (await run("filtered")).message.snapshot.folders[0]
    assert.equal(filtered.missing,477)
    assert.equal(filtered.videos[bv],"film")
    const invalid=(await run("invalid")).message.snapshot.folders[0]
    assert.equal(invalid.missing,1)
    assert.deepEqual(invalid.unavailable,[bv])
    assert.equal((await run("empty")).message.snapshot.folders[0].missing,1)
    for(const mode of ["offline","broken","repeat","logout"]) assert.ok((await run(mode)).message.error)
    const reordered=await run("refocus")
    assert.deepEqual(reordered.progress.filter(s=>!s.details).map(s=>s.upcoming),[["2","3"],["2"],[]])
    assert.deepEqual(reordered.progress.filter(s=>!s.details).map(s=>s.folderTitle),["A","C","B"])
    const shared=await run("shared")
    assert.equal(shared.message.snapshot.folders.length,2)
    assert.equal(shared.calls.filter(u=>u.includes("/infos?")).length,1)
    const directory=await run("shared",{auto:true,directoryOnly:true})
    assert.ok(directory.message.more && directory.message.snapshot.folders.every(f=>f.skip))
    assert.equal(directory.calls.length,2)
    const previous={1:{checked_ms:Date.now(),reported:1},2:{checked_ms:Date.now()-1000000,reported:1}}
    const fresh=await run("shared",{auto:true,previous})
    assert.equal(fresh.calls.length,2)
    const focus=await run("shared",{auto:true,previous,focus:"2"})
    assert.equal(focus.calls.filter(u=>u.includes("/ids?")).length,1)
    assert.equal(focus.message.snapshot.folders[0].id,"2")
    previous[1].reported=0
    const changed=await run("shared",{auto:true,previous})
    assert.equal(changed.message.snapshot.folders[0].id,"1")
    previous[1].reported=1
    previous[2].checked_ms=Date.now()-8*86400000
    const deep=await run("shared",{auto:true,previous})
    assert.equal(deep.message.snapshot.folders[0].id,"2")
    const nav=await run("ok",{navigation:true})
    assert.equal(nav.calls.filter(u=>u.includes("/nav?")).length,0)
    const limitedNav=await run("navRejected",{navigation:true})
    assert.equal(limitedNav.calls.length,0)
    assert.equal(limitedNav.message.pause,true)
    const steps=(await run("batch")).progress
    assert.deepEqual(steps[0],{progress:1,total:1,folderTitle:"A",folderId:"1",upcoming:[]})
    assert.deepEqual(steps.slice(1).map(s=>[s.completed,s.videos]),[[0,21],[20,21]])
    assert.deepEqual(shared.progress.filter(s=>!s.details).map(s=>s.folderTitle),["A","B"])
    const warm=await run("shared",{cache:first.checkpoints[0]})
    assert.deepEqual(warm.message,shared.message)
    assert.equal(warm.calls.filter(u=>u.includes("/infos?")).length,0)
    assert.equal((await run("ok",{bound:"24"})).calls.length,1)
    const interrupted=await run("interrupt")
    assert.ok(interrupted.message.pause && !interrupted.message.snapshot)
    const resumed=await run("batch",{cache:interrupted.checkpoints[0]})
    assert.equal(Object.keys(resumed.message.snapshot.folders[0].videos).length,21)
    assert.equal(resumed.calls.filter(u=>u.includes("/infos?")).length,1)
    assert.equal((await run("ok",{...plan,uid:"24"})).writes.length,0)
    const failed=await run("fail",plan)
    assert.ok(failed.message.error)
    assert.equal(failed.writes.length,1)
    const {message,writes}=await run("ok",plan)
    assert.ok(message.done)
    assert.deepEqual(writes[0],["/x/v3/fav/resource/deal",{rid:"4",type:"2",add_media_ids:"2",del_media_ids:"1",csrf:"test"}])
    assert.equal(writes[1][1].intro,"original")
    assert.equal(writes[1][1].privacy,"1")
    assert.equal(writes[2][1].privacy,"1")
    console.log("Bilibili offline sync tests passed")
})()
