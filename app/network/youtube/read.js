(() => {
    if (location.origin !== "https://www.youtube.com" || location.pathname !== "/playlist") return []
    const key = new URL(location.href).searchParams.get("list")
    if (!/^[\w-]{1,128}$/.test(key || "")) return []
    const title = document.querySelector("ytd-playlist-header-renderer h1, ytd-playlist-header-renderer #title, yt-page-header-renderer h1")?.innerText || document.title.replace(/ - YouTube$/, "")
    const rows = new Map()
    for (const a of document.querySelectorAll("ytd-playlist-video-list-renderer ytd-playlist-video-renderer a[href]")) {
        const u = new URL(a.href)
        if (u.origin !== location.origin || u.searchParams.get("list") !== key) continue
        const id = u.pathname === "/watch" ? u.searchParams.get("v") : u.pathname.match(/^\/shorts\/([\w-]+)$/)?.[1]
        if (/^[\w-]{11}$/.test(id || "")) rows.set(id, {url:location.origin+"/watch?v="+id})
    }
    return [key, title.trim().slice(0,100), ...rows.values()]
})()
