const vm=require('node:vm')
const fs=require('node:fs')
const path=require('node:path')
const assert=require('node:assert/strict')
function run(file,href,document) {
    return vm.runInNewContext(fs.readFileSync(path.join(__dirname,file),'utf8'),{URL,location:new URL(href),document})
}
const yt="https://www.youtube.com"
const ig="https://www.instagram.com"
const video=yt+"/watch?v=Abc12345678"
const post=ig+"/reel/Test123/"
function read(file,href,links){
    return run(file,href,{title:"Test - YouTube",querySelector:()=>null,querySelectorAll:()=>links.map(href=>({href,closest:()=>null,querySelector:()=>null}))})
}
const list=read("../youtube/read.js",yt+"/playlist?list=PL123",[video+"&list=PL123",video+"&list=PL123",video+"&list=PL9"])
assert.equal(list.length,3)
assert.equal(list[2].url,video)
assert.equal(read("../youtube/read.js",yt+".other/playlist?list=PL123",[video]).length,0)
const saved=read("../instagram/read.js",ig+"/user/saved/cg/123/",[post+"?igsh=secret",ig+"/user/reels/Test123/",ig+"/explore/",ig+"/p/ABC/"])
assert.equal(saved.length,4)
assert.equal(saved[2].url,post)
assert.equal(read("../instagram/read.js",ig+"/user/",[post]).length,0)
for(const [platform,url] of [["youtube",video],["instagram",post]]){
    const box=(name,checked)=>({innerText:name,checked,type:"checkbox",getClientRects:()=>[1],closest:()=>null,
        querySelector:()=>null,getAttribute:()=>null,click(){this.checked=!this.checked}})
    const rows=[box("From",true),box("To",false)]
    const modal={getClientRects:()=>[1],closest:()=>null,getAttribute:()=>null,querySelectorAll:()=>rows}
    const move=run("collectionMove.js",url,{querySelectorAll:()=>[modal]})
    const step=action=>move({platform,url,action,a:"From",b:"To",source:"123",target:"234"})[0]
    assert.equal(step("remove"),"source")
    assert.equal(rows[0].checked,true)
    rows.push(box("To",false))
    assert.equal(step("add"),"ambiguous")
    rows.pop()
    assert.equal(step("add"),"added")
    assert.equal(step("verify"),"both")
    assert.equal(step("remove"),"removed")
    assert.equal(step("verify"),"done")
    assert.equal(step("remove"),"done")
}
console.log("YouTube and Instagram collection reader, scope, duplicate and move guards OK")
