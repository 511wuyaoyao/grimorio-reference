(plan => {
    // Only operate the official collection UI on the verified source page.
    if(location.origin!=="https://www.douyin.com" || !location.pathname.startsWith("/user/") ||
       !/^\d{10,22}$/.test(plan.code) || !plan.source || !plan.target || plan.source===plan.target ||
       /请完成验证|安全验证|操作频繁|访问过于频繁/.test(document.body.innerText)) return ["stop"]
    const text=e=>e.textContent.replace(/\s+/g," ").trim()
    const shown=e=>e.getClientRects().length && !e.closest("[hidden],[aria-hidden=true],form,[contenteditable=true]") &&
        !e.disabled && e.getAttribute("aria-disabled")!=="true"
    const all=(root,selector)=>[...root.querySelectorAll(selector)].filter(shown)
    const only=items=>items.length===1?items[0]:null
    const click=(e,next)=>{
        if(!e) return []
        e.scrollIntoView({block:"center"})
        e.click()
        return [next]
    }
    const action=(root,names)=>only(all(root,"button,[role=button],[role=menuitem]").filter(e=>names.includes(text(e))))
    const titles=(root,name)=>all(root,"h1,h2,h3,h4,span,div,p,strong,[role=heading]").filter(e=>!e.childElementCount && text(e)===name)
    const modal=only(all(document,"[role=dialog],[aria-modal=true],dialog[open]"))
    if(plan.step==="target") {
        if(!modal || !/移动到|移动至|选择收藏夹/.test(modal.innerText)) return []
        const choices=all(modal,"[data-collects-id],[role=option],li,label,[role=radio]")
        const row=only(choices.filter(e=> {
            const id=e.getAttribute("data-collects-id")
            if(id && id!==plan.to) return false
            return text(e)===plan.target || titles(e,plan.target).length===1
        }))
        return click(row,"confirm")
    }
    if(plan.step==="confirm") {
        if(!modal) return ["verify"]
        if(!/移动到|移动至|选择收藏夹/.test(modal.innerText)) return ["stop"]
        const checked=only(all(modal,"[aria-selected=true],[aria-checked=true],input:checked"))
        const row=checked?.closest("[data-collects-id],[role=option],li,label,[role=radio]")
        if(!row || (row.hasAttribute("data-collects-id") && row.getAttribute("data-collects-id")!==plan.to) || (text(row)!==plan.target && titles(row,plan.target).length!==1)) return []
        return click(action(modal,["确定","确认","确认移动","移动"]),"verify")
    }
    const anchor=only(all(document,"a[href]").filter(a=>{
        const u=new URL(a.href)
        return u.origin===location.origin && new RegExp("^/(video|note)/"+plan.code+"/?$").test(u.pathname)
    }))
    if(!anchor) return []
    const scope=anchor.closest("[data-collects-id],[role=dialog],main,[role=main]") || document
    const folderId=scope.getAttribute?.("data-collects-id")
    if(folderId ? folderId!==plan.from : titles(scope,plan.source).length!==1) return ["stop"]
    const box=anchor.closest("li,article,[data-e2e*=item],[data-aweme-id]")
    if(!box || all(box,"a[href*='/video/'],a[href*='/note/']").length!==1) return ["stop"]
    const selector="input[type=checkbox],[role=checkbox]"
    const checked=all(scope,selector).filter(e=>e.checked || e.getAttribute("aria-checked")==="true")
    const control=only(all(box,selector))
    if(plan.step==="manage") {
        if(control) return ["select"]
        return click(action(scope,["批量管理","批量管理视频","管理作品"]),"select")
    }
    if(plan.step==="select") {
        if(checked.length) return ["stop"]
        return click(control,"move")
    }
    if(plan.step==="move") {
        if(checked.length!==1 || checked[0]!==control) return ["stop"]
        return click(action(scope,["移动到","移动至","移动到其他收藏夹","移动至其他收藏夹"]),"target")
    }
    return ["stop"]
})
