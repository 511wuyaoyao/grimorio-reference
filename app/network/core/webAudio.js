// Runs in the sharedbufferreceived handler of either official player.
// Use only readable media, leaving the browser path intact otherwise.
if(e.additionalData.pcmOffset && typeof AudioContext==="function" &&
   !video.mediaKeys && (video.currentSrc.startsWith("blob:"+location.origin+"/") ||
   video.currentSrc.startsWith(location.origin+"/") || video.crossOrigin)) {
    const offset=e.additionalData.pcmOffset
    let ctx,src
    try {
        const ring=new Int16Array(bytes.buffer,offset,8*2048)
        ctx=new AudioContext({sampleRate:48000,latencyHint:"interactive"})
        let node,seq=0,watchdog,lastPacket=0
        const stop=()=>{
            clearInterval(watchdog)
            if(node) node.disconnect()
            ctx.close()
        }
        // Tag each slot before and after writing it. A slow reader can
        // skip a stale notification without blocking the audio clock.
        const tags=new Uint32Array(bytes.buffer,offset+ring.byteLength,8)
        const resume=()=>{
            if(!ended && valid() && !video.paused && ctx.state==="suspended")
                ctx.resume().catch(()=>{})
        }
        video.addEventListener("playing",resume)
        video.addEventListener("seeked",resume)
        ctx.onstatechange=resume
        const publish=block=>{
            if(ended || !valid()) {stop();return}
            lastPacket=Date.now()
            if(video.paused || video.muted || video.seeking) return
            const slot=seq%8
            tags[slot]=0
            ring.set(block,slot*2048)
            tags[slot]=seq+1
            send({pcm:slot,seq:seq++})
        }
        function encode(input,block,pos){
            const left=input[0],right=input[1] || left
            for(let i=0;i<left.length;i++){
                block[pos++]=Math.max(-32768,Math.min(32767,left[i]*32768))
                block[pos++]=Math.max(-32768,Math.min(32767,right[i]*32768))
            }
            return pos
        }
        function legacy(){
            const fallback=ctx.createScriptProcessor(1024,2,2)
            const block=new Int16Array(2048)
            fallback.onaudioprocess=event=>{
                const input=event.inputBuffer
                encode([input.getChannelData(0),input.getChannelData(1)],block,0)
                publish(block)
            }
            return fallback
        }
        async function renderer(){
            // Run sample conversion on the audio thread. The UI receives
            // complete packets even during a heavy layout or frame copy.
            const code=encode.toString()+';'+`
                class Packetizer extends AudioWorkletProcessor {
                    constructor(){super();this.block=new Int16Array(2048);this.pos=0}
                    process(inputs){
                        const input=inputs[0]
                        if(!input.length) return true
                        this.pos=encode(input,this.block,this.pos)
                        if(this.pos===2048){
                            this.port.postMessage(this.block)
                            this.pos=0
                        }
                        return true
                    }
                }
                registerProcessor("grimorio-pcm",Packetizer)`
            const url=URL.createObjectURL(new Blob([code],{type:"text/javascript"}))
            try {
                await ctx.audioWorklet.addModule(url)
                const worker=new AudioWorkletNode(ctx,"grimorio-pcm",{channelCount:2,channelCountMode:"explicit"})
                worker.port.onmessage=event=>{if(node===worker) publish(event.data)}
                return worker
            } finally {URL.revokeObjectURL(url)}
        }
        const connect=async ()=>{
            if(ctx.audioWorklet && typeof AudioWorkletNode==="function"){
                try {node=await renderer()} catch {node=legacy()}
            } else node=legacy()
            node.connect(ctx.destination)
            if(!valid() || ended || ctx.state!=="running"){ctx.close();return}
            try {
                src=ctx.createMediaElementSource(video)
                src.connect(node)
                if(typeof setInterval==="function"){
                    lastPacket=Date.now()
                    watchdog=setInterval(()=>{
                        if(ended || !valid()){stop();return}
                        if(video.paused || video.seeking || video.readyState<2){lastPacket=Date.now();return}
                        resume()
                        if(ctx.state!=="running" || Date.now()-lastPacket<1200) return
                        const replacement=legacy()
                        src.disconnect()
                        node.disconnect()
                        node=replacement
                        node.connect(ctx.destination)
                        src.connect(node)
                        lastPacket=Date.now()
                    },500)
                }
            } catch {
                node.disconnect()
                if(src) src.connect(ctx.destination)
                else ctx.close()
            }
        }
        if(ctx.state==="running") connect()
        else ctx.resume().then(connect,()=>ctx.close())
    } catch {if(ctx)ctx.close()}
}
