#include "BiliSync.h"
#include "Recovery.h"
#include "RequestPolicy.h"
#include <QTimer>
#include <QSet>
#include <QStandardPaths>
#include "../../src/nucleo.h"
#include "../../src/video_web_window.h"
#include <QSettings>
#include <QJsonArray>
#include "../core/Checkpoint.h"
#include <QDir>
#include <QFileInfo>

BiliSync::BiliSync(Nucleo *core) : QObject(core), m_nucleo(core) { iniciarBili(); }
// Authentication is managed by BiliModule.
bool BiliSync::biliActivo() const
{
    return !m_nucleo->raiz().isEmpty() && QSettings().value("bili/" + m_nucleo->raiz(), false).toBool();
}

void BiliSync::activarBili(bool enabled)
{
#ifdef Q_OS_WIN
    if (m_nucleo->raiz().isEmpty()) return;
    QSettings().setValue("bili/" + m_nucleo->raiz(), enabled);
    if (enabled) syncBili(true);
    else finBili(QStringLiteral("已暂停 B站同步，本地内容保留"), false);
#else
    emit aviso(QStringLiteral("需要 Windows WebView2"), true);
#endif
}

void BiliSync::finBili(const QString &msg, bool error)
{
#ifdef Q_OS_WIN
    if (m_running && m_elapsed.isValid())
        BiliPolicy::log(BiliPolicy::Sync,error?"sync-error":"sync-end",0,m_elapsed.elapsed());
    BiliPolicy::syncActive = false;
    const bool quick=!m_refresh.isEmpty();
    m_refresh.clear();
    if (!biliActivo() || (error && !m_verify)) m_refreshQueue.clear();
    m_running = false;
    m_readingFolder.clear();
    m_upcoming.clear();
    m_recovery = {};
    m_recoveryUid.clear();
    m_pendingActions = 0;
    m_queueHint.clear();
    m_stageProgress = -1;
    m_permit->stop();
    m_watchdog->stop();
    if (!biliActivo()) m_debounce->stop();
    if (m_bili) {
        auto *page = static_cast<VideoWeb *>(m_bili.data());
        m_bili = nullptr;
        page->deleteLater();
    }
    m_waiting = false;
    m_biliError = error;
    m_biliStatus = msg;
    emit estadoBili();
    if (!msg.isEmpty() && (quick || m_manual || error || !biliActivo())) emit aviso(msg, error);
    if (!m_refreshQueue.isEmpty() && !m_debounce->isActive()) m_debounce->start(500);
#endif
}

void BiliSync::reloadFolders()
{
    QFile file(m_nucleo->raiz()+"/bilibili.json");
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto state=QJsonDocument::fromJson(file.readAll()).object();
    QJsonObject next;
    QSet<QString> pending;
    for (auto entry:state["pending"].toObject())
        for (const auto &key:entry.toObject()["desired"].toObject().keys()) pending.insert(key);
    const auto bindings=state["folders"].toObject();
    for (auto it=bindings.begin();it!=bindings.end();++it) {
        const auto b=it.value().toObject();
        next[b["local"].toString()]=QJsonObject{{"title",b["title"]},{"hidden",b["hidden"].toBool()},{"remote",it.key()},{"checked_ms",b["checked_ms"]},
            {"disabled",b["disabled"].toBool()},{"pending",pending.contains(it.key())}};
    }
    auto moves = state["pending"].toObject();
    if (!moves.isEmpty() && cache["uid"] == state["uid"]) {
        for (const auto &v : cache["entries"].toObject()) {
            const auto info = v.toObject();
            const auto bv = info["bv"].toString();
            if (!moves.contains(bv)) continue;
            auto op = moves[bv].toObject();
            op["title"] = info["title"];
            moves[bv] = op;
        }
    }
    const auto conflicts = state["conflicts"].toObject();
    for (auto it=conflicts.begin(); it!=conflicts.end(); ++it) {
        if (!moves.contains(it.key())) continue;
        auto op=moves[it.key()].toObject();
        op["conflict"]=it.value();
        moves[it.key()]=op;
    }
    if (moves!=m_moves || next!=m_folders) {
        m_moves=moves;
        m_folders=next;
        emit foldersChanged();
    }
}

