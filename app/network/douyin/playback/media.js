(plan => {
    if (location.origin !== "https://www.douyin.com" ||
        !["/video/"+plan.id,"/note/"+plan.id].includes(location.pathname.replace(/\/$/, ""))) return []
    if (!document.body) return []
    if (/请完成验证|安全验证后|访问过于频繁/.test(document.body.innerText)) return ["restricted"]
    if(plan.rest) {
        globalThis.__grimorioIdleSources=[...document.querySelectorAll("video")].flatMap(v=>[v.currentSrc,v.src]).filter(Boolean)
        document.documentElement.style.setProperty("visibility","hidden","important")
        for(const v of document.querySelectorAll("video,audio")){
            v.pause()
            v.preload="none"
            v.removeAttribute("src")
            v.querySelectorAll("source").forEach(s=>s.remove())
            v.load()
        }
        return ["paused"]
    }
    if(document.documentElement?.style.visibility==="hidden")
        document.documentElement.style.removeProperty("visibility")
    if(plan.next) {
        if(!/^\d{10,22}$/.test(plan.next) || location.pathname!=="/video/"+plan.id) return []
        globalThis.__grimorioMediaWatch?.()
        if(globalThis.__grimorioPause) {
            document.removeEventListener("play",globalThis.__grimorioPause,true)
            delete globalThis.__grimorioPause
        }
        const old=[...document.querySelectorAll("video")]
        globalThis.__grimorioPrevious=new Set([...(globalThis.__grimorioIdleSources||[]),...old.flatMap(v=>[v.currentSrc,v.src]).filter(Boolean)])
        delete globalThis.__grimorioIdleSources
        for(const v of old) v.pause()
        history.replaceState(null,"","/video/"+plan.next)
        dispatchEvent(new PopStateEvent("popstate"))
        return ["switch"]
    }
    if (plan.chunk) {
        const {chunk,start,end,url}=plan
        const send = result => chrome.webview.postMessage({chunk,...result})
        const u = new URL(url)
        if (u.protocol!=="https:" || !u.hostname.endsWith(".douyinvod.com") ||
            u.username || u.password || u.port || start<0 || end<start || end-start>=2097152) return []
        ;(async () => {
            try {
                const r=await fetch(u.href,{headers:{Range:"bytes="+start+"-"+end},
                    cache:"no-store",redirect:"error",credentials:"omit",signal:AbortSignal.timeout(15000)})
                const range=/^bytes (\d+)-(\d+)\/(\d+)$/.exec(r.headers.get("Content-Range")||"")
                const size=Number(range?.[3])
                if(r.status!==206 || !Number.isSafeInteger(size) || size<=start ||
                   Number(range[1])!==start || Number(range[2])!==Math.min(end,size-1)) throw 416
                const n=Number(range[2])-start+1
                const sendData=data=>chrome.webview.postMessage("GRM1:"+chunk+":"+size+":"+data)
                if(typeof Uint8Array.prototype.toBase64==="function") {
                    const bytes=new Uint8Array(await r.arrayBuffer())
                    if(bytes.length!==n) throw 416
                    sendData(bytes.toBase64())
                } else {
                    const blob=await r.blob()
                    if(blob.size!==n) throw 416
                    const reader=new FileReader()
                    reader.onload=()=>sendData(reader.result.slice(reader.result.indexOf(",")+1))
                    reader.onerror=()=>send({error:true})
                    reader.readAsDataURL(blob)
                }
            } catch { send({error:true}) }
        })()
        return ["started"]
    }
    const note=location.pathname.startsWith("/note/")
    function quietPage() {
        if(!document.addEventListener || globalThis.__grimorioPause) return
        globalThis.__grimorioPause=e=>{if(e.target.tagName==="VIDEO") e.target.pause()}
        document.addEventListener("play",globalThis.__grimorioPause,true)
    }
    if(!note && plan.cached && document.body && !plan.switched) {
        quietPage()
        for(const v of document.querySelectorAll("video")) v.pause()
        return ["cached"]
    }
    const gallery=note && document.querySelector?.('[data-e2e="player-container"]')
    // The soundtrack may be a visible audio element or a hidden video.
    // Some galleries mount it after the first image has been painted.
    function findMusic(container,chosen) {
        if(!note || !container) return ""
        const tracks=new Map()
        for(const el of container.querySelectorAll("audio,video")) {
            if(el===chosen || el.videoWidth || (el.tagName!=="AUDIO" && el.clientWidth)) continue
            const src=el.currentSrc || el.src || el.querySelector?.("source[src]")?.src
            if(!src) continue
            try {
                const u=new URL(src)
                if(u.protocol==="https:" && u.hostname.endsWith(".douyinstatic.com") &&
                   !u.username && !u.password && !u.port) tracks.set(u.href,el)
            } catch {}
        }
        if(tracks.size!==1) return ""
        const [url,el]=tracks.entries().next().value
        el.pause()
        return url
    }
    if(plan.musicOnly) return [findMusic(gallery,null)]
    const slides=gallery ? [...gallery.querySelectorAll(".dySwiperSlide")] : []
    const index=plan.index || 0
    const total=slides.length || 1
    const slide=slides[index]
    if(index>=total) return []
    const source=v=>v.currentSrc || v.src || v.querySelector?.("source[src]")?.src
    const clip=slide?.querySelector("video")
    if(slide && (clip ? !source(clip) : !slide.querySelector("img")?.currentSrc)) {
        // Activate lazy media before classifying the page. Do not use adjacent videos.
        const rect=slide.getBoundingClientRect()
        const center=gallery.getBoundingClientRect()
        const offset=rect.left+rect.width/2-center.left-center.width/2
        if(Math.abs(offset)>rect.width*0.45) {
            const right=offset>0
            const key=right?"ArrowRight":"ArrowLeft"
            document.dispatchEvent(new KeyboardEvent("keydown",{key,code:key,keyCode:right?39:37,which:right?39:37,bubbles:true}))
            return []
        }
    }
    if(!note) windowWatch()
    function windowWatch() {
        if(typeof MutationObserver==="undefined" || !document.body) return true
        const key="__grimorioMediaWatch"
        if(globalThis[key]) return true
        let scheduled=false
        const wake=()=>{
            if(scheduled) return
            scheduled=true
            setTimeout(()=>{scheduled=false;if(globalThis[key]) chrome.webview.postMessage({mediaWake:plan.id})},30)
        }
        const observer=new MutationObserver(rows=>{
            if(rows.some(r=>r.target.matches?.("video,source") ||
                [...r.addedNodes].some(n=>n.matches?.("video,source") || n.querySelector?.("video")))) wake()
        })
        observer.observe(document.body,{subtree:true,childList:true,attributes:true,attributeFilter:["src"]})
        document.addEventListener("loadedmetadata",wake,true)
        document.addEventListener("loadstart",wake,true)
        document.addEventListener("canplay",wake,true)
        document.addEventListener("resize",wake,true)
        document.addEventListener("playing",wake,true)
        globalThis[key]=()=>{
            observer.disconnect()
            document.removeEventListener("loadedmetadata",wake,true)
            document.removeEventListener("loadstart",wake,true)
            document.removeEventListener("canplay",wake,true)
            document.removeEventListener("resize",wake,true)
            document.removeEventListener("playing",wake,true)
            delete globalThis[key]
        }
        return true
    }
    const active = [...(slide || document).querySelectorAll("video")].filter(v => {
        const r = v.getBoundingClientRect()
        if(slide) return !!source(v)
        if(plan.switched && (!v.closest?.('[class*="'+plan.id+'"]') ||
            globalThis.__grimorioPrevious?.has(source(v)))) return false
        if(!note && v.closest?.('[data-e2e="player-container"]') && source(v) && !v.paused) return true
        return r.width > 0 && r.height > 0 && r.bottom > 0 && r.top < innerHeight &&
            r.left < innerWidth && r.right > 0 && (note ? v.readyState >= 1 && v.videoWidth && v.currentSrc : source(v))
    })
    const playing = active.filter(v => !v.paused)
    const chosen = playing.length === 1 ? playing[0] : active.length === 1 ? active[0] : null
    const container=gallery || chosen?.closest?.('[data-e2e="player-container"]')

    if (!chosen) {
        if(!slide || slide.querySelector("video")) return []
        const img=slide.querySelector("img")
        if(!img?.currentSrc) return []
        if(!plan.settled && index===0) return ["settle"]
        return ["image",img.currentSrc,"",findMusic(container,null),true,total]
    }
    // Browser-only MediaSource. Present decoded, origin-clean frames, never a
    // media URL or encoded stream. One outstanding copy bounds memory and lag.
    function presentFrames(video,id) {
        const bridge=chrome.webview
        const valid=()=>location.pathname.replace(/\/$/,"")==="/video/"+id &&
            video.isConnected && !video.mediaKeys && video.closest('[class*="'+id+'"]')
        if(!valid() || typeof VideoFrame==="undefined" || !video.requestVideoFrameCallback) return false
        let bytes,busy=false,ended=false,dirty=false
        const send=data=>bridge.postMessage({dyFrames:id,...data})
        const status=()=>({ms:Math.round(video.currentTime*1000),length:Math.round(video.duration*1000),playing:!video.paused&&!video.ended})
        function fail() {
            if(ended) return
            ended=true
            video.pause()
            send({error:true})
        }
        async function paint() {
            if(ended || !bytes) return
            if(!valid()) return fail()
            if(busy){dirty=true;return}
            if(video.readyState<2) return
            busy=true
            let f
            try {
                f=new VideoFrame(video)
                const format=f.format,w=f.visibleRect.width,h=f.visibleRect.height
                if(!["NV12","I420"].includes(format) || w%2 || h%2 || f.allocationSize()>bytes.length) return fail()
                const state=status()
                await f.copyTo(bytes)
                if(!valid()) return fail()
                send({...state,w,h,format,hd:f.colorSpace.matrix==="bt709",full:!!f.colorSpace.fullRange})
            } catch { fail() } finally { f?.close() }
        }
        function tick() {
            if(ended) return
            video.requestVideoFrameCallback(tick)
            paint()
        }
        bridge.addEventListener("message",e=>{
            const c=e.data
            if(c?.dyFrames!==id || ended) return
            if(!valid()) return fail()
            if(c.ack) {
                busy=false
                if(dirty){dirty=false;paint()}
                return
            }
            if(c.loop!==undefined) video.loop=c.loop
            if(c.rate!==undefined) video.playbackRate=Math.max(0.1,Math.min(2,c.rate))
            if(c.volume!==undefined) {video.volume=c.volume;video.muted=c.muted}
            if(c.seek!==undefined) video.currentTime=c.seek/1000
            if(c.play===false) video.pause()
            if(c.play===true) video.play().catch(fail)
        })
        bridge.addEventListener("sharedbufferreceived",e=>{
            if(e.additionalData?.dyFrames!==id || bytes) return
            bytes=new Uint8Array(e.getBuffer())
            /*GRIM_AUDIO*/
            for(const name of ["play","pause","ended","seeked"]) video.addEventListener(name,()=>{
                if(!ended && valid()) send(status())
            })
            video.addEventListener("error",fail)
            video.addEventListener("seeked",()=>{if(video.paused) paint()})
            video.requestVideoFrameCallback(tick)
            paint()
        })
        return true
    }
    // Resolve only the clarity control belonging to this video. A page can
    // keep the previous player mounted while switching to the next work.
    if(!note && Number.isInteger(plan.quality)) {
        const root=chosen.closest?.("xg-video-container")?.parentElement || container
        const menu=root?.querySelector?.(".xgplayer-playclarity-setting")
        const rows=[...(menu?.querySelectorAll(".item") || [])]
        const options=[]
        for(const el of rows) {
            const label=el.textContent.trim()
            if(/登录|会员|付费|开通|解锁|专享|客户端/.test(label) || el.getAttribute("aria-disabled")==="true" || el.classList.contains("disabled")) continue
            const m=label.match(/(4320|2160|1440|1080|720|540|480|360)\s*[pP]/)
            const height=m ? Number(m[1]) : /8K/i.test(label)?4320:/4K/i.test(label)?2160:/2K/i.test(label)?1440:
                /原画|原始/.test(label)?9999:/智能|自动/.test(label)?-1:0
            if(height) options.push({el,height})
        }
        const levels=options.filter(o=>o.height>0).sort((a,b)=>b.height-a.height)
        const target=plan.quality===-1 ? options.find(o=>o.height===-1)
            : levels.find(o=>!plan.quality || o.height<=plan.quality) || levels.at(-1)
        if(!plan.attempted && target && !target.el.classList.contains("selected")) {
            const before=source(chosen)
            target.el.click()
            return ["quality",before]
        }
        if(plan.attempted && plan.waiting && source(chosen)===plan.before &&
           (!target?.el.classList.contains("selected") || !chosen.videoWidth ||
            (target.height>0 && target.height!==9999 && Math.min(chosen.videoWidth,chosen.videoHeight)!==target.height)))
            return ["waiting"]
        if(!plan.attempted && !rows.length && root && plan.grace) return ["menu"]
    }
    const u = new URL(source(chosen))
    if(!note && u.protocol==="blob:" && chosen.readyState>=2 && chosen.videoWidth>0 &&
        chosen.closest?.('[class*="'+plan.id+'"]')) {
        globalThis.__grimorioMediaWatch?.()
        chosen.pause()
        return [presentFrames(chosen,plan.id)?"frames":"browserOnly"]
    }
    if (u.protocol !== "https:" || !u.hostname.endsWith(".douyinvod.com") ||
        u.username || u.password || u.port) return []
    const preferMusic=chosen.muted || chosen.volume===0
    globalThis.__grimorioMediaWatch?.()
    if(!note) quietPage()
    delete globalThis.__grimorioPrevious
    chosen.pause()
    return ["media", u.href, chosen.poster || "",findMusic(container,chosen),preferMusic,total]
})
