const assert = require("node:assert/strict")
const vm = require("node:vm")
const script = require("node:fs").readFileSync(__dirname + "/webAudio.js","utf8")

async function test() {
    let Processor, worker, watchdog, fallback
    const bytes = new Uint8Array(4+8*4096+32)
    const video = {currentSrc:"blob:https://example.org/media", readyState:4, addEventListener(){}}
    const messages = []
    let now=0
    const page = {
        video, bytes, e:{additionalData:{pcmOffset:4}}, valid:()=>true, ended:false,
        Date:{now:()=>now}, location:{origin:"https://example.org"},
        send:msg=>messages.push(msg), setInterval(fn){watchdog=fn},
        URL:{createObjectURL:blob=>blob, revokeObjectURL(){}}, Blob,
        AudioWorkletNode:class {
            constructor(){worker=this;this.port={}}
            connect(){} disconnect(){}
        },
        AudioContext:class {
            state="running"
            audioWorklet={async addModule(blob){
                vm.runInNewContext(await blob.text(),{
                    AudioWorkletProcessor:class {},
                    registerProcessor(name,cls){Processor=cls}
                })
            }}
            createMediaElementSource(){return {connect(){},disconnect(){}}}
            createScriptProcessor(){return fallback={connect(){},disconnect(){}}}
        }
    }
    vm.runInNewContext(script,page)
    await new Promise(resolve=>setImmediate(resolve))
    const p=new Processor()
    p.port={postMessage:data=>worker.port.onmessage({data})}
    const input=[[new Float32Array(128).fill(-0.25)]]
    for(let i=0;i<80000;i++) p.process(input)
    assert.equal(messages.length,10000)
    assert.equal(messages.at(-1).seq,9999)
    assert.deepEqual([...new Int16Array(bytes.buffer,4,2)],[-8192,-8192])
    now=2000
    watchdog()
    for(let i=0;i<8;i++) p.process(input)
    assert.equal(messages.length,10000)
    fallback.onaudioprocess({inputBuffer:{getChannelData:()=>new Float32Array(1024)}})
    assert.equal(messages.at(-1).seq,10000)
    console.log("AudioWorklet packetization, ring wrap and stalled callback recovery passed")
}
test().catch(error=>{console.error(error);process.exitCode=1})
