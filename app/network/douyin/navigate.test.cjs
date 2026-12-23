const assert=require("node:assert/strict")
const vm=require("node:vm")
const code=require("node:fs").readFileSync(__dirname+"/navigate.js","utf8")
let clicks=[]
const node=textContent=>({textContent,getClientRects:()=>[{}],closest:()=>null,
    click(){clicks.push(textContent)},scrollIntoView(){}})
const labels=[node("收藏 12"),node("A"),node("删除")]
const ctx={location:{origin:"https://www.douyin.com",pathname:"/user/self"},
    document:{body:{innerText:""},querySelectorAll:s=>s==="a[href]"?[]:labels,querySelector:()=>null},
    window:{scrollBy(){}}}
const go=vm.runInNewContext(code,ctx)
go({action:"favorites"})
const wrong=node("视频")
ctx.document.getElementById=()=>wrong
const directory=node("收藏夹")
labels.push(wrong,directory)
go({action:"directory"})
assert.equal(go({action:"directory",checkOnly:true})[0],"unconfirmed")
directory.getAttribute=k=>k==="aria-selected"?"true":null
assert.equal(go({action:"directory"})[0],"selected")
go({action:"open",title:"A"})
go({action:"open",title:"删除"})
go({action:"open",title:"A",duplicate:true})
assert.deepEqual(clicks,["收藏 12","收藏夹","A"])
ctx.document.body.innerText="请完成验证"
assert.equal(go({action:"favorites"})[0],"stop")
ctx.location.origin="https://other.example"
assert.equal(go({action:"favorites"}).length,0)
console.log("Douyin profile navigation OK")