void BiliSync::setFolders(const QJsonObject &changes)
{
    // Preferences and snapshot merges share the serialized library command queue.
    // Rust checks the current pending bindings before committing the selection.
    if (!changes.isEmpty()) m_nucleo->setBiliPreference(changes);
}

void BiliSync::iniciarBili()
{
#ifdef Q_OS_WIN
    connect(m_nucleo, &Nucleo::listo, this, &BiliSync::estadoBili);
    connect(m_nucleo,&Nucleo::listo,this,&BiliSync::reloadFolders);
    connect(m_nucleo,&Nucleo::biliPreferencesChanged,this,[this] {
        const auto before=m_folders;
        reloadFolders();
        for (const auto &key:before.keys())
            if (before[key].toObject()["disabled"].toBool() && !m_folders.value(key).toObject()["disabled"].toBool()
                && biliActivo()) m_debounce->start(15000);
    });
    reloadFolders();
    m_permit = new QTimer(this);
    m_permit->setSingleShot(true);
    m_permit->setTimerType(Qt::PreciseTimer);
    connect(m_permit, &QTimer::timeout, this, [this] {
        if (m_running) reserveRequest(m_bili.isNull());
    });
    m_watchdog = new QTimer(this);
    m_watchdog->setSingleShot(true);
    connect(m_watchdog, &QTimer::timeout, this, [this] {
        if (!m_running) return;
        const bool verify = !m_verify && QSettings().contains("bili/pending/"+m_nucleo->raiz());
        finBili(verify ? QStringLiteral("写入超时，15 秒后自动核对") : QStringLiteral("B站同步超时"), true);
        if (verify) m_debounce->start(15000);
    });
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    connect(m_debounce, &QTimer::timeout, this, [this] { syncBili(); });
    connect(m_nucleo, &Nucleo::cambioParaBili, this, [this](const QJsonObject &cmd) {
        if (cmd["tipo"] == "bili_queue") reloadFolders();
        if (!biliActivo()) return;
        if (cmd["tipo"] == "bili_queue") {
            const int n = cmd["count"].toInt();
            // Supersede a background read or a not-yet-issued plan. Once a
            // write has left the process its readback must finish first.
            if (m_running && !m_waiting && !m_verify &&
                !QSettings().contains("bili/pending/"+m_nucleo->raiz()))
                finBili(QString(),false);
            if (!m_running) {
                m_biliStatus = n ? QStringLiteral("待同步 %1 条视频").arg(n)
                                 : QStringLiteral("收藏变更已抵消");
                m_biliError = false;
                emit estadoBili();
            }
            if (n) m_debounce->start(15000);
            else if (!m_full && !m_running) m_debounce->stop();
            return;
        }
        QFile file(m_nucleo->raiz() + "/bilibili.json");
        if (!file.open(QIODevice::ReadOnly)) return;
        const auto state = QJsonDocument::fromJson(file.readAll()).object();
        QSet<QString> linked;
        linked.insert(state["root"].toString());
        for (const auto &v : state["folders"].toObject())
            linked.insert(v.toObject()["local"].toString());
        linked.remove(QString());
        bool relevant = linked.contains(cmd["id"].toString()) ||
                        linked.contains(cmd["padre"].toString()) ||
                        linked.contains(cmd["carpeta"].toString());
        for (const auto &key : {"anadir", "quitar"})
            for (const auto &v : cmd[key].toArray())
                relevant |= linked.contains(v.toString());
        if (!relevant) return;
        if (cmd["cmd"] == "carpetas_de_elementos") {
            // Bound membership edits are scheduled by the durable Rust queue.
            bool structural = false;
            for (auto key : {"anadir","quitar"})
                for (auto v : cmd[key].toArray())
                    structural |= !linked.contains(v.toString()) || v == state["root"];
            if (!structural) return;
        }
        m_full = true;
        m_debounce->start(15000);
    });
    auto *poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, [this] { if (!m_running) syncBili(); });
    poll->setSingleShot(true);
    connect(this, &BiliSync::estadoBili, this, [this,poll] {
        if (!m_running && biliActivo()) poll->start(3600000);
        else poll->stop();
    });
    m_debounce->start(2500);
    connect(m_nucleo, &Nucleo::planBili, this, [this](const QJsonObject &plan) {
        reloadFolders();
        if (!m_bili || !m_waiting || !biliActivo()) return;
        m_waiting = false;
        if (plan.contains("error")) return finBili(plan["error"].toString(), true);
        if (!m_refresh.isEmpty()) {
            QString text=QStringLiteral("已更新「%1」").arg(static_cast<VideoWeb *>(m_bili.data())->initial["refreshTitle"].toString());
            if (plan["missing"].toInt()) text+=QStringLiteral(" · 部分视频不可用，已保留原关联");
            if (m_verify) text+=QStringLiteral(" · 上次写入仍待确认");
            return finBili(text,false);
        }
        if (plan["replan"].toBool()) {
            finBili(QStringLiteral("收藏变更已更新，重新核对相关文件夹"),false);
            m_debounce->start(1500);
            return;
        }
        if (plan["verify_all"].toBool()) {
            m_full = true;
            finBili(QStringLiteral("正在核对跨收藏夹变动…"), false);
            m_debounce->start(1500);
            return;
        }
        auto actions = plan["actions"].toArray();
        m_recovery = {};
        const int conflicts = plan["conflicts"].toInt();
        if (m_verify && plan["targeted"].toBool()) {
            // Forget completed endpoints even when another video remains blocked.
            QSettings settings;
            const auto key = "bili/pending/"+m_nucleo->raiz();
            const auto tried = settings.value(key).toStringList();
            QStringList keep;
            for (const auto &endpoint : tried) {
                const auto parts = endpoint.split('/');
                if (parts.size()!=3) continue;
                const auto desired=m_moves.value(parts[0]).toObject()["desired"].toObject();
                if (desired[parts[2]]==QJsonValue(parts[1]=="add")) keep.append(endpoint);
            }
            if (keep!=tried && !tried.isEmpty()) settings.setValue(key,keep);
        }
        if (conflicts && actions.isEmpty())
            return finBili(QStringLiteral("%1 条收藏归属冲突，已暂停这些写回，请查看同步任务").arg(conflicts),true);
        if (m_verify) {
            const auto key = "bili/pending/"+m_nucleo->raiz();
            if (actions.isEmpty()) {
                QSettings().remove(key);
                m_verify=false;
            } else if (plan["missing"].toInt()) {
                return finBili(QStringLiteral("远端数据不完整，已保留待核对变更"),true);
            } else if (plan["targeted"].toBool()) {
                if (m_round == 1 && m_recoveryUid.isEmpty()) {
                    finBili(QStringLiteral("部分变更尚未生效，15 秒后自动复核"),false);
                    m_debounce->start(15000);
                    return;
                }
                const auto tried = QSettings().value(key).toStringList();
                actions = BiliRecovery::remaining(actions, m_manual && !m_round ? QStringList{} : tried);
                if (actions.isEmpty() || m_round > 0)
                    return finBili(QStringLiteral("补交后仍有变更未生效，请核对 B 站后点「立即同步」"),true);
                m_recovery = actions;
                m_recoveryUid = plan["uid"].toString();
            } else if (!m_manual || m_round > 0) {
                return finBili(QStringLiteral("收藏夹结构变更待确认，请核对后点「立即同步」"),true);
            }
        }
        if (plan["actions"].toArray().isEmpty()) {
            QString msg = m_more ? QStringLiteral("正在分批同步，已更新目录")
                : QStringLiteral("共 %1 个收藏夹，本轮核对 %2 个").arg(plan["count"].toInt()).arg(plan["checked"].toInt());
            if (plan["targeted"].toBool()) {
                msg=QStringLiteral("收藏变更已核对 · %1 个相关收藏夹").arg(plan["checked"].toInt());
                if (m_full && !m_debounce->isActive()) m_debounce->start(3000);
            } else if (m_more && !m_debounce->isActive()) m_debounce->start(3000);
            if (const int removed=plan["removed"].toInt())
                msg+=QStringLiteral("，已移除 %1 个远端已删除的收藏夹").arg(removed);
            if (const int archived=plan["archived"].toInt())
                msg+=QStringLiteral("，其中 %1 个已转为本地文件夹").arg(archived);
            const int missing = plan["missing"].toInt();
            if (missing) msg += QStringLiteral("，%1 项未能读取，原有关联已保留").arg(missing);
            return finBili(msg, false);
        }
        if (++m_round > 2) return finBili(QStringLiteral("B站变更尚未确认，请稍后重新同步"), true);
        m_pendingActions=actions.size();
        m_biliStatus=(m_recovery.isEmpty() ? QStringLiteral("待提交 %1 项收藏变更")
                                          : QStringLiteral("已核对，待补交 %1 项收藏变更")).arg(m_pendingActions);
        emit estadoBili();
        auto *page = static_cast<VideoWeb *>(m_bili.data());
        auto batch = plan;
        batch["actions"] = actions;
        if (plan["targeted"].toBool())
            batch["confirmedAids"] = page->initial.take("confirmedAids");
        page->run(batch);
    });
