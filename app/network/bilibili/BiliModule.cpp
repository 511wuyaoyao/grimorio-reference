#include "../core/CoverCache.h"
#include "BiliModule.h"
#include <algorithm>
#include "RequestPolicy.h"
#include "../../src/video_web_window.h"
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include <QSaveFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QEvent>
#include <QUrlQuery>

namespace {
bool valid(const QString &bv) {
    static const QRegularExpression pattern("^BV[A-Za-z0-9]{10}$");
    return pattern.match(bv).hasMatch();
}
} // namespace
BiliModule::BiliModule(const QString &root)
    : preferred(QSettings().value("bili/defaultQuality", 0).toInt()),
      status(QStringLiteral("登录状态待确认")), folder(root + "/cache/bilibili/covers") {
    connect(this,&BiliModule::profileChanged,this,[this] { views.clear(); viewExpiry.clear(); });
    cooldownTimer.setSingleShot(true);
    connect(&cooldownTimer, &QTimer::timeout, this, [this] {
        const auto d = BiliPolicy::state();
        if (d.blocked) return showCooldown(d.waitMs);
        message.clear();
        emit accountChanged();
    });
    queueTimer.setSingleShot(true);
    connect(&queueTimer, &QTimer::timeout, this, &BiliModule::pump);
    for (const auto &file : QDir(folder).entryInfoList({"BV*.jpg"}, QDir::Files))
        if (file.size() > 0 && valid(file.baseName()))
            saved.insert(file.baseName());
    activity.start();
    QCoreApplication::instance()->installEventFilter(this);
    idleTimer.setInterval(5000);
    connect(&idleTimer,&QTimer::timeout,this,[this] {
        if (!queueTimer.isActive() && !coverPage && idle() &&
            (!missingImages.isEmpty() || !missingUrls.isEmpty())) pump();
    });
    idleTimer.start();
    persistTimer.setSingleShot(true);
    connect(&persistTimer,&QTimer::timeout,this,&BiliModule::saveUrls);
    QFile addresses(root + "/cache/bilibili/cover-urls.json");
    if (addresses.open(QIODevice::ReadOnly)) {
        const auto data=QJsonDocument::fromJson(addresses.readAll()).object();
        for (auto it=data.begin(); it!=data.end(); ++it)
            remember(it.key(),QUrl(it.value().toString()));
        dirtyUrls.clear();
        persistTimer.stop();
    }
    QFile file(root + "/cache/bilibili/details.json");
    if (file.open(QIODevice::ReadOnly)) {
        const auto entries = QJsonDocument::fromJson(file.readAll()).object()["entries"].toObject();
        // The dedicated URL store can be newer than the sync checkpoint.
        for (auto it=entries.begin(); it!=entries.end(); ++it) {
            const auto entry=it.value().toObject();
            const auto bv=entry["bv"].toString();
            if (!valid(bv)) continue;
            aids.insert(bv,it.key());
            if (!urls.contains(bv)) remember(bv,QUrl(entry["cover"].toString()));
        }
    }
}
bool BiliModule::eventFilter(QObject *, QEvent *event) {
    switch (event->type()) {
    case QEvent::KeyPress: case QEvent::MouseMove: case QEvent::MouseButtonPress:
    case QEvent::Wheel: case QEvent::TouchBegin: case QEvent::TouchUpdate:
        activity.restart();
        break;
    default: break;
    }
    return false;
}
bool BiliModule::idle() const {
    return activity.elapsed()>=15000 && !page && !loginWindow && !checkingNow &&
           !BiliPolicy::syncActive && !offline() && !backgroundPaused();
}
void BiliModule::setCatalog(const QJsonObject &cards) {
    catalog.clear();
    cardCodes.clear();
    missingImages.clear();
    missingUrls.clear();
    for (auto it=cards.begin(); it!=cards.end(); ++it) {
        const auto bv=it.value().toString();
        if (!valid(bv)) continue;
        cardCodes.insert(it.key(),bv);
        catalog.insert(bv);
        if (!saved.contains(bv)) missingImages.insert(bv);
        if (!urls.contains(bv)) missingUrls.insert(bv);
    }
    ++catalogVersion;
    setFocusItems(focusItems);
    emit catalogChanged();
}
void BiliModule::saveUrls() {
    if (dirtyUrls.isEmpty()) return;
    const QString path=QFileInfo(folder).absolutePath()+"/cover-urls.json";
    auto fail=[this] {
        coverWarning=QStringLiteral("封面地址暂未保存，请检查素材库同步状态。");
        emit coversChanged();
        persistTimer.start(60000);
    };
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return fail();
    QJsonObject merged;
    QFile old(path);
    if (old.exists()) {
        if (!old.open(QIODevice::ReadOnly)) return fail();
        const auto doc=QJsonDocument::fromJson(old.readAll());
        old.close();
        if (!doc.isObject()) return fail();
        merged=doc.object();
    }
    for (const auto &key : dirtyUrls)
        merged.insert(key,urls.value(key).toString(QUrl::FullyEncoded));
    QSaveFile file(path);
    const auto bytes=QJsonDocument(merged).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) return fail();
    dirtyUrls.clear();
    if (!coverWarning.isEmpty()) { coverWarning.clear(); emit coversChanged(); }
}
void BiliModule::watch(const QString &bv, bool active) {
    if (!valid(bv))
        return;
    if (active)
        ++viewers[bv];
    else if (viewers.contains(bv) && --viewers[bv] <= 0) {
        viewers.remove(bv);
        if (bv != currentCover) pending.remove(bv);
    }
}
void BiliModule::updateDetails(const QJsonObject &entries) {
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto info = it.value().toObject();
        const auto bv = info["bv"].toString();
        if (!valid(bv))
            continue;
        aids.insert(bv, it.key());
        remember(bv, QUrl(info["cover"].toString()));
        if (viewers.contains(bv) && urls.contains(bv))
            cover(bv);
    }
}
BiliModule::~BiliModule() {
    QCoreApplication::instance()->removeEventFilter(this);
    saveUrls();
    closePage();
    if (coverPage) {
        coverPage->disconnect(this);
        static_cast<VideoWeb *>(coverPage.data())->reply = [](QJsonObject) {};
        coverPage->deleteLater();
    }
}
bool BiliModule::officialPlayback() const {
    return QSettings().value("bili/officialPlayback",true).toBool();
}
void BiliModule::setOfficialPlayback(bool enabled) {
    if (enabled == officialPlayback()) return;
    QSettings().setValue("bili/officialPlayback",enabled);
    emit playbackChanged();
}
void BiliModule::setQuality(int value) {
    if (preferred == value)
        return;
    preferred = value;
    QSettings().setValue("bili/defaultQuality", value);
    emit qualityChanged();
}
bool BiliModule::offline() const { return BiliPolicy::offline(); }
bool BiliModule::backgroundPaused() const { return BiliPolicy::paused(); }
void BiliModule::setOffline(bool value) {
    QSettings().setValue("bili/offline",value);
    if (value) {
        if (loginWindow) loginWindow->close();
        for (auto *reply : images.findChildren<QNetworkReply*>()) if (reply->isRunning()) reply->abort();
    } else queueTimer.start(300);
    emit accountChanged();
}
void BiliModule::setBackgroundPaused(bool value) {
    QSettings().setValue("bili/backgroundPaused",value);
    if (!value) queueTimer.start(300);
    emit accountChanged();
}
static bool online() {
    auto d = BiliPolicy::state();
    return !d.failed && !d.blocked;
}
void BiliModule::login() {
    const auto d = BiliPolicy::enter(BiliPolicy::Account);
    if (d.blocked) return showCooldown(d.waitMs);
    if (d.failed || d.waitMs) {
        message = d.failed ? (offline() ? QStringLiteral("离线模式已开启") : QStringLiteral("无法读取请求保护记录"))
            : QStringLiteral("正在确认访问恢复，请在 %1 秒后重试").arg((d.waitMs+999)/1000);
        emit accountChanged();
        return;
    }
    if (loginWindow) {
        loginWindow->raise();
        loginWindow->activateWindow();
        return;
    }
    if (!profile.isEmpty()) {
        profile.clear();
        status = QStringLiteral("登录状态待确认");
        emit profileChanged();
        emit accountChanged();
    }
    auto *login = new VideoWeb(QUrl("https://passport.bilibili.com/login"));
    login->onRestriction = BiliPolicy::monitor(BiliPolicy::Account);
    login->canNavigate = online;
    loginWindow = login;
    connect(loginWindow, &QObject::destroyed, this,
            [this] { QTimer::singleShot(200, this, &BiliModule::refresh); });
}
void BiliModule::closePage() {
    requests.clear();
    backups.clear();
    nextOffset.clear();
    resolving = BiliPolicy::resolvingMedia = false;
    if (!page)
        return;
    static_cast<VideoWeb *>(page.data())->reply = [](QJsonObject) {};
    page->deleteLater();
    page = nullptr;
}
void BiliModule::setMediaBackups(const QUrl &primary, const QJsonArray &urls) {
    backups.remove(primary);
    for (const auto &value : urls) {
        const QUrl u(value.toString(), QUrl::StrictMode);
        if (u.isValid() && u.scheme()=="https" && u.host().endsWith(".bilivideo.com") &&
            u.userInfo().isEmpty() && u.port()==-1 && u!=primary) {
            backups.insert(primary,u);
            break;
        }
    }
}
void BiliModule::range(const QUrl &url, qint64 start, qint64 end, Chunk callback) {
    readRange(url,start,end,std::move(callback),false);
}
void BiliModule::readRange(const QUrl &url, qint64 start, qint64 end, Chunk callback, bool retry) {
    auto *web = static_cast<VideoWeb *>(page.data());
    const auto slot = BiliPolicy::enter(BiliPolicy::Media);
    if (!web || slot.failed || slot.blocked || slot.waitMs) {
        callback(0, {});
        return;
    }
    const auto track = url.toString();
    if (start==0 || !nextOffset.contains(track) || nextOffset.value(track)!=start) BiliPolicy::urgent.start();
    nextOffset[track] = end+1;
    const auto id = ++sequence;
    const auto deadline=QUrlQuery(url).queryItemValue("deadline").toLongLong();
    if (deadline>0 && deadline<=QDateTime::currentSecsSinceEpoch()) {
        BiliPolicy::log(BiliPolicy::Media,"range-expired");
        callback(0,{});
        return;
    }
    requests.insert(id,[this,web,url,start,end,retry,callback=std::move(callback)](qint64 size,QByteArray bytes) mutable {
        if (size>0 && size>start && bytes.size()==qMin(size-1,end)-start+1) {
            callback(size,std::move(bytes));
            return;
        }
        const int code=size<0 ? int(-size) : 416;
        const bool transient=code==1 || code==408 || code==416 || (code>=500 && code<=599);
        BiliPolicy::log(BiliPolicy::Media,"range-error",code);
        if (!retry && transient && page==web && !cooling()) {
            const auto next=backups.value(url,url);
            QTimer::singleShot(200,this,[this,guard=QPointer<QWidget>(web),next,start,end,callback=std::move(callback)]() mutable {
                if (!guard || page!=guard) { callback(0,{}); return; }
                readRange(next,start,end,std::move(callback),true);
            });
        } else callback(0,{});
    });
    QTimer::singleShot(9300, web, [this, id] {
        auto timedOut = requests.take(id);
        if (timedOut) timedOut(-408, {});
    });
    web->run(
        {{"range",
          QJsonObject{
              {"url", url.toString(QUrl::FullyEncoded)}, {"start", start}, {"end", end}, {"id", id}}}});
}
void BiliModule::cancel() { closePage(); }
void BiliModule::updateAccount(const QJsonObject &obj) {
    checkingNow = false;
    const auto id = obj["profile"].toString();
    if (id.isEmpty() && !obj["loginRequired"].toBool()) {
        // Failed requests say nothing about the current login.
        message = QStringLiteral("暂时无法核实登录状态，请稍后刷新。");
        emit accountChanged();
        return;
    }
    if (id != profile) {
        profile = id;
        emit profileChanged();
    }
    message.clear();
    confirmed = QDateTime::currentDateTime().toString("MM-dd HH:mm:ss");
    status = id.isEmpty() ? QStringLiteral("未登录") : obj["name"].toString();
    emit accountChanged();
}
void BiliModule::refresh() {
    if (offline() || page || checkingNow || cooling()) return;
    checkingNow = true;
    message.clear();
    emit accountChanged();
    resolve({}, 1, {}, [](QJsonObject) {});
}
void BiliModule::showCooldown(qint64 waitMs) {
    checkingNow = false;
    message = QStringLiteral("访问冷却中，%1 后可刷新状态。")
        .arg(QDateTime::currentDateTime().addMSecs(waitMs).toString("MM-dd HH:mm:ss"));
    cooldownTimer.start(BiliPolicy::delay(waitMs)+250);
    emit accountChanged();
}
void BiliModule::resolve(const QString &bv, int part, std::function<bool(QString)> reuse,
                         std::function<void(QJsonObject)> done) {
    closePage();
    if (!bv.isEmpty()) {
        BiliPolicy::urgent.start();
        currentCover = bv;
        prioritizeCover(bv);
    }
    const auto slot = BiliPolicy::enter(bv.isEmpty()?BiliPolicy::Account:BiliPolicy::Media);
    if (slot.blocked || slot.failed || slot.waitMs) {
        if (slot.blocked) showCooldown(slot.waitMs);
        else if (slot.waitMs && bv.isEmpty()) {
            checkingNow=false;
            message=QStringLiteral("正在确认访问恢复，稍后自动检查登录状态");
            emit accountChanged();
            QTimer::singleShot(BiliPolicy::delay(slot.waitMs)+100,this,&BiliModule::refresh);
        } else updateAccount({});
        done({{"unavailable", true}});
        return;
    }
    auto *web = new VideoWeb(QUrl("https://api.bilibili.com/x/web-interface/nav"), [](QJsonObject) {},false,!bv.isEmpty());
    web->canNavigate = online;
    web->onRestriction = BiliPolicy::monitor(bv.isEmpty()?BiliPolicy::Account:BiliPolicy::Media);
    BiliPolicy::resolvingMedia = !bv.isEmpty();
    page = web;
    resolving = true;
    web->scriptResource = ":/bilibili/playback/media.js";
    web->onChunk=[guard=QPointer<BiliModule>(this),web](OnlineMedia::MediaChunk chunk){
        if(!guard || guard->page!=web) return;
        QTimer::singleShot(0,guard,[guard,web,chunk=std::move(chunk)]()mutable{
            if(!guard || guard->page!=web) return;
            auto callback=guard->requests.take(chunk.id.toInt());
            if(!callback) return;
            BiliPolicy::success(BiliPolicy::Media);
            callback(chunk.size,std::move(chunk.bytes));
        });
    };
    // Defer disposal until after the WebView message callback returns.
    web->reply = [this, web, bv, part, reuse, done](QJsonObject obj) {
        QTimer::singleShot(0, this, [this, web, bv, part, reuse, done, obj] {
            if (page != web)
                return;
            const auto job = bv.isEmpty()?BiliPolicy::Account:BiliPolicy::Media;
            if (obj.contains("view")) {
                auto view=obj["view"].toObject();
                if (view["bvid"].toString()==bv && !bv.isEmpty()) {
                    if (views.size()>=32) { views.clear(); viewExpiry.clear(); }
                    views[bv]=view;
                    viewExpiry[bv]=BiliPolicy::ticks()+300000;
                    remember(bv,QUrl(view["pic"].toString()));
                    prioritizeCover(bv);
                }
                return;
            }
            if (obj["permit"].toBool()) {
                BiliPolicy::success(job);
                const auto d = BiliPolicy::enter(job);
                web->post({{"decision",d.failed || d.waitMs ? "deny":"allow"}});
                return;
            }
            if (obj.contains("profile") || obj.contains("choices") || obj.contains("data"))
                BiliPolicy::success(job);
            if (obj["pause"].toBool()) {
                const auto limit = BiliPolicy::restrictFor(job,obj["code"].toInt(obj["error"].toInt()),obj["retryAfter"].toString());
                if (limit.blocked) showCooldown(limit.waitMs);
            }
            if (obj.contains("chunk")) {
                auto callback = requests.take(obj["chunk"].toInt());
                if (callback) {
                    const int code=obj["error"].toInt(-1);
                    callback(obj["pause"].toBool() ? -429 : (code==-1 ? -1 : -qint64(qMax(2,code))),{});
                }
                return;
            }
            if (!resolving)
                return;
            if (!cooling() && (obj.contains("profile") || obj.contains("loginRequired") || bv.isEmpty()))
                updateAccount(obj);
            if (obj.contains("profile") && !bv.isEmpty()) {
                if (reuse(profile)) {
                    BiliPolicy::log(job,"playlist-hit");
                    resolving = BiliPolicy::resolvingMedia = false;
                    return;
                }
                QJsonObject plan{{"bvid",bv},{"part",part}};
                if (viewExpiry.value(bv)>BiliPolicy::ticks()) {
                    plan["view"]=views.value(bv);
                    BiliPolicy::log(job,"view-hit");
                }
                web->run(plan);
                return;
            }
            resolving = BiliPolicy::resolvingMedia = false;
            if (!obj.contains("choices"))
                closePage();
            if (obj.contains("pic")) {
                remember(bv, QUrl(obj["pic"].toString()));
                prioritizeCover(bv);
            }
            done(obj);
        });
    };
    QTimer::singleShot(22000, web, [this, web] {
        if (resolving && web->reply)
            web->reply({{"timeout", true}});
    });
}

