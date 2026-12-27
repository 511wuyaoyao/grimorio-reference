(() => {
    if (location.origin !== "https://www.instagram.com") return []
    const key = location.pathname.match(/^\/(?:[\w.]+\/)?saved\/(?:[^/]+\/)?(\d+)\/?$/)?.[1]
    if (!key) return []
    const title = document.querySelector("main h1, main h2, main [role=heading]")?.innerText || "Instagram " + key
    const rows = new Map()
    for (const a of document.querySelectorAll('main a[href]')) {
        const u = new URL(a.href)
        const m = u.pathname.match(/^\/(?:[\w.]+\/)?(p|reel|reels|tv)\/([\w-]+)\/?$/)
        if (!m || u.origin!==location.origin || a.closest("aside,nav,[role=dialog]")) continue
        const img = a.querySelector("img")
        rows.set(m[2], {url:location.origin+"/"+(m[1]==="p"?"p":"reel")+"/"+m[2]+"/", cover:img?.currentSrc || img?.src || ""})
    }
    if (rows.size) rows.values().next().value.listPath = location.pathname
    return [key, title.trim().slice(0,100), ...rows.values()]
})()
