(function({id}) {
    if (location.hostname!=="www.bilibili.com" || location.pathname.split("/")[2]!==id || window.__grimFrames) return
    window.__grimFrames=true
    const bridge=chrome.webview
    let remaining=400
    const find=()=>{
        const video=document.querySelector('#bilibili-player video, .bpx-player-video-wrap video, video')
        if (!video || video.readyState<1 || !Number.isFinite(video.duration)) {
            if (--remaining) setTimeout(find,50)
            else bridge.postMessage({error:true})
            return
        }
        const valid=()=>location.pathname.split("/")[2]===id && video.isConnected && !video.mediaKeys
        if (!valid() || typeof VideoFrame==="undefined") return bridge.postMessage({error:true})
        let bytes,busy=false,ended=false,dirty=false
        const send=data=>bridge.postMessage({id,...data})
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
            if(c?.id!==id || ended) return
            if(!valid()) return fail()
            if(c.ack) {
                busy=false
                if(dirty){dirty=false;paint()}
                return
            }
            if(c.loop!==undefined) video.loop=c.loop
            if(c.rate!==undefined) video.playbackRate=Math.max(0.1,Math.min(4,c.rate))
            if(c.volume!==undefined) video.volume=c.volume
            if(c.muted!==undefined) video.muted=c.muted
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
            if (video.paused) video.play().catch(()=>send(status()))
        })
        send({ready:true})
    }
    find()
})