#endif
}

void BiliSync::syncBili(bool manual)
{
#ifdef Q_OS_WIN
    if (!biliActivo()) return;
    if (m_running) {
        if (manual) emit aviso(QStringLiteral("B站收藏夹正在同步"), false);
        else m_debounce->start(5000);
        return;
    }
    if (BiliPolicy::offline() || BiliPolicy::paused()) {
        m_biliStatus=QStringLiteral("后台任务已暂停");
        emit estadoBili();
        m_debounce->start(5000);
        return;
    }
    m_write = false;
    m_verify = QSettings().contains("bili/pending/"+m_nucleo->raiz());
    // Pending writes with a journal are verified against their endpoints only.
    m_manual = manual;
    m_round = 0;
    m_recovery = {};
    m_recoveryUid.clear();
    if (manual) emit aviso(QStringLiteral("正在读取 B站收藏夹…"), false);
    if (!manual && !m_refreshQueue.isEmpty()) m_refresh=m_refreshQueue.takeFirst();
    else m_debounce->stop();
    m_elapsed.start();
    m_running = true;
    m_more = false;
    m_biliStatus = QStringLiteral("准备核对 B 站收藏夹…");
    m_biliError = false;
    emit estadoBili();
    reserveRequest(true);
#endif
}


void BiliSync::refreshFolder(const QString &local)
{
#ifdef Q_OS_WIN
    const auto f=m_folders.value(local).toObject();
    const auto remote=f["remote"].toString();
    if (!biliActivo() || f["disabled"].toBool() || remote.isEmpty())
        return emit aviso(QStringLiteral("请先启用 B 站和此收藏夹的同步"),true);
    if (m_refresh==remote || m_refreshQueue.contains(remote) || m_readingFolder==remote)
        return emit aviso(QStringLiteral("该收藏夹正在更新或已排队"),false);
    m_refreshQueue.append(remote);
    emit estadoBili();
    emit aviso(QStringLiteral("已优先排队更新「%1」").arg(f["title"].toString()),false);
    if (!m_running) syncBili();
#endif
}

