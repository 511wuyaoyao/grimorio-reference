const assert = require("node:assert/strict")
const fs = require("node:fs")
const {chromium}=require("playwright")
const source=fs.readFileSync(__dirname+"/move.js","utf8")
const code="7531234567890123456"
const plan={code,source:"动作",target:"参考",from:"1",to:"2"}
async function test(){
    const browser=await chromium.launch({channel:"msedge",headless:true})
    try {
        const context=await browser.newContext({offline:true})
        const page=await context.newPage()
        const requests=[]
        page.on("request",r=>requests.push(r.url()))
        await page.setContent(`<main data-collects-id="1"><h2>动作</h2>
          <button onclick="document.querySelectorAll('input').forEach(e=>e.hidden=false)">批量管理</button>
          <ul><li><input type="checkbox" hidden><a href="https://www.douyin.com/video/${code}">作品</a></li>
              <li><input type="checkbox" hidden><a href="https://www.douyin.com/video/7333333333333333333">其他</a></li></ul>
          <button onclick="document.querySelector('dialog').showModal()">移动到</button>
          <dialog><h2>移动到</h2>
          <ul><li data-collects-id="2" onclick="this.setAttribute('aria-selected','true')">参考</li></ul>
          <button onclick="window.moves++; document.querySelector('dialog').close()">确认移动</button></dialog>
          </main>`)
        await page.evaluate(src=>{
            window.moves=0
            window.move=new Function("location","return "+src)({origin:"https://www.douyin.com",pathname:"/user/self"})
        },source)
        const step=(step,extra={})=>page.evaluate(p=>window.move(p),{...plan,step,...extra})
        assert.deepEqual(await step("manage",{from:"9"}),["stop"])
        assert.deepEqual(await step("manage"),["select"])
        assert.deepEqual(await step("select"),["move"])
        await page.locator("input").last().check()
        assert.deepEqual(await step("move"),["stop"])
        await page.locator("input").last().uncheck()
        assert.deepEqual(await step("move"),["target"])
        assert.deepEqual(await step("target",{to:"7"}),[])
        await page.evaluate(()=>document.querySelector("dialog ul").append(document.querySelector("dialog li").cloneNode(true)))
        assert.deepEqual(await step("target"),[])
        await page.evaluate(()=>document.querySelector("dialog li").remove())
        assert.deepEqual(await step("target"),["confirm"])
        assert.deepEqual(await step("confirm",{target:"其他"}),[])
        assert.equal(await page.evaluate(()=>window.moves),0)
        assert.deepEqual(await step("confirm"),["verify"])
        assert.deepEqual(await step("confirm"),["verify"])
        assert.equal(await page.evaluate(()=>window.moves),1)
        assert.deepEqual(requests,[])
        console.log("Offline move UI: selected one exact work, rejected conflicts, confirmed once, zero network requests")
    } finally {await browser.close()}
}
test().catch(e=>{console.error(e);process.exitCode=1})