QUrl BiliModule::cachedCover(const QString &bv) {
    if (!valid(bv))
        return {};
    const auto path = folder + "/" + bv + ".jpg";
    // Check the actual path too: OneDrive can deliver a JPEG after startup.
    if (QFileInfo(path).size()>0) {
        saved.insert(bv);
        if (missingImages.remove(bv)) emit coversChanged();
        return QUrl::fromLocalFile(path);
    }
    if (saved.remove(bv) && catalog.contains(bv)) {
        missingImages.insert(bv);
        emit coversChanged();
    }
    const auto fallback = folder + "/frames/" + bv + ".jpg";
    return QFileInfo(fallback).size()>0 ? QUrl::fromLocalFile(fallback) : QUrl{};
}
void BiliModule::prioritizeCover(const QString &bv) {
    // Playback supplies pic itself. Never launch a second metadata lookup here.
    if (bv != currentCover || !valid(bv) || !urls.contains(bv) ||
        downloading.contains(bv) || retryAt.value(bv)>BiliPolicy::now()) return;
    cachedCover(bv);
    if (saved.contains(bv)) return;
    pending.insert(bv);
    queueTimer.start(0);
}
bool BiliModule::cacheFrame(const QString &bv, const QImage &image) {
    if (!valid(bv) || bv!=currentCover || !cachedCover(bv).isEmpty()) return true;
    if (!NetworkCovers::frame(folder,bv,image)) return false;
    emit coverReady(bv);
    return true;
}
QUrl BiliModule::cover(const QString &bv) {
    if (!valid(bv)) return {};
    const auto local=cachedCover(bv);
    if (!local.isEmpty()) return local;
    if (inFlight.contains(bv) || retryAt.value(bv)>BiliPolicy::now()) return {};
    if (viewers.contains(bv) && !downloading.contains(bv) && !pending.contains(bv)) {
        pending.insert(bv);
        if (!queueTimer.isActive() || queueTimer.remainingTime()>30)
            queueTimer.start(20);
    }
    return {};
}
void BiliModule::remember(const QString &bv, QUrl url) {
    if (!valid(bv) || !url.host().endsWith(".hdslb.com") || !url.userInfo().isEmpty() || url.port() != -1 ||
        (!url.scheme().isEmpty() && url.scheme() != "http" && url.scheme() != "https"))
        return;
    url.setScheme("https");
    if (!url.isValid() || url.path().isEmpty() || url.path()=="/") return;
    url.setFragment({});
    if (urls.value(bv)==url) return;
    urls[bv] = url;
    missingUrls.remove(bv);
    dirtyUrls.insert(bv);
    retryAt.remove(bv);
    if (!persistTimer.isActive()) persistTimer.start(500);
}
bool BiliModule::storeCover(const QString &bv, const QByteArray &data) {
    if (!valid(bv) || data.isEmpty() || data.size() > 8 * 1024 * 1024)
        return false;
    if(!NetworkCovers::store(folder,bv,data)) return false;
    saved.insert(bv);
    missingImages.remove(bv);
    retryAt.remove(bv);
    pending.remove(bv);
    emit coverReady(bv);
    emit coversChanged();
    return true;
}
void BiliModule::allowCover() {
    if (!coverPage) return;
    auto *web = static_cast<VideoWeb *>(coverPage.data());
    const auto batch = web->initial["covers"].toObject();
    const bool fill=web->property("fill").toBool();
    bool cancel=offline() || backgroundPaused() || (fill && (!idle() || !pending.isEmpty()));
    for (const auto &bv : batch.keys()) {
        if (urls.contains(bv) || (fill ? !catalog.contains(bv) : !viewers.contains(bv))) cancel=true;
    }
    if (cancel) {
        coverPage=nullptr;
        inFlight.clear();
        web->reply=[](QJsonObject){};
        web->deleteLater();
        for (const auto &key : batch.keys()) if (viewers.contains(key)) cover(key);
        queueTimer.start(100);
        return;
    }
    const auto d = BiliPolicy::enter(BiliPolicy::Metadata);
    if (d.failed || d.blocked) return web->post({{"decision","deny"}});
    if (d.waitMs) {
        QTimer::singleShot(qMin(1000,BiliPolicy::delay(d.waitMs)),this,[this,guard=QPointer<QWidget>(web)]{ if(guard && coverPage==guard) allowCover(); });
        return;
    }
    web->post({{"decision","allow"}});
    QTimer::singleShot(20000,web,[web]{ if(web->reply) web->reply({{"timeout",true}}); });
}
// Visible jobs and idle jobs never share a pending set. Stopping an idle
// batch leaves no work ahead of newly visible cards.
QStringList BiliModule::coverWork(bool fill, qint64 now) const {
    if (!fill) {
        return NetworkCovers::priority(pending,urls.contains(currentCover)?currentCover:QString());
    }
    if (now<fillAfter || !idle() || coverPage || !downloading.isEmpty()) return {};
    const auto next=NetworkCovers::idleJob(missingImages,urls,retryAt,now,focusCodes);
    if(!next.isEmpty()) return {next};
    QStringList batch;
    QString single;
    auto candidates=missingUrls.values();
    std::stable_partition(candidates.begin(),candidates.end(),[this](const QString &id){return focusCodes.contains(id);});
    for (const auto &bv : candidates) {
        if (retryAt.value(bv)>now) continue;
        if (!aids.value(bv).toULongLong()) { single=bv; continue; }
        batch.append(bv);
        if (batch.size()==20) break;
    }
    if (batch.isEmpty() && !single.isEmpty()) batch.append(single);
    return batch;
}
void BiliModule::pump() {
    if (offline() || backgroundPaused()) {
        if (!pending.isEmpty()) queueTimer.start(5000);
        return;
    }
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const bool fill=pending.isEmpty();
    const auto work=coverWork(fill,now);
    if (work.isEmpty()) return;
    const auto cooldown = BiliPolicy::state();
    if (cooldown.failed) {
        pending.clear();
        return;
    }
    if (cooldown.blocked) {
        if (!cooling()) showCooldown(cooldown.waitMs);
        queueTimer.start(BiliPolicy::delay(cooldown.waitMs) + 500);
        return;
    }
    auto request = [this](const QUrl &url) {
        QNetworkRequest req(url);
        req.setTransferTimeout(12000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        auto *reply = images.get(req);
        connect(reply, &QNetworkReply::readyRead, reply, [reply] {
            if (reply->bytesAvailable() > 8 * 1024 * 1024)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [reply] {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 403 || status == 412 || status == 429 || (status>=400 && reply->hasRawHeader("Retry-After")))
                BiliPolicy::restrictFor(BiliPolicy::Image,status,QString::fromLatin1(reply->rawHeader("Retry-After")));
            else if (status==200) BiliPolicy::success(BiliPolicy::Image);
            reply->deleteLater();
        });
        return reply;
    };
    QStringList unknown;
    for (const auto &bv : work) {
        if ((inFlight.contains(bv) && !urls.contains(bv)) || downloading.contains(bv)) { pending.remove(bv); continue; }
        if (!saved.contains(bv)) {
            cachedCover(bv);
            if (saved.contains(bv)) emit coverReady(bv);
        }
        if (!urls.contains(bv)) {
            unknown.append(bv);
            continue;
        }
        if (saved.contains(bv)) {
            pending.remove(bv);
            continue;
        }
        if (downloading.size() >= 2)
            return;
        const auto gate = BiliPolicy::enter(BiliPolicy::Image,fill,bv==currentCover);
        if (gate.failed || gate.waitMs) { queueTimer.start(BiliPolicy::delay(qMax<qint64>(1000,gate.waitMs))); return; }
        pending.remove(bv);
        downloading.insert(bv);
        auto *reply = request(urls.value(bv));
        connect(reply, &QNetworkReply::finished, this, [this, reply, bv, fill] {
            downloading.remove(bv);
            if (reply->error() != QNetworkReply::NoError || !storeCover(bv, reply->readAll())) {
                if (reply->error()!=QNetworkReply::OperationCanceledError)
                    retryAt[bv]=BiliPolicy::now()+600000;
                if (fill) fillAfter=BiliPolicy::now()+60000;
            }
            if (!queueTimer.isActive())
                queueTimer.start(100);
        });
    }
    if (unknown.isEmpty() || coverPage) return;
    const auto slot = BiliPolicy::enter(BiliPolicy::Metadata);
    if (slot.failed || slot.blocked) {
        pending.clear();
        return;
    }
    if (slot.waitMs) {
        queueTimer.start(BiliPolicy::delay(slot.waitMs));
        return;
    }
    QStringList batch;
    for (const auto &bv : unknown) {
        if (!aids.contains(bv))
            continue;
        if (aids[bv].toULongLong() == 0)
            continue;
        batch.append(bv);
        if (batch.size() == 20)
            break;
    }
    const bool single = batch.isEmpty();
    if (single)
        batch.append(unknown.first());
    QJsonObject plan;
    for (const auto &bv : batch) {
        pending.remove(bv);
        inFlight.insert(bv);
        plan.insert(bv, single ? QString() : aids.value(bv));
    }
    auto *web = new VideoWeb(QUrl("https://api.bilibili.com/x/web-interface/nav"), [](QJsonObject) {});
    web->setProperty("fill",fill);
    web->canNavigate = [owner=QPointer<BiliModule>(this),fill] { return owner && online() && !owner->backgroundPaused() && (!fill || owner->idle()); };
    web->onRestriction = BiliPolicy::monitor(BiliPolicy::Metadata);
    coverPage = web;
    web->scriptResource = ":/bilibili/playback/media.js";
    web->initial = {{"covers", plan}};
    web->reply = [this, web, batch](QJsonObject result) {
        QTimer::singleShot(0, this, [this, web, batch, result] {
            if (coverPage != web)
                return;
            if (result["permit"].toBool()) {
                web->setProperty("ready",true);
                BiliPolicy::success(BiliPolicy::Metadata);
                return allowCover();
            }
            coverPage = nullptr;
            web->reply = [](QJsonObject) {};
            web->deleteLater();
            if (result["pause"].toBool())
                BiliPolicy::restrictFor(BiliPolicy::Metadata,result["code"].toInt(result["error"].toInt()),result["retryAfter"].toString());
            inFlight.clear();
            const auto covers = result["covers"].toObject();
            if (!result.contains("covers")) fillAfter=BiliPolicy::now()+(result["loginRequired"].toBool()?3600000:60000);
            for (const auto &bv : batch) {
                remember(bv, QUrl(covers[bv].toString()));
                if (!urls.contains(bv)) retryAt[bv]=BiliPolicy::now()+(result.contains("covers")?3600000:60000);
                if ((viewers.contains(bv) || currentCover==bv) && urls.contains(bv) && !saved.contains(bv) && !downloading.contains(bv))
                    pending.insert(bv);
            }
            queueTimer.start(100);
        });
    };
    QTimer::singleShot(20000, web, [web] {
        if (!web->property("ready").toBool() && web->reply)
            web->reply({{"timeout", true}});
    });
}
