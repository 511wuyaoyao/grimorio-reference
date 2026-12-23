(plan => {
    // Use the normal same-origin browser transport. Only these two read operations exist.
    if (location.origin!=="https://www.douyin.com" ||
        !(location.pathname.startsWith("/user/") || location.pathname==="/") ||
        !document.body || document.readyState==="loading") return ["wait"]
    if (/请完成验证|安全验证|操作频繁|访问过于频繁/.test(document.body.innerText)) return ["restricted"]
    const login = document.querySelector("[role=dialog]")?.innerText || ""
    if (/扫码登录|验证码登录|登录抖音/.test(login) ||
        /扫码登录|登录后查看收藏|登录即可查看收藏/.test(document.body.innerText)) return ["login"]
    if (plan.checkLogin) {
        const ready=document.querySelector("#semiTabfavorite,#semiTabfavorite_collection") ||
            [...document.querySelectorAll("[role=tab]")].some(el=>/^收藏/.test(el.textContent.trim()))
        return [ready?"ready":"wait"]
    }
    if (!window.chrome?.webview?.postMessage || !/^\d{1,22}$/.test(plan.cursor) ||
        (plan.id!=="" && !/^[1-9]\d{0,21}$/.test(plan.id))) return ["unsupported"]
    const url=new URL(plan.id?"/aweme/v1/web/collects/video/list/":"/aweme/v1/web/collects/list/",location.origin)
    url.searchParams.set("cursor",plan.cursor)
    url.searchParams.set("count","20")
    if(plan.id) url.searchParams.set("collects_id",plan.id)
    const controller=new AbortController()
    const timer=setTimeout(()=>controller.abort(),12000)
    const reply=(status,body="",failure="")=>window.chrome.webview.postMessage({read:plan.read,status,body,failure})
    ;(async()=>{
        try {
            const response=await fetch(url.href,{mode:"same-origin",redirect:"manual",cache:"no-store",signal:controller.signal})
            if(response.type==="opaqueredirect") return reply(401)
            if(!response.ok) return reply(response.status)
            if(Number(response.headers.get("content-length"))>16777216) return reply(413)
            // Keep IDs and cursors as text until the native 64-bit parser sees them.
            const body=await response.text()
            if(body.length>16777216) return reply(413)
            if(/^\s*</.test(body) && /验证|登录|限制访问/.test(body)) return reply(403)
            reply(200,body)
        } catch (error) {
            const failure=controller.signal.aborted?"timeout":error?.name==="TypeError"?"fetch":"exception"
            reply(0,"",failure)
        }
        finally {clearTimeout(timer)}
    })()
    return ["started"]
})
