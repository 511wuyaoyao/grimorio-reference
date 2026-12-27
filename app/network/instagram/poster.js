(() => {
    if (location.origin !== "https://www.instagram.com" || !/^\/(?:p|reel)\/[\w-]+\/?$/.test(location.pathname)) return []
    return [location.href,document.querySelector('meta[property="og:image"]')?.content || document.querySelector('article video')?.poster || document.querySelector('article img[srcset]')?.currentSrc || ""]
})()
