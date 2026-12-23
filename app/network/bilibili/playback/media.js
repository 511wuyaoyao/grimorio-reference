(async function(plan) {
    if (location.origin !== "https://api.bilibili.com") return
    const send = data => chrome.webview.postMessage(data)
    let retryAfter = ""
    const permit = () => new Promise((resolve,reject)=>{
        const bridge = chrome.webview
        const listener = ({data})=>{
            if (!data?.decision) return
            bridge.removeEventListener("message",listener)
            data.decision==="allow" ? resolve() : reject(-1)
        }
        bridge.addEventListener("message",listener)
        send({permit:true})
    })
    const get = async (path, params) => {
        await permit()
        const response = await fetch(path + "?" + new URLSearchParams(params), {
            credentials:"same-origin", redirect:"error", cache:"no-store"
        })
        if (!response.ok) { retryAfter=response.headers?.get("Retry-After") || ""; throw response.status }
        const result = await response.json()
        if (result.code !== 0) throw result.code
        return result.data
    }
    try {
        if (plan.range) {
            const {url,start,end,id} = plan.range
            const u = new URL(url)
            if (u.protocol !== "https:" || !u.hostname.endsWith(".bilivideo.com") ||
                end-start >= 2097152 || start<0 || end<start) throw 400
            const r = await fetch(url,{headers:{Range:"bytes="+start+"-"+end},
                cache:"no-store",credentials:"omit",redirect:"error",signal:AbortSignal.timeout(8500)})
            if (r.status!==206) { retryAfter=r.headers?.get("Retry-After") || ""; throw r.status }
            const range=/^bytes (\d+)-(\d+)\/(\d+)$/.exec(r.headers.get("Content-Range")||"")
            const size=Number(range?.[3])
            if(r.status!==206 || !Number.isSafeInteger(size) || size<=start ||
               Number(range[1])!==start || Number(range[2])!==Math.min(end,size-1)) throw 416
            const n=Number(range[2])-start+1
            const sendData=data=>chrome.webview.postMessage("GRM1:"+id+":"+size+":"+data)
            if(typeof Uint8Array.prototype.toBase64==="function") {
                const bytes=new Uint8Array(await r.arrayBuffer())
                if(bytes.length!==n) throw 416
                sendData(bytes.toBase64())
            } else {
                const blob=await r.blob()
                if(blob.size!==n) throw 416
                const reader=new FileReader()
                reader.onload=()=>sendData(reader.result.slice(reader.result.indexOf(",")+1))
                reader.onerror=()=>send({chunk:id,error:500})
                reader.readAsDataURL(blob)
            }
            return
        }
        if (!plan.bvid) {
            let result
            try { result=JSON.parse(document.body.innerText) } catch {}
            if (result?.code) throw result.code
            if (!plan.covers) {
                const nav=result?.data || await get("/x/web-interface/nav",{})
                if (!nav?.isLogin || !nav.mid) return send({loginRequired:true})
                return send({profile:String(nav.mid)+"/"+Number(nav.vipStatus || 0),name:nav.uname})
            }
        }
        if (plan.covers) {
            const ids = Object.entries(plan.covers)
            if (!ids.length || ids.length>20) throw 400
            const single = !ids[0][1]
            const rows = single ? [await get("/x/web-interface/view",{bvid:ids[0][0]})]
                : await get("/x/v3/fav/resource/infos",{
                    resources:ids.map(([,aid])=>aid+":2").join(","),platform:"web"
                })
            const covers = {}
            for (const row of rows) {
                const bv = row.bvid || row.bv_id || ids.find(([,aid])=>aid===String(row.id))?.[0]
                if (Object.hasOwn(plan.covers,bv) && ![1,9].includes(row.attr))
                    covers[bv] = single ? row.pic : row.cover
            }
            return send({covers})
        }
        const {bvid,part} = plan
        const view = plan.view || await get("/x/web-interface/view",{bvid})
        const cid = view?.pages?.[part-1]?.cid
        if (!cid || view.bvid !== bvid) return send({unavailable:true})
        if (!plan.view)
            send({view:{bvid,pages:view.pages.map(p=>({cid:p.cid})),pic:view.pic}})
        const params = {bvid,cid,qn:120,fourk:1,fnval:16}
        const info = await get("/x/player/playurl",params)
        if (info.is_preview || info.is_drm) return send({unavailable:true})
        const address = t => t.baseUrl || t.base_url
        const backups = t => {
            const list=t.backupUrl || t.backup_url || []
            return Array.isArray(list) ? list.filter(u=>typeof u==="string").slice(0,3) : []
        }
        const fps = t => {
            const [n,d] = String(t.frameRate || t.frame_rate || 0).split("/")
            return Math.round(Number(n)/(Number(d)||1)) || 0
        }
        const tracks = (info.dash?.video || []).filter(t => address(t) &&
            /^(avc1|hev1|hvc1|av01)/.test(t.codecs) && !t.drm && t.width && t.height)
            .sort((a,b) => b.width*b.height-a.width*a.height || fps(b)-fps(a) ||
                Number(b.codecs.startsWith("avc1"))-Number(a.codecs.startsWith("avc1")) ||
                b.bandwidth-a.bandwidth)
        const audio = (info.dash?.audio || []).filter(t => address(t) && /^mp4a/.test(t.codecs))
            .sort((a,b) => b.bandwidth-a.bandwidth)[0]
        const choices = []
        for (const t of tracks) {
            if (choices.some(c=>c.id===t.id)) continue
            choices.push({id:t.id, url:address(t), backups:backups(t), label:t.width+"×"+t.height+(fps(t)?" · "+fps(t)+" fps":"")})
        }
        if (choices.length && audio) return send({choices,audio:address(audio),audioBackups:backups(audio),pic:view.pic})
        const mp = info.durl ? info : await get("/x/player/playurl",{...params,fnval:1,platform:"html5"})
        if (mp.is_preview || mp.is_drm || !mp.format?.includes("mp4") || mp.durl?.length !== 1)
            return send({unavailable:true})
        send({choices:[{id:mp.quality,label:mp.format,url:mp.durl[0].url,backups:backups(mp.durl[0]),size:mp.durl[0].size}],pic:view.pic})
    } catch (code) {
        send({chunk:plan.range?.id, error:Number(code)||-1, retryAfter,pause:!!retryAfter || [403,412,429,-412,-352,-509,-799].includes(code),loginRequired:code===-101,unavailable:true})
    }
})