void BiliSync::focusFolder(const QString &local)
{
    m_focus = local;
    const auto f=m_folders.value(local).toObject();
    if (f.isEmpty() || f["disabled"].toBool() || !biliActivo()) return;
    if (QDateTime::currentMSecsSinceEpoch()-f["checked_ms"].toInteger()>=900000 && !m_debounce->isActive())
        m_debounce->start(2000);
}

void BiliSync::restricted(const QString &reason, qint64 wait)
{
    QSettings().setValue("bili/" + m_nucleo->raiz(), false);
    finBili(reason + (wait > 0 ? QStringLiteral(" · %1 后可手动恢复")
        .arg(QDateTime::currentDateTime().addMSecs(wait).toString("MM-dd HH:mm")) : QString()), true);
}

void BiliSync::reserveRequest(bool opening)
{
#ifdef Q_OS_WIN
    if (!biliActivo()) return;
    if (BiliPolicy::offline() || BiliPolicy::paused()) {
        if (!m_refresh.isEmpty()) m_refreshQueue.prepend(m_refresh);
        finBili(QStringLiteral("后台任务已暂停"),false);
        m_debounce->start(5000);
        return;
    }
    const auto slot = BiliPolicy::enter(m_write ? BiliPolicy::Edit : BiliPolicy::Sync);
    if (slot.failed) return restricted(QStringLiteral("无法读取同步配额，已暂停"), 0);
    if (slot.blocked) {
        if (!m_refresh.isEmpty()) m_refreshQueue.prepend(m_refresh);
        finBili(QStringLiteral("访问冷却中 · %1 后恢复").arg(QDateTime::currentDateTime().addMSecs(slot.waitMs).toString("MM-dd HH:mm:ss")),false);
        m_debounce->start(BiliPolicy::delay(slot.waitMs)+250);
        return;
    }
    if (slot.waitMs) {
        if (slot.waitMs >= 30000) {
            m_queueHint = QStringLiteral("排队中 · %1 继续 · ")
                .arg(QDateTime::currentDateTime().addMSecs(slot.waitMs).toString("HH:mm:ss"));
            emit estadoBili();
        }
        m_permit->start(int(qMin<qint64>(slot.waitMs,3600000)));
        return;
    }
    if (!m_queueHint.isEmpty()) {
        m_queueHint.clear();
        emit estadoBili();
    }
    BiliPolicy::syncActive = true;
    if (opening) {
        openPage();
    } else if (m_bili) {
        m_watchdog->start(300000);
        if (m_write) {
            if (m_pendingActions <= 0) return finBili(QStringLiteral("写入计划已失效，已停止提交"),true);
            m_biliStatus=QStringLiteral("正在提交收藏变更 · 剩余 %1 项").arg(m_pendingActions);
            m_pendingActions=qMax(0,m_pendingActions-1);
            emit estadoBili();
            QSettings settings;
            const auto key = "bili/pending/"+m_nucleo->raiz();
            if (!m_recovery.isEmpty()) {
                const auto op = m_recovery.at(m_recovery.size()-1-m_pendingActions).toObject();
                QFile journal(m_nucleo->raiz()+"/bilibili.json");
                if (!journal.open(QIODevice::ReadOnly) ||
                    !BiliRecovery::current(QJsonDocument::fromJson(journal.readAll()).object(),m_recoveryUid,op)) {
                    finBili(QStringLiteral("收藏变更已更新，重新核对"),false);
                    m_debounce->start(15000);
                    return;
                }
                auto tried = settings.value(key).toStringList();
                tried.append(BiliRecovery::endpoints(op));
                tried.removeDuplicates();
                settings.setValue(key,tried);
            } else settings.setValue(key,true);
            settings.sync();
            if (settings.status()!=QSettings::NoError) return finBili(QStringLiteral("无法保存写入检查点"),true);
        }
        static_cast<VideoWeb *>(m_bili.data())->post({{"granted",true},{"focus",m_folders.value(m_focus).toObject()["remote"].toString()}});
    }
#endif
}

