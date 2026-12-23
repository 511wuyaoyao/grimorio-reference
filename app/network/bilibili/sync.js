(async function(plan) {
    const send = data => window.chrome.webview.postMessage(data)
    const check = (ok, msg = "B站返回的数据不完整，已停止本次同步") => {
        if (!ok) throw new Error(msg)
    }
    const fav = "/x/v3/fav/"
    const bridge = window.chrome.webview
    function permit(write) {
        return new Promise(resolve => {
            const granted = event => {
                if (!event.data?.granted) return
                if (typeof event.data.focus === "string") plan.focus = event.data.focus
                bridge.removeEventListener("message", granted)
                resolve()
            }
            bridge.addEventListener("message", granted)
            send({permit:true,write})
        })
    }
    async function request(path, params = {}, write = false) {
        const body = new URLSearchParams(params)
        if (write) {
            const csrf = document.cookie.match(/(?:^|;\s*)bili_jct=([^;]+)/)?.[1]
            check(csrf, "请重新登录 B站")
            const current = await request("/x/web-interface/nav")
            check(current?.isLogin && String(current.mid) === plan.uid, "B站登录账号已变化，请重新登录")
            body.set("csrf", csrf)
        }
        await permit(write)
        const response = await fetch(path + (write ? "" : "?" + body), {
            credentials: "include", redirect: "error", cache: "no-store",
            ...(write ? {method: "POST", body} : {})
        })
        const retryAfter = response.headers?.get("Retry-After") || ""
        if ([403,412,429].includes(response.status) || (!response.ok && retryAfter))
            throw Object.assign(new Error("B 站暂时拒绝请求（HTTP " + response.status + "），已暂停同步，请稍后再试"), {pause:true,code:response.status,retryAfter})
        check(response.ok, "B站连接失败 HTTP " + response.status)
        const result = await response.json()
        if ([-412,-352,-509,-799].includes(result.code))
            throw Object.assign(new Error('B 站限制访问，已暂停同步'), {pause:true,code:result.code,retryAfter})
        check(result.code !== -101, "请先登录 B站")
        check(result.code === 0, "B站 " + result.code + " " + result.message)
        return result.data
    }
    try {
        check(location.origin === "https://api.bilibili.com")
        let initial
        if (!plan.uid && plan.navigation) {
            try { initial=JSON.parse(document.body.innerText) } catch {}
            if ([-412,-352,-509,-799].includes(initial?.code))
                throw Object.assign(new Error("B 站限制访问"),{pause:true,code:initial.code})
            check(!initial || initial.code===0,"登录状态无效，请重新确认")
        }
        const nav = initial?.data || await request("/x/web-interface/nav")
        check(nav?.isLogin && nav.mid, "请先登录 B站")
        const uid = String(nav.mid)
        if (plan.uid) {
            check(uid === plan.uid, "B站登录账号已变化")
            for (const op of plan.actions) {
                if (op.kind === "membership") {
                    const known = plan.confirmedAids?.[op.bv]
                    const video = typeof known === "string" && /^[1-9]\d*$/.test(known)
                        ? {aid:known,bvid:op.bv} : await request("/x/web-interface/view", {bvid: op.bv})
                    check(video?.aid && video.bvid === op.bv)
                    await request(fav + "resource/deal", {
                        rid: video.aid, type: 2, add_media_ids: op.add.join(","), del_media_ids: op.del.join(",")
                    }, true)
                } else if (op.kind === "create") {
                    await request(fav + "folder/add", {title: op.title, privacy: 1}, true)
                } else if (op.kind === "rename") {
                    const f = await request(fav + "folder/info", {media_id: op.id})
                    check(String(f.id) === op.id && String(f.mid) === uid && f.title === op.old &&
                          Number.isInteger(f.attr) && typeof f.intro === "string" && typeof f.cover === "string")
                    await request(fav + "folder/edit", {media_id: op.id, title: op.title,
                        intro: f.intro, cover: f.cover, privacy: f.attr & 1}, true)
                } else check(false)
            }
            send({done:true})
            return
        }
        check(!plan.bound || uid === plan.bound, "B站账号与素材库绑定账号不一致")
        async function directory() {
            const data = await request(fav + "folder/created/list-all", {up_mid:uid})
            const list = data?.list
            check(Array.isArray(list) && data.count === list.length, "收藏夹目录不完整")
            const ids = new Set()
            for (const f of list) {
                const id = String(f?.id)
                check(String(f?.mid) === uid && typeof f.title === "string" && f.title.trim() &&
                      /^[1-9]\d*$/.test(id) && !ids.has(id), "收藏夹目录无效")
                ids.add(id)
            }
            return {list,ids}
        }
        const {list,ids:directoryIds} = await directory()
        const removed = Object.keys(plan.previous || {}).filter(id=>!directoryIds.has(id))
        if (removed.length) {
            // No member-count comparison: invalid videos cannot prove a folder was deleted.
            check(list.length>0, "收藏夹目录异常为空，保留本地目录")
            const again = await directory()
            check(again.ids.size===directoryIds.size && list.every(f=>again.ids.has(String(f.id))),
                  "两次收藏夹目录不一致，等待下轮核对")
        }
        const cache = plan.cache?.uid === uid ? plan.cache.entries || {} : {}
        const folders = [], pending = new Map(), details = new Map()
        const folderIds = new Set()
        const previous = plan.previous || {}
        const now = Date.now()
        const age = f => now - (previous[f.id]?.checked_ms || 0)
        const due = f => !previous[f.id]?.checked_ms || previous[f.id].reported !== (f.media_count ?? null)
        const priority = f => String(f.id) === plan.focus
        // Inspect the active folder first, then changed folders, then rotate older checks.
        const excluded = new Set(plan.excluded || [])
        const targets = new Set(plan.targets || [])
        if (targets.size) {
            check(plan.bound === uid && [...targets].every(id => directoryIds.has(id) && previous[id] && !excluded.has(id)),
                  "待同步的收藏夹已变化，请核对绑定，已保留队列")
        }
        if (plan.refresh) check(!targets.size && plan.bound === uid && previous[plan.refresh] &&
            directoryIds.has(plan.refresh) && !excluded.has(plan.refresh), "目标收藏夹已变化，请核对绑定")
        const candidates = list.filter(f => !excluded.has(String(f.id))).filter(f => plan.refresh ? String(f.id) === plan.refresh : targets.size ? (targets.has(String(f.id)) || plan.reviewConflicts ||
                (previous[f.id] && due(f))) :
            !plan.auto || due(f) || (priority(f) && age(f) >= 900000) || age(f) >= 7*86400000)
        candidates.sort((a,b)=>Number(priority(b))-Number(priority(a)) ||
            Number(due(b))-Number(due(a)) || age(b)-age(a))
        const limit = targets.size ? candidates.length : plan.directoryOnly ? 0 : plan.auto ? 3 : candidates.length
        const selected = new Set(candidates.slice(0,limit))
        const skipped = []
        const more = candidates.slice(limit).some(due)
        list.sort((a,b)=>Number(priority(b))-Number(priority(a)))
        const confirmedAids = {}
        const validBV = v => /^BV[a-zA-Z0-9]{10}$/.test(v)
        for (let i=0; i<list.length; ++i) {
            // Reorder remaining checks at folder boundaries, keeping the original request budget.
            const next = plan.focus ? list.findIndex((f,j)=>j>=i && selected.has(f) && priority(f)) : -1
            if (next>i) [list[i],list[next]]=[list[next],list[i]]
            const f = list[i]
            const id = String(f.id)
            check(String(f.mid) === uid && typeof f.title === "string" && /^[1-9]\d*$/.test(id) && !folderIds.has(id))
            folderIds.add(id)
            if (!selected.has(f)) {
                skipped.push({id,title:f.title,skip:true,videos:{}})
                continue
            }
            send({progress:folders.length+1, total:selected.size, folderTitle:f.title, folderId:id,
                  upcoming:list.slice(i+1).filter(item=>selected.has(item)).map(item=>String(item.id))})
            const rows = await request(fav + "resource/ids", {media_id:id})
            check(Array.isArray(rows), "未取得收藏夹 ID 清单，本轮未合并")
            const seen = new Set(), aids = []
            for (const row of rows) {
                check(Number.isInteger(row?.type))
                if (row.type !== 2) continue
                const aid = String(row.id)
                check(/^[1-9]\d*$/.test(aid) && !seen.has(aid), "视频 ID 缺失或重复")
                seen.add(aid)
                const bv = row.bvid || row.bv_id || ""
                check(!bv || validBV(bv))
                if (targets.size && bv) {
                    check(!confirmedAids[bv] || confirmedAids[bv] === aid)
                    confirmedAids[bv] = aid
                }
                aids.push(aid)
                const hit = cache[aid]
                if (hit && validBV(hit.bv) && (!bv || hit.bv === bv)
                    && typeof hit.title === "string" && hit.title && hit.expires > Date.now()) {
                    details.set(aid, hit)
                } else {
                    check(!bv || !pending.get(aid) || pending.get(aid) === bv)
                    pending.set(aid, bv || pending.get(aid) || "")
                }
            }
            const gap = Number.isSafeInteger(f.media_count) ? Math.max(0, f.media_count - rows.length) : 0
            folders.push({id, title:f.title, aids, gap, reported:f.media_count ?? null})
        }

        // Metadata is reusable across folders. A checkpoint never commits membership changes.
        const ids = [...pending.keys()], batchSize = 20
        for (let i = 0; i < ids.length; i += batchSize) {
            send({details:true, progress:i/batchSize+1, total:Math.ceil(ids.length/batchSize), completed:i, videos:ids.length})
            const batch = ids.slice(i,i+batchSize)
            const rows = await request(fav + "resource/infos", {
                resources: batch.map(id => id+":2").join(","), platform:"web"
            })
            check(Array.isArray(rows), "未取得视频详情，本轮未合并")
            const entries = {}, seen = new Set()
            for (const item of rows) {
                const aid = String(item.id)
                check(item.type === 2 && batch.includes(aid) && !seen.has(aid))
                seen.add(aid)
                const bv = item.bvid || item.bv_id || pending.get(aid)
                if (!validBV(bv) || item.attr === 1 || item.attr === 9 ||
                    typeof item.title !== "string" || !item.title || item.title === "已失效视频") continue
                check(!pending.get(aid) || pending.get(aid) === bv)
                // Spread refreshes over days 7 to 13.
                entries[aid] = {bv, title:item.title, cover:item.cover || "", expires:Date.now() + (7 + Number(aid)%7)*86400000}
                details.set(aid, entries[aid])
            }
            if (Object.keys(entries).length) send({checkpoint:{uid,entries}})
        }
        const snapshot = folders.map(({id,title,aids,gap,reported})=>{
            const videos = {}
            let missing = gap
            const unavailable = []
            for (const aid of aids) {
                const info = details.get(aid)
                if (info) videos[info.bv] = info.title
                else {
                    missing++
                    const bv = pending.get(aid)
                    if (validBV(bv)) unavailable.push(bv)
                }
            }
            return {id,title,reported,videos,...(missing ? {missing} : {}),...(unavailable.length ? {unavailable} : {})}
        })
        send({confirmedAids,snapshot:{uid, ...(plan.refresh ? {refresh:plan.refresh} : {}), ...(targets.size ? {targets:[...targets]} : {}), folders:snapshot.concat(skipped), ...(removed.length ? {removed} : {})}, more})

    } catch (e) {
        send({error:String(e.message).slice(0,180), pause:e.pause === true,code:e.code,retryAfter:e.retryAfter})
    }
})
