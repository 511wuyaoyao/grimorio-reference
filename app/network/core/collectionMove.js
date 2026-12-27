(plan => {
    const yt=plan.platform==="youtube"
    const u=new URL(plan.url)
    if (location.origin!==u.origin || location.pathname!==u.pathname ||
        (yt && new URL(location.href).searchParams.get("v")!==u.searchParams.get("v"))) return ["wrong"]
    const visible=e=>e.getClientRects().length && !e.closest('[hidden],[aria-hidden=true],[aria-disabled=true]') && !e.disabled
    const dialogs=[...document.querySelectorAll('ytd-add-to-playlist-renderer,[role=dialog],dialog[open]')].filter(visible)
    const modal=dialogs.filter(d=>!dialogs.some(other=>other!==d && d.contains(other)))
    if(modal.length!==1) return ["open"]
    const rows=[...modal[0].querySelectorAll('[role=checkbox],input[type=checkbox],tp-yt-paper-checkbox')].filter(visible)
    function find(name,key) {
        const matches=rows.filter(e=>{
            const row=e.closest("ytd-playlist-add-to-option-renderer,label,[role=option],li") || e
            const id=row.getAttribute(yt?"data-playlist-id":"data-collection-id")
            const label=row.querySelector("#label,#title")?.textContent || row.innerText || e.getAttribute("aria-label") || ""
            return (!id || id===key) && label.trim()===name
        })
        if (matches.length!==1) return null
        const e=matches[0], checked=e.type==="checkbox"?String(e.checked):e.getAttribute("aria-checked")
        return ["true","false"].includes(checked)?{e,checked:checked==="true"}:null
    }
    const a=find(plan.a,plan.source), b=find(plan.b,plan.target)
    if(!a || !b || a.e===b) return ["ambiguous"]
    if(!b.checked && !a.checked) return ["wrong"]
    if(plan.action==="add" && !b.checked) { b.e.click(); return ["added"] }
    if(plan.action==="remove" && b.checked && a.checked) { a.e.click(); return ["removed"] }
    return [b.checked?(a.checked?"both":"done"):"source"]
})
