#include "../../core/RangeDevice.h"
#include "BiliPlayer.h"
#include "../../core/WebFrames.h"
#include "../../../src/video_web_window.h"
#include "../BiliModule.h"
#include <QAudioOutput>
#include <QAudioDevice>
#include "../RequestPolicy.h"
#include <QCache>
#include <QSemaphore>
#include <memory>
#include <QTemporaryFile>
#include <QVideoFrame>
#include <QImage>
#include <QVideoSink>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <atomic>
#include <cstring>

namespace {
QString codeFor(const QUrl &url) {
    if (url.scheme() != "https" || url.port() != -1 || !url.userInfo().isEmpty() ||
        (url.host() != "bilibili.com" && !url.host().endsWith(".bilibili.com")))
        return {};
    static const QRegularExpression path("^/video/(BV[A-Za-z0-9]{10})/?$");
    return path.match(url.path()).captured(1);
}
using RangeDevice = OnlineMedia::RangeDevice<BiliModule>;
} // namespace

bool BiliPlayer::accepts(const QUrl &link) const { return !codeFor(link).isEmpty(); }

QString BiliPlayer::capture(QObject *target) {
    if (!player || player != target || (!frames && !player->sourceDevice()) || !player->videoSink())
        return {};
    const auto image = player->videoSink()->videoFrame().toImage();
    if (image.isNull())
        return {};
    // The library imports asynchronously. Keep the requested still until exit.
    auto *file = new QTemporaryFile(QDir::tempPath() + "/grim-frame-XXXXXX.png", this);
    if (!file->open() || !image.save(file, "PNG")) {
        delete file;
        return {};
    }
    file->close();
    return file->fileName();
}

BiliPlayer::BiliPlayer(BiliModule *owner) : module(owner) {
    connect(owner, &BiliModule::profileChanged, this, [this] { sources.clear(); });
}
BiliPlayer::~BiliPlayer() { release(player); }

static void detachMedia(QMediaPlayer *media) {
    if (!media)
        return;
    if (auto *dev = dynamic_cast<RangeDevice *>(const_cast<QIODevice *>(media->sourceDevice()))) {
        dev->cancel();
        media->setSource(QUrl());
        dev->deleteLater();
    }
}
void BiliPlayer::release(QObject *target) {
    if (!target || target != player)
        return;
    ++generation;
    if (official) {
        if (frames) frames->mute(true);
        official->deleteLater();
        official=nullptr;
        if (player->videoSink()) player->videoSink()->setVideoFrame({});
    } else if (!switching) module->cancel();
    delete frames;
    frames=nullptr;
    disconnect(errorConnection);
    disconnect(frameConnection);
    // Closing the profile page cancels its outstanding reads.
    if (soundtrack) {
        disconnect(player, nullptr, soundtrack, nullptr);
        disconnect(soundtrack, nullptr, this, nullptr);
        detachMedia(soundtrack);
        soundtrack->deleteLater();
        soundtrack = nullptr;
    }
    detachMedia(player);
    player = nullptr;
    tracks = {};
    selected = 0;
    menu.clear();
    emit choicesChanged();
}
void BiliPlayer::fail(const QString &msg) {
    sources.remove(key);
    if (official) {
        ++generation;
        if (frames) frames->mute(true);
        official->deleteLater();
        official=nullptr;
        delete frames;
        frames=nullptr;
    }
    if (player)
        emit failed(player, msg);
}
bool BiliPlayer::allowed() {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto state = BiliPolicy::state();
    if (state.failed) {
        fail(BiliPolicy::offline()?QStringLiteral("B 站离线模式已开启"):QStringLiteral("无法读取 B 站保护记录"));
        return false;
    }
    if (!state.blocked)
        return true;
    const auto time = QDateTime::fromMSecsSinceEpoch(now + state.waitMs);
    fail(QStringLiteral("B 站访问受限，请在 %1 后重试").arg(time.toString("MM-dd HH:mm:ss")));
    return false;
}

