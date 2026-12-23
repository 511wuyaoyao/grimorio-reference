(plan => {
    // Drive the visible profile only. Never click edit, follow or login controls.
    if (location.origin !== "https://www.douyin.com") return []
    if (!location.pathname.startsWith("/user/") && location.pathname!=="/" && plan.action!=="return") return []
    if (/请完成验证|安全验证|操作频繁|访问过于频繁/.test(document.body.innerText)) return ["stop"]
    const visible = e => e.getClientRects().length && !e.closest("form,[contenteditable=true]")
    const normal = s => s.replace(/\s+/g," ").trim()
    if(plan.action==="scan") {
        // Only explicit folder links/IDs are safe to bind. A title alone is ambiguous.
        const items=new Map()
        const nodes=document.querySelectorAll("[data-collects-id],[data-collect-id],a[href*='collects_id='],a[href*='collect_id=']")
        for(const el of nodes) {
            if(!visible(el) || el.closest("article,[data-e2e*=feed]")) continue
            const url=el.href ? new URL(el.href,location.href) : null
            if(url && (url.origin!==location.origin || /^\/(video|note)\//.test(url.pathname))) continue
            const id=el.dataset.collectsId || el.dataset.collectId || url?.searchParams.get("collects_id") || url?.searchParams.get("collect_id")
            if(!/^[1-9]\d{0,21}$/.test(id||"")) continue
            const lines=el.innerText.split(/\n/).map(normal).filter(Boolean)
            const title=normal(el.getAttribute("title") || el.querySelector("[data-e2e*=title],h3,h4")?.textContent ||
                lines.find(line=>!/^\d+\s*(个)?(作品|视频|条)$/.test(line)) || "")
            if(title && title.length<=80) items.set(id,{collects_id:id,collects_name:title})
        }
        return ["scan",...items.values()]
    }
    if(plan.action==="reload") {
        location.reload()
        return ["reload"]
    }
    const labels = [...document.querySelectorAll("span,div,p,button,[role=tab],a,h2,h3")]
        .filter(e=>!e.childElementCount && visible(e))
    function tab(name) {
        const known=document.getElementById?.(name==="收藏夹"?"semiTabfavorite_collection":"semiTabfavorite")
        const matches=e=>visible(e) &&
            normal(e.innerText || e.textContent).replace(/\s*[（(]?[\d.]+万?[）)]?$/,"")===name &&
            !e.closest("a[href*='/video/'],a[href*='/note/'],[role=dialog],[role=menuitem],[data-e2e*=feed],article")
        if(known && matches(known)) return known
        const candidates=[...document.querySelectorAll("[role=tab],button,[role=button],li,label,span,div,p,a,strong")].filter(matches)
        // Prefer the folder control in the same tab strip as 视频 and 音乐.
        for(const candidate of candidates) {
            let p=candidate.parentElement
            for(let depth=0;p && depth<4;depth++,p=p.parentElement) {
                const text=normal(p.innerText || p.textContent)
                if(text.length>100) break
                if(name==="收藏夹" && text.includes("视频") && /音乐|合集|短剧/.test(text)) return candidate
            }
        }
        return candidates.find(e=>e.matches?.("[role=tab],button")) || candidates[0]
    }
    function scroll(e) {
        for(let p=e; p; p=p.parentElement) {
            if(p.scrollHeight>p.clientHeight+3 && /auto|scroll/.test(getComputedStyle(p).overflowY)) {
                p.scrollBy(0,Math.max(200,p.clientHeight*0.85))
                return
            }
        }
        window.scrollBy(0,Math.max(200,window.innerHeight*0.85))
    }
    if(plan.action==="more") {
        const links=[...document.querySelectorAll("a[href*='/video/'],a[href*='/note/']")].filter(visible)
        scroll(links.at(-1) || document.querySelector("main"))
        return ["more"]
    }
    if(plan.action==="folders") {
        const last=labels.find(e=>normal(e.textContent)===normal(plan.last))
        scroll(last || document.querySelector("main"))
        return ["folders"]
    }
    if(plan.action==="return") {
        // Return through the official profile, avoiding a stale detail overlay.
        location.assign("https://www.douyin.com/user/self")
        return ["return"]
    }
    if(plan.action==="open") {
        const direct=[...document.querySelectorAll("a[href]")].find(a=>{
            const u=new URL(a.href)
            return u.origin===location.origin && u.searchParams.get("collects_id")===plan.id && visible(a)
        })
        const matches=labels.filter(e=>normal(e.textContent)===normal(plan.title) &&
            !e.closest("button, a[href*='/video/'],a[href*='/note/'],[role=dialog],[role=menuitem],[role=tab]"))
        const tagged=plan.id && [...document.querySelectorAll("[data-collects-id],[data-collect-id]")].find(e=>
            visible(e) && (e.dataset?.collectsId || e.dataset?.collectId)===plan.id)
        const target=direct || tagged || (matches.length===1 && !plan.duplicate && !/^(新建|创建|删除|编辑|管理|取消|清空|分享|关注|退出|登录|收藏)/.test(plan.title) && matches[0])
        if(target) {
            target.scrollIntoView({block:"center"})
            target.click()
            return ["open"]
        }
        // A virtualised directory may not yet contain the selected row.
        scroll(document.querySelector("main"))
        return []
    }
    const folder=tab("收藏夹")
    if(plan.action==="favorites" && folder) return ["tab"]
    const node=plan.action==="favorites"?tab("收藏"):folder
    if(!node) return ["missing"]
    const control=node.closest("[role=tab],button,[role=button]") || node
    const active=control.getAttribute?.("aria-selected")==="true" ||
        control.getAttribute?.("aria-pressed")==="true" || control.dataset?.state==="active" ||
        /(?:^|[ _-])(active|selected)(?:$|[ _-])/.test(control.className || "")
    if(plan.action==="directory" && active) return ["selected"]
    if(plan.action==="directory" && plan.checkOnly) return ["unconfirmed"]
    if(node) { node.click(); return ["tab"] }
    return []
})