void BiliSync::openPage()
{
#ifdef Q_OS_WIN
    auto *page = new VideoWeb(QUrl("https://api.bilibili.com/x/web-interface/nav"), [](QJsonObject) {});
    page->onRestriction = BiliPolicy::monitor(BiliPolicy::Sync);
    page->canNavigate = [] { const auto d=BiliPolicy::state(); return !d.failed && !d.blocked && !BiliPolicy::paused(); };
    page->initial["navigation"] = true;
    page->scriptResource = ":/bilibili/sync.js";
    const auto root = m_nucleo->raiz();
    cacheFile = root + "/cache/bilibili/details.json";
    QFile saved(cacheFile);
    cache = {};
    if (saved.open(QIODevice::ReadOnly))
        cache = QJsonDocument::fromJson(saved.readAll()).object();
    QFile mapping(root + "/bilibili.json");
    QJsonObject previous;
    if (mapping.open(QIODevice::ReadOnly)) {
        const auto state = QJsonDocument::fromJson(mapping.readAll()).object();
        page->initial["bound"] = state["uid"];
        QSet<QString> targets;
        for (auto entry : state["pending"].toObject()) {
            const auto desired=entry.toObject()["desired"].toObject();
            for (const auto &key : desired.keys()) targets.insert(key);
        }
        if (!state["conflicts"].toObject().isEmpty()) page->initial["reviewConflicts"]=true;
        if (!m_refresh.isEmpty()) {
            page->initial["refresh"]=m_refresh;
            page->initial["refreshTitle"]=state["folders"].toObject().value(m_refresh).toObject()["title"];
        } else if (!targets.isEmpty())
            page->initial["targets"]=QJsonArray::fromStringList(targets.values());
        const auto folders = state["folders"].toObject();
        QJsonArray excluded;
        for (auto it=folders.begin();it!=folders.end();++it)
            if (it.value().toObject()["disabled"].toBool()) excluded.append(it.key());
        page->initial["excluded"]=excluded;
        for (auto it=folders.begin(); it!=folders.end(); ++it) {
            const auto f = it.value().toObject();
            previous[it.key()] = QJsonObject{{"checked_ms",f["checked_ms"]},{"reported",f["reported"]}};
            if (!m_focus.isEmpty() && f["local"].toString() == m_focus) page->initial["focus"] = it.key();
        }
    }
    if (!m_refresh.isEmpty() && !page->initial.contains("refresh")) {
        page->deleteLater();
        return finBili(QStringLiteral("未读取到 B 站绑定信息"),true);
    }
    const bool first = !page->initial.contains("bound");
    page->initial["directoryOnly"] = first;
    page->initial["auto"] = first || (!m_manual && !m_full && !m_verify);
    page->initial["previous"] = previous;
    if (m_refresh.isEmpty() && !page->initial.contains("targets")) m_full = false;
    page->initial["cache"] = cache;
    m_bili = page;
    m_biliStatus = QStringLiteral("正在同步 B 站收藏夹…");
    m_biliError = false;
    emit estadoBili();
    connect(this, &QObject::destroyed, page, [page] { delete page; });
    m_watchdog->start(300000);
    page->reply = [this,page](const QJsonObject &data) {
        if (m_bili != page || !biliActivo() || m_waiting) return;
        m_watchdog->start(300000);
        if (data["permit"].toBool() || data.contains("snapshot")) BiliPolicy::success(m_write?BiliPolicy::Edit:BiliPolicy::Sync);
        if (data["permit"].toBool()) {
            m_write=data["write"].toBool();
            m_watchdog->stop();
            reserveRequest(false);
            return;
        }
        if (data.contains("error")) {
            if (data["pause"].toBool()) {
                const auto block = BiliPolicy::restrictFor(m_write?BiliPolicy::Edit:BiliPolicy::Sync,data["code"].toInt(),data["retryAfter"].toString());
                if (block.failed) return restricted(QStringLiteral("无法保存冷却记录"),0);
                return reserveRequest(false);
            }
            if (m_write && !m_verify && QSettings().contains("bili/pending/"+m_nucleo->raiz())) {
                finBili(data["error"].toString()+QStringLiteral(" · 15 秒后自动核对"),true);
                m_debounce->start(15000);
                return;
            }
            return finBili(data["error"].toString(), true);
        }
        if (data.contains("checkpoint")) {
            const auto batch = data["checkpoint"].toObject();
            if (cache["uid"] != batch["uid"]) cache = {{"uid",batch["uid"]}};
            auto entries = cache["entries"].toObject();
            const auto delta = batch["entries"].toObject();
            for (auto it = delta.begin(); it != delta.end(); ++it)
                entries.insert(it.key(), it.value());
            cache["entries"] = entries;
            if (!NetworkCache::save(cacheFile,cache))
                return finBili(QStringLiteral("无法保存 B 站详情缓存，已停止本轮同步"), true);
            emit detailsReady(delta);
            page->initial["cache"] = cache;
            return;
        }
        if (data.contains("progress")) {
            // Progress arrives before each request. Only previous work is complete.
            const bool details = data["details"].toBool();
            const int total = data[details ? "videos" : "total"].toInt();
            const int completed = details ? data["completed"].toInt() : data["progress"].toInt()-1;
            if (total<=0 || completed<0 || completed>=total) return;
            m_readingFolder = data["folderId"].toString();
            m_upcoming.clear();
            for (const auto &id : data["upcoming"].toArray()) m_upcoming.append(id.toString());
            m_stageProgress = double(completed)/total;
            m_biliStatus = details
                ? QStringLiteral("读取视频详情 · 已处理 %1/%2").arg(completed).arg(total)
                : QStringLiteral("核对收藏夹 · 已完成 %1/%2 · %3").arg(completed).arg(total)
                    .arg(data["folderTitle"].toString().simplified().left(60));
            emit estadoBili();
        } else if (data["done"].toBool()) {
            m_biliStatus=QStringLiteral("正在读回核对收藏变更…");
            emit estadoBili();
            m_verify=true;
            page->initial["navigation"]=false;
            page->initial["directoryOnly"] = false;
            page->initial["auto"] = false;
            QTimer::singleShot(1800, page, [page] { page->run(page->initial); });
        } else if (data["snapshot"].isObject()) {
            m_readingFolder.clear();
            m_upcoming.clear();
            emit estadoBili();
            // A post-write readback must compare against this round's directory.
            QJsonObject current;
            for (const auto &entry : data["snapshot"].toObject()["folders"].toArray()) {
                const auto f=entry.toObject();
                const auto id=f["id"].toString();
                current.insert(id,f["skip"].toBool() ? page->initial["previous"].toObject()[id].toObject()
                    : QJsonObject{{"reported",f["reported"]},{"checked_ms",QDateTime::currentMSecsSinceEpoch()}});
            }
            page->initial["previous"]=current;
            page->initial["confirmedAids"]=data["confirmedAids"].toObject();
            m_more = data["more"].toBool();
            m_waiting = true;
            m_stageProgress = -1;
            m_biliStatus = QStringLiteral("读取完成，正在更新本地素材库…");
            emit estadoBili();
            const auto snapshot=data["snapshot"].toObject();
            if (snapshot.value("refresh").toString()!=m_refresh)
                return finBili(QStringLiteral("返回的收藏夹与请求不一致，已取消更新"),true);
            m_nucleo->sincronizarBili(snapshot);
        } else finBili(QStringLiteral("B站响应无效"), true);
    };
#endif
}