static bool validMedia(const QUrl &u) {
    return u.scheme() == "https" && u.host().endsWith(".bilivideo.com") && u.userInfo().isEmpty() &&
           u.port() == -1;
}
void BiliPlayer::openSource(const QString &cacheKey, Source s) {
    if (!player || !allowed())
        return;
    struct Startup {Source source; int remaining; bool failed=false;};
    auto state=std::make_shared<Startup>(Startup{std::move(s),1});
    const bool dash=!state->source.audio.isEmpty();
    if(dash) ++state->remaining;
    auto fetch=[this,token=generation,cacheKey,state](bool audio) {
        if(state->failed || token!=generation || !player) return;
        module->range(audio?state->source.audio:state->source.url,0,OnlineMedia::headSize-1,
            [self=QPointer<BiliPlayer>(this),state,token,cacheKey,audio](qint64 size,QByteArray data){
                if(!self || token!=self->generation || !self->player || state->failed) return;
                if(!self->allowed()) {state->failed=true;return;}
                if(!OnlineMedia::validHead(size,data)) {
                    state->failed=true;
                    self->fail(QStringLiteral("媒体首段不可用，请重试或打开原网页"));
                    return;
                }
                auto &stream=state->source;
                (audio?stream.audioSize:stream.size)=size;
                (audio?stream.audioHead:stream.videoHead)=std::move(data);
                if(!--state->remaining) self->attachSource(cacheKey,std::move(stream));
            });
    };
    fetch(false);
    if(dash) fetch(true);
}
void BiliPlayer::attachSource(const QString &cacheKey, Source s) {
    errorConnection = connect(player, &QMediaPlayer::errorOccurred, this, [this, cacheKey] {
        sources.remove(cacheKey);
        if (soundtrack)
            soundtrack->pause();
    });
    // Let Qt probe the video while constructing the independent audio player.
    auto *device = new RangeDevice(module, s.url, s.size, player, s.audioSize ? 238 : 254, std::move(s.videoHead), true);
    player->setSourceDevice(device, QUrl("bili.mp4"));
    if (s.audioSize) {
        auto *audio = new QMediaPlayer(player);
        soundtrack = audio;
        audio->setObjectName("biliAudio");
        auto *out = new QAudioOutput(audio);
        if (auto *main = player->audioOutput()) {
            out->setDevice(main->device());
            out->setVolume(main->volume());
            out->setMuted(main->isMuted());
            connect(main, &QAudioOutput::volumeChanged, out, &QAudioOutput::setVolume);
            connect(main, &QAudioOutput::mutedChanged, out, &QAudioOutput::setMuted);
            connect(main, &QAudioOutput::deviceChanged, out,
                    [out, main] { out->setDevice(main->device()); });
        }
        audio->setAudioOutput(out);
        auto sync = [video = player.data(), audio] {
            const bool playing = video->isPlaying() && video->mediaStatus() != QMediaPlayer::StalledMedia;
            if (!playing && audio->isPlaying())
                audio->pause();
            if (audio->mediaStatus() == QMediaPlayer::LoadingMedia || !audio->duration())
                return;
            if (audio->playbackRate() != video->playbackRate())
                audio->setPlaybackRate(video->playbackRate());
            if (qAbs(audio->position() - video->position()) > 180)
                audio->setPosition(video->position());
            if (playing && !audio->isPlaying() && video->position() < audio->duration())
                audio->play();
        };
        connect(player, &QMediaPlayer::playbackStateChanged, audio, sync);
        connect(player, &QMediaPlayer::positionChanged, audio, sync);
        connect(player, &QMediaPlayer::playbackRateChanged, audio, sync);
        connect(player, &QMediaPlayer::mediaStatusChanged, audio, sync);
        connect(audio, &QMediaPlayer::durationChanged, audio, sync);
        connect(audio, &QMediaPlayer::errorOccurred, this, [this] {
            if (player)
                player->pause();
            fail(QStringLiteral("音轨加载失败，请重试或打开原网页"));
        });
        audio->setSourceDevice(new RangeDevice(module, s.audio, s.audioSize, audio, 16, std::move(s.audioHead)), QUrl("audio.m4a"));
    }
    emit ready(player);
}
void BiliPlayer::choose(int quality) {
    if (!player || !allowed())
        return;
    const auto choices = tracks["choices"].toArray();
    if (choices.isEmpty())
        return fail(QStringLiteral("没有可用的播放清晰度"));
    QJsonObject best;
    menu.clear();
    for (const auto &entry : choices) {
        const auto track = entry.toObject();
        const int id = track["id"].toInt();
        if (!validMedia(QUrl(track["url"].toString())) || id <= 0)
            continue;
        menu.append(QVariantMap{{"valor", QString::number(id)}, {"texto", track["label"].toString()}});
        if (best.isEmpty() || (quality && best["id"].toInt() > quality) || id == quality)
            best = track;
    }
    const QUrl audio(tracks["audio"].toString());
    if (best.isEmpty() || (!audio.isEmpty() && !validMedia(audio)))
        return fail(QStringLiteral("当前播放源不可用，请打开原网页"));
    module->setMediaBackups(QUrl(best["url"].toString()),best["backups"].toArray());
    if (!audio.isEmpty()) module->setMediaBackups(audio,tracks["audioBackups"].toArray());
    selected = best["id"].toInt();
    emit choicesChanged();
    openSource(key, Source{QUrl(best["url"].toString()), audio, 0, 0, {}, {}});
}
void BiliPlayer::frameControl(QObject *target,const QVariantMap &options) {
    if (!player || player!=target || !official || !frames || !frames->buffer) return;
    auto data=QJsonObject::fromVariantMap(options);
    data["id"]=officialId;
    if (data.contains("muted")) frames->mute(data["muted"].toBool());
    static_cast<VideoWeb*>(official.data())->post(data);
}
void BiliPlayer::startOfficial(QObject *target,const QUrl &link) {
    auto *media=qobject_cast<QMediaPlayer*>(target);
    auto bv=codeFor(link);
    if (!media || bv.isEmpty()) return;
    release(player);
    player=media;
    if (!allowed()) return;
    const auto slot=BiliPolicy::enter(BiliPolicy::Media);
    if (slot.failed || slot.blocked || slot.waitMs) return fail(QStringLiteral("访问受限，请稍后重试"));
    frameConnection=connect(media,&QObject::destroyed,this,[this,token=generation]{
        if (token==generation && official) {
            ++generation;
            if (frames) frames->mute(true);
            official->deleteLater();
            official=nullptr;
            delete frames;
            frames=nullptr;
        }
    });
    officialId=bv;
    auto url=QUrl("https://www.bilibili.com/video/"+bv+"/");
    const auto part=QUrlQuery(link).queryItemValue("p").toInt();
    if (part>1) url.setQuery("p="+QString::number(part));
    const auto token=generation;
    auto *web=new VideoWeb(url,[](QJsonObject){},true,true);
    official=web;
    web->scriptResource=":/bilibili/playback/official.js";
    web->initial={{"id",bv}};
    web->onRestriction=BiliPolicy::monitor(BiliPolicy::Media);
    web->canNavigate=[] {auto s=BiliPolicy::state();return !s.failed && !s.blocked;};
    web->onReady=[this,web,token,guard=QPointer<BiliPlayer>(this)](ICoreWebView2_4 *view) {
        if (!guard || token!=generation || official!=web) return;
        frames=new WebFrames;
        frames->view=view;
        frames->mute(true);
        EventRegistrationToken event{};
        view->add_DOMContentLoaded(Callback<ICoreWebView2DOMContentLoadedEventHandler>(
            [web](ICoreWebView2*,ICoreWebView2DOMContentLoadedEventArgs*) {
                web->run(web->initial);return S_OK;
            }).Get(),&event);
        web->revoke([v=ComPtr<ICoreWebView2_4>(view),event]{v->remove_DOMContentLoaded(event);});
    };
    web->reply=[this,token,web,guard=QPointer<BiliPlayer>(this)](QJsonObject msg) {
        if (!guard || token!=generation || official!=web || !player) return;
        if (msg.contains("error") || !frames || !player->videoSink()) {
            if (frames) frames->mute(true);
            fail(QStringLiteral("官方画面加载失败，请重试或打开原网页"));
            return;
        }
        if (msg["id"].toString()!=officialId) return;
        if (msg["ready"].toBool() && !frames->buffer) {
            if (!frames->start(officialId)) return fail(QStringLiteral("无法传递官方播放器画面"));
            return;
        }
        if (frames->acceptAudio(msg)) return;
        if (msg.contains("format")) {
            auto frame=frames->copy(msg);
            if (!frame.isValid()) return fail(QStringLiteral("网页视频帧不可用"));
            frameControl(player,{{"ack",true}});
            player->videoSink()->setVideoFrame(frame);
        }
        if (player && msg["length"].toInt()>0 && player->videoSink() && player->videoSink()->videoFrame().isValid())
            emit frameState(player,msg["ms"].toInt(),msg["length"].toInt(),msg["playing"].toBool());
    };
}
void BiliPlayer::selectQuality(int quality) {
    if (!player || tracks.isEmpty())
        return;
    auto *media = player.data();
    const auto list = tracks;
    switching = true;
    release(media);
    switching = false;
    player = media;
    tracks = list;
    choose(quality);
}
void BiliPlayer::start(QObject *target, const QUrl &link) {
    restart(target, link, module->quality());
}
void BiliPlayer::restart(QObject *target, const QUrl &link, int quality) {
    if (target && target==player) sources.remove(key);
    auto *media = qobject_cast<QMediaPlayer *>(target);
    const auto bv = codeFor(link);
    if (!media || bv.isEmpty())
        return;
    release(player);
    const auto token = ++generation;
    player = media;
    if (!allowed())
        return;
    const auto part = qMax(1, QUrlQuery(link).queryItemValue("p").toInt());
    const auto started = BiliPolicy::ticks();
    if (auto *sink=media->videoSink()) {
        disconnect(frameConnection);
        frameConnection = connect(sink,&QVideoSink::videoFrameChanged,this,
            [this,token,started,bv,next=qint64(0),attempts=0](const QVideoFrame &frame) mutable {
                if (token!=generation || !frame.isValid()) return;
                const auto now=BiliPolicy::ticks();
                if (now<next) return;
                if (!attempts) BiliPolicy::log(BiliPolicy::Media,"first-frame",0,now-started);
                next=now+500;
                ++attempts;
                if (!module->cachedCover(bv).isEmpty() || module->cacheFrame(bv,frame.toImage()) || attempts>=8)
                    disconnect(frameConnection);
            });
    }
    module->resolve(
        bv, part,
        [this, bv, part, token, quality](QString profile) {
            if (generation != token || !player)
                return true;
            key = profile + "/" + bv + "/" + QString::number(part);
            const auto *hit = sources.object(key);
            if (!hit || hit->expires <= QDateTime::currentSecsSinceEpoch())
                return false;
            tracks = hit->data;
            choose(quality);
            return true;
        },
        [this, token, quality](QJsonObject info) {
            if (generation != token || !player || !allowed())
                return;
            if (info["loginRequired"].toBool())
                return fail(QStringLiteral("请在 B 站设置中登录后重试"));
            if (!info.contains("choices"))
                return fail(QStringLiteral("未取得账号可用的播放源，请检查登录状态或打开原网页"));
            tracks = info;
            auto expiry = QDateTime::currentSecsSinceEpoch() + 300;
            auto limit = [&](QString src) {
                const auto deadline = QUrlQuery(QUrl(src)).queryItemValue("deadline").toLongLong();
                if (deadline > 0)
                    expiry = qMin(expiry, deadline - 30);
            };
            limit(info["audio"].toString());
            for (const auto &item : info["choices"].toArray())
                limit(item.toObject()["url"].toString());
            sources.insert(key, new Playlist{info, expiry});
            choose(quality);
        });
}
