#include "DouyinPlayer.h"
#include <QSettings>
#include "AlbumImage.h"
#include "DouyinFrames.h"
#include "../DouyinCovers.h"
#include "../../../src/video_web_window.h"
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QVideoSink>
#include <QImage>
#include <QUuid>
#include "../../core/RangeDevice.h"
using Stream=OnlineMedia::RangeDevice<DouyinPlayer>;
#include <QVideoFrame>
#include <QAudioDevice>
#include <QMediaMetaData>
#include <QAudioOutput>

static bool validMusic(const QUrl &url) {
    return url.isValid() && url.scheme()=="https" && url.host().endsWith(".douyinstatic.com")
        && url.userInfo().isEmpty() && url.port()==-1;
}

bool DouyinPlayer::accepts(const QUrl &url) const {
    static const QRegularExpression path("^/(?:video|note)/[1-9][0-9]{9,21}/?$");
    return url.isValid() && url.scheme()=="https" && url.userInfo().isEmpty() &&
        url.port()==-1 && (url.host()=="www.douyin.com" || url.host()=="douyin.com") &&
        path.match(url.path()).hasMatch();
}
DouyinPlayer::~DouyinPlayer() {clear();}
void DouyinPlayer::clear(bool keepPage) {
    ++generation;
    retained=false;
    rangeTimeout.stop();
    if(probe) {probe->stop();probe->deleteLater();probe=nullptr;}
    if(download) {download->abort();download=nullptr;}
    const bool keepMusic=keepPage && picture && player && validMusic(player->source())
        && player->mediaStatus()!=QMediaPlayer::InvalidMedia;
    delete picture;picture=nullptr;
    disconnect(error);
    disconnect(frameConnection);
    if(covers) covers->play({});
    disconnect(destroyedPlayer);
    if(!keepPage) {
        if(frames) {
            if(frames->buffer) frames->mute(true);
            delete frames;
            frames=nullptr;
        }
        if(page) {page->deleteLater();page=nullptr;}
        count=1;index=0;
    }
    auto old=player;
    player=nullptr;
    request.clear();
    pending={};
    if(soundtrack) {
        if(old) disconnect(old,nullptr,soundtrack,nullptr);
        disconnect(soundtrack,nullptr,soundtrack,nullptr);
        soundtrack->stop();
        soundtrack->deleteLater();
        soundtrack=nullptr;
    }
    if(old) {
        auto *device=dynamic_cast<Stream*>(const_cast<QIODevice*>(old->sourceDevice()));
        if(device) {
            device->cancel();
            old->setSource({});
            device->deleteLater();
        } else if(!keepMusic && !old->source().isEmpty()) old->setSource({});
    }
}
void DouyinPlayer::release(QObject *target) {
    if(!target || player!=target) return;
    const bool warm=ordinary && page && player->sourceDevice() && player->error()==QMediaPlayer::NoError;
    clear(warm);
    if(warm){
        auto *web=static_cast<VideoWeb*>(page.data());
        retained=true;
        QTimer::singleShot(3000,this,[this,web,token=generation]{
            if(token!=generation || !retained || page!=web) return;
            web->readPage(":/douyin/playback/media.js",[guard=QPointer<DouyinPlayer>(this),web,token](QJsonArray result){
                if(!guard || token!=guard->generation || guard->page!=web || !guard->retained) return;
                if(result.at(0)!="paused" || !web->setResting(true)) guard->clear();
            },{{"id",videoId},{"rest",true}});
        });
    }
}
void DouyinPlayer::fail(const QString &message) {
    recent.remove(videoId);
    auto old=player;
    clear();
    if(old) emit failed(old,message);
}
int DouyinPlayer::quality() const {
    return QSettings().value("douyin/quality",0).toInt();
}
void DouyinPlayer::setQuality(int value) {
    if(value==quality() || !QList<int>{-1,0,2160,1440,1080,720,540,480,360}.contains(value)) return;
    QSettings().setValue("douyin/quality",value);
    emit qualityChanged();
}

void DouyinPlayer::start(QObject *target,const QUrl &url) {
    auto *media=qobject_cast<QMediaPlayer*>(target);
    if(!media || !accepts(url)) return;
    const int preference=quality();
    const bool changed=activeQuality!=preference;
    if(changed) recent.clear();
    activeQuality=preference;
    bool reuse=!changed && ordinary && page && url.path().startsWith("/video/") &&
        (retained || (player && player->sourceDevice() && !player->error()));
    if(reuse && retained) {
        // An idle page has relinquished its video elements. If the same
        // clip's URL has expired, reload rather than waiting for an empty player.
        if(url.path().section('/',2,2)==videoId) {
            auto *hit=recent.object(videoId);
            if(!hit || hit->expires<=QDateTime::currentMSecsSinceEpoch()) reuse=false;
        }
        auto *web=static_cast<VideoWeb*>(page.data());
        if(reuse && web->resting) reuse=web->setResting(false);
    }
    reused=reuse;
    const auto previous=videoId;
    clear(reuse);
    player=media;
    destroyedPlayer=connect(media,&QObject::destroyed,this,[this]{player=nullptr;clear();});

    const auto id=url.path().section('/',2,2);
    switched=reuse && id!=previous;
    if(reuse){

        videoId=id;
        if(covers) covers->play(id);
        if(!switched){loadPage();return;}
        auto *warm=static_cast<VideoWeb*>(page.data());
        const auto token=generation;
        warm->readPage(":/douyin/playback/media.js",[this,guard=QPointer<DouyinPlayer>(this),token,url](QJsonArray result){
            if(!guard || token!=generation || !player) return;
            if(result.at(0)=="restricted"){fail(QStringLiteral("请打开抖音原网页完成验证"));return;}
            if(result.at(0)!="switch"){auto *v=player.data();clear();start(v,url);return;}
            loadPage();
            QTimer::singleShot(2500,this,[this,token,url]{
                if(token!=generation || !player || !probe) return;
                auto *v=player.data();clear();start(v,url);
            });
        },{{"id",previous},{"next",id}});
        return;
    }

    auto *web=new VideoWeb(QUrl("https://www.douyin.com/"+url.path().section('/',1,1)+"/"+id),{},true,true);
    page=web;
    web->canNavigate=[self=QPointer<DouyinPlayer>(this),web]{
        return self && self->page==web;
    };
    videoId=id;
    ordinary=url.path().startsWith("/video/");
    web->onRestriction=[self=QPointer<DouyinPlayer>(this),web](int,QString){
        if(self && self->page==web) {
            self->recent.clear();
            QTimer::singleShot(0,self,[self,web]{if(self && self->page==web)
                self->fail(QStringLiteral("抖音访问受限，请稍后重试"));});
        }
    };
    if(covers) covers->play(id);
    web->onReady=[self=QPointer<DouyinPlayer>(this),web](ICoreWebView2_4 *view){
        if(!self || self->page!=web) return;
        self->frames=new DouyinFrames;
        self->frames->view=view;
        EventRegistrationToken handler{};


        view->add_DOMContentLoaded(Callback<ICoreWebView2DOMContentLoadedEventHandler>(
            [self,web](ICoreWebView2*,ICoreWebView2DOMContentLoadedEventArgs*){
                if(self && self->page==web && self->probe && self->probe->isActive())
                    self->probe->start(0);
                return S_OK;
            }).Get(),&handler);
        web->revoke([v=ComPtr<ICoreWebView2_4>(view),handler]{v->remove_DOMContentLoaded(handler);});
        view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [self,web](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs *args){
                if(!self || self->page!=web || (!self->probe && self->request.isEmpty() && !(self->frames && self->frames->buffer))) return S_OK;
                const auto id=self->videoId;
                LPWSTR source=nullptr,body=nullptr;
                if(FAILED(args->get_Source(&source))) return S_OK;
                const QUrl origin(QString::fromWCharArray(source));CoTaskMemFree(source);
                if(!self->accepts(origin) || origin.path().section('/',2,2)!=id) return S_OK;
                OnlineMedia::MediaChunk chunk;
                if(OnlineMedia::MediaChunk::read(args,chunk)) {
                    if(chunk.id!=self->request || chunk.id.isEmpty()) return S_OK;
                    QTimer::singleShot(0,self,[self,chunk=std::move(chunk)]()mutable{
                        if(!self || !self->pending || chunk.id!=self->request) return;
                        self->rangeTimeout.stop();
                        self->request.clear();
                        auto cb=std::exchange(self->pending,{});
                        cb(chunk.size,std::move(chunk.bytes));
                    });
                    return S_OK;
                }
                if(FAILED(args->get_WebMessageAsJson(&body))) return S_OK;
                const auto obj=QJsonDocument::fromJson(QString::fromWCharArray(body).toUtf8()).object();
                CoTaskMemFree(body);
                if(obj["mediaWake"].toString()==id && self->probe) {
                    self->probe->setProperty("burst",3);
                    if(self->probe->isActive()) self->probe->start(0);
                    else self->probe->setProperty("wake",true);
                    return S_OK;
                }
                QTimer::singleShot(0,self,[self,token=self->generation,obj]{
                    if(self && self->generation==token) self->received(obj);
                });
                return S_OK;
            }).Get(),&handler);
        web->revoke([v=ComPtr<ICoreWebView2_4>(view),handler]{v->remove_WebMessageReceived(handler);});
        ComPtr<ICoreWebView2_8> mute;
        if(SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(&mute)))) mute->put_IsMuted(TRUE);
    };
    loadPage();
}
void DouyinPlayer::pausePicture(QObject *target,bool paused) {
    if(player==target && picture) picture->pause(paused);
}
void DouyinPlayer::selectPage(QObject *target,int wanted) {
    if(!player || target!=player || !page || wanted<0 || wanted>=count) return;
    auto media=player;
    clear(true);
    player=media;
    index=wanted;
    destroyedPlayer=connect(player,&QObject::destroyed,this,[this]{player=nullptr;clear();});
    if(covers) covers->play(videoId);
    loadPage();
}
void DouyinPlayer::loadPage() {
    const auto id=videoId;
    auto *web=static_cast<VideoWeb*>(page.data());
    const auto token=generation;
    auto *poll=new QTimer(web);
    probe=poll;
    poll->setSingleShot(true);
    connect(poll,&QTimer::timeout,this,[this,web,poll,id,token]{
        if(token!=generation || !player || page!=web) {poll->deleteLater();return;}
        auto *hit=ordinary?recent.object(id):nullptr;
        const auto cached=hit && hit->expires>QDateTime::currentMSecsSinceEpoch()?hit->url:QUrl();
        poll->setProperty("wake",false);
        web->readPage(":/douyin/playback/media.js",[self=QPointer<DouyinPlayer>(this),web,poll,token,cached](QJsonArray result){
            if(!self || token!=self->generation || !self->player || self->page!=web) return;
            if(result.isEmpty()) {
                const int burst=poll->property("burst").toInt();
                if(burst>0) poll->setProperty("burst",burst-1);
                poll->start(poll->property("wake").toBool()?0:burst>0?100:800);
                return;
            }
            if(result.first()=="menu"){
                poll->setProperty("menu",poll->property("menu").toInt()+1);
                poll->start(100);return;
            }
            if(result.first()=="quality" || result.first()=="waiting"){
                if(result.first()=="quality") poll->setProperty("before",result.at(1).toString());
                poll->setProperty("attempts",poll->property("attempts").toInt()+1);
                poll->start(120);return;
            }
            if(result.first()=="cached" && !cached.isEmpty())
                result=QJsonArray{"media",cached.toString(QUrl::FullyEncoded),"","",false,1};
            if(result.first()=="settle") {poll->setProperty("settled",true);poll->start(550);return;}
            self->probe=nullptr;
            poll->deleteLater();
            if(result.first()=="restricted") {
                self->fail(QStringLiteral("请打开抖音原网页完成验证"));return;
            }
            if(result.first()=="frames") {
                auto *audio=self->player->audioOutput();
                if(!self->frames || !self->frames->start(self->videoId)) {
                    self->fail(QStringLiteral("当前网页组件无法传递视频画面，请打开原网页"));return;
                }
                self->frameControl(self->player,{{"volume",audio?audio->volume():0.0},{"muted",!audio || audio->isMuted()},
                    {"rate",self->player->playbackRate()},{"loop",self->player->loops()!=1},{"play",true}});
                return;
            }
            if(result.first()=="browserOnly") {
                self->fail(QStringLiteral("该作品使用网页专用视频流，请打开抖音原网页播放"));return;
            }
            if(result.size()<2) {self->fail(QStringLiteral("请打开抖音原网页检查作品状态"));return;}
            self->count=qBound(1,result.at(5).toInt(1),500);
            const auto src=QUrl::fromEncoded(result.at(1).toString().toUtf8(),QUrl::StrictMode);
            if(result.first()=="image") {
                const auto music=QUrl(result.at(3).toString(),QUrl::StrictMode);
                const bool hasMusic=validMusic(music);
                if(!src.isValid() || src.scheme()!="https" || !src.userInfo().isEmpty() || src.port()!=-1 ||
                   !(src.host().endsWith(".douyinpic.com") || src.host().endsWith(".byteimg.com") ||
                     src.host().endsWith(".pstatp.com") || src.host().endsWith(".douyincdn.com"))) {
                    self->fail(QStringLiteral("此页图片无法加载"));return;
                }
                auto *manager=new QNetworkAccessManager(self);
                QNetworkRequest req(src);
                req.setTransferTimeout(12000);
                req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
                auto *reply=manager->get(req);
                self->download=reply;
                connect(reply,&QNetworkReply::readyRead,reply,[reply]{
                    if(reply->bytesAvailable()>32000000) reply->abort();
                });
                connect(reply,&QNetworkReply::finished,self,[self,manager,reply,token,src,music,hasMusic]{
                    manager->deleteLater();
                    if(!self || self->generation!=token || !self->player) return;
                    self->download=nullptr;
                    if(hasMusic && music!=self->player->source()) self->player->setSource(music);
                    self->picture=new AlbumImage(self->player->videoSink(),self);
                    if(reply->error()!=QNetworkReply::NoError || !self->picture->load(reply->readAll())) {
                        self->fail(QStringLiteral("图集当前页加载失败，请重试"));return;
                    }
                    const bool available=validMusic(self->player->source());
                    emit self->album(self->player,self->index,self->count,src,available);
                    if(!available && self && token==self->generation) self->checkMusic(8);
                });
                return;
            }
            if(result.first()!="media" || !src.isValid() || src.scheme()!="https" ||
               !src.host().endsWith(".douyinvod.com") || !src.userInfo().isEmpty() || src.port()!=-1) {
                self->fail(QStringLiteral("此作品请在抖音原网页播放"));return;
            }

            if(validMusic(self->player->source())) self->player->setSource({});
            emit self->album(self->player,self->index,self->count,{},false);
            if(self->index==0 && self->covers && result.size()>2 && !result.at(2).toString().isEmpty())
                self->covers->remember({{self->videoId,result.at(2)}});
            self->error=connect(self->player,&QMediaPlayer::errorOccurred,self,[self,token]{
                if(self && token==self->generation) self->fail(QStringLiteral("视频加载失败，请重试或打开原网页"));
            },Qt::QueuedConnection);
            const QUrl music(result.size()>3 ? result.at(3).toString() : QString(),QUrl::StrictMode);
            const bool preferMusic=result.size()>4 && result.at(4).toBool();
            self->range(src,0,OnlineMedia::headSize-1,[self,token,src,music,preferMusic](qint64 total,QByteArray bytes){
                if(!self || token!=self->generation || !self->player) return;
                if(!OnlineMedia::validHead(total,bytes)) {self->recent.remove(self->videoId);self->fail(QStringLiteral("抖音未提供可定位的视频流，请打开原网页"));return;}
                if(self->ordinary && (!self->recent.contains(self->videoId) ||
                   self->recent.object(self->videoId)->expires<=QDateTime::currentMSecsSinceEpoch())){
                    self->recent.insert(self->videoId,new Recent{src,QDateTime::currentMSecsSinceEpoch()+60000});
                    QTimer::singleShot(60000,Qt::PreciseTimer,self,[self,id=self->videoId]{
                        if(self && self->recent.contains(id) && self->recent.object(id)->expires<=QDateTime::currentMSecsSinceEpoch())
                            self->recent.remove(id);
                    });
                }
                auto *device=new Stream(self.data(),src,total,self->player,64,std::move(bytes));
                if(self->index==0 && self->covers && self->player->videoSink() && self->covers->local(self->videoId).isEmpty()) {
                    self->frameConnection=connect(self->player->videoSink(),&QVideoSink::videoFrameChanged,self,
                        [self,token,attempt=0,last=qint64(-1)](const QVideoFrame &f) mutable {
                            if(!self || token!=self->generation || !f.isValid()) return;
                            if(last>=0 && f.startTime()>=last && f.startTime()-last<250000) return;
                            last=f.startTime();
                            if(self->covers->frame(self->videoId,f.toImage()) || ++attempt>=24)
                                disconnect(self->frameConnection);
                        });
                }
                if(validMusic(music)) self->attachMusic(music,preferMusic);
                self->player->setSourceDevice(device,QUrl("douyin.mp4"));
                emit self->ready(self->player);
            });
        },{{"id",id},{"index",index},{"switched",switched},{"quality",activeQuality},
            {"grace",poll->property("menu").toInt()<6},{"attempted",poll->property("attempts").toInt()>0},
            {"waiting",poll->property("attempts").toInt()<12},{"before",poll->property("before").toString()},
            {"cached",!cached.isEmpty()},{"settled",poll->property("settled").toBool()}});
    });
    poll->start(index==0 && !reused?850:1);
    QTimer::singleShot(15000,this,[this,token,probe=QPointer<QTimer>(poll)]{
        if(token==generation && player && probe && !player->sourceDevice())
            fail(QStringLiteral("未取得可直接播放的视频，请打开原网页检查登录或作品状态"));
    });
}
void DouyinPlayer::checkMusic(int remaining) {
    if(remaining<=0) return;
    QTimer::singleShot(500,this,[this,remaining,token=generation]{
        if(token!=generation || !page || !player || !picture) return;
        auto *web=static_cast<VideoWeb*>(page.data());
        web->readPage(":/douyin/playback/media.js",[self=QPointer<DouyinPlayer>(this),token,remaining](QJsonArray result){
            if(!self || token!=self->generation || !self->player || !self->picture) return;
            const auto value=result.at(0).toString();
            if(value=="restricted") return;
            const QUrl url(value,QUrl::StrictMode);
            if(!validMusic(url)) {self->checkMusic(remaining-1);return;}
            self->player->setSource(url);
            emit self->musicReady(self->player);
        },{{"id",videoId},{"musicOnly",true}});
    });
}

void DouyinPlayer::attachMusic(const QUrl &url,bool preferMusic) {
    auto *video=player.data();
    auto *main=video->audioOutput();
    if(!main) return;
    auto *audio=new QMediaPlayer(video);
    soundtrack=audio;
    audio->setObjectName("douyinMusic");
    auto *out=new QAudioOutput(main->device(),audio);
    out->setVolume(main->volume());
    out->setMuted(main->isMuted());
    audio->setAudioOutput(out);
    connect(main,&QAudioOutput::volumeChanged,out,&QAudioOutput::setVolume);
    connect(main,&QAudioOutput::mutedChanged,out,&QAudioOutput::setMuted);
    connect(main,&QAudioOutput::deviceChanged,out,[main,out]{out->setDevice(main->device());});
    auto sync=[video,audio,preferMusic] {
        if(!video->isPlaying() || (!preferMusic && video->hasAudio()) || video->mediaStatus()==QMediaPlayer::StalledMedia) {
            if(audio->isPlaying()) audio->pause();
            return;
        }
        if(audio->duration()<=0 || audio->mediaStatus()==QMediaPlayer::InvalidMedia) return;
        if(preferMusic && video->activeAudioTrack()>=0) video->setActiveAudioTrack(-1);
        const auto pos=video->position()%audio->duration();
        if(audio->playbackRate()!=video->playbackRate()) audio->setPlaybackRate(video->playbackRate());
        if(qAbs(audio->position()-pos)>180) audio->setPosition(pos);
        if(!audio->isPlaying()) audio->play();
    };
    connect(video,&QMediaPlayer::playbackStateChanged,audio,sync);
    connect(video,&QMediaPlayer::mediaStatusChanged,audio,sync);
    connect(video,&QMediaPlayer::positionChanged,audio,sync);
    connect(video,&QMediaPlayer::playbackRateChanged,audio,sync);
    connect(audio,&QMediaPlayer::durationChanged,audio,sync);
    connect(audio,&QMediaPlayer::errorOccurred,audio,[video,audio]{
        if(!video->audioTracks().isEmpty() && video->activeAudioTrack()<0)
            video->setActiveAudioTrack(0);
    });
    audio->setSource(url);
}
QString DouyinPlayer::capture(QObject *target) {
    if(!player || player!=target || !player->videoSink()) return {};
    const auto image=player->videoSink()->videoFrame().toImage();
    if(image.isNull()) return {};
    auto *file=new QTemporaryFile(QDir::tempPath()+"/grim-frame-XXXXXX.png",this);
    if(!file->open() || !image.save(file,"PNG")) {delete file;return {};}
    file->close();
    return file->fileName();
}
void DouyinPlayer::range(const QUrl &url,qint64 start,qint64 end,Chunk callback) {
    if(!page || pending) {callback(0,{});return;}
    request=QUuid::createUuid().toString(QUuid::WithoutBraces);
    pending=std::move(callback);
    auto *web=static_cast<VideoWeb*>(page.data());
    const auto key=request;
    web->readPage(":/douyin/playback/media.js",[self=QPointer<DouyinPlayer>(this),key](QJsonArray rows){
        if(self && self->request==key && (rows.isEmpty() || rows.first()!="started"))
            self->received({{"chunk",key}});
    },{{"id",videoId},{"chunk",key},{"url",url.toString(QUrl::FullyEncoded)},{"start",start},{"end",end}});
    rangeTimeout.setSingleShot(true);
    rangeTimeout.disconnect();
    connect(&rangeTimeout,&QTimer::timeout,this,[this,key]{if(request==key)received({{"chunk",key}});});
    rangeTimeout.start(17000);
}
void DouyinPlayer::frameControl(QObject *target,const QVariantMap &options) {
    if(!player || target!=player || !page || !frames || !frames->buffer) return;
    auto data=QJsonObject::fromVariantMap(options);
    data["dyFrames"]=videoId;
    if(data.contains("muted")) frames->mute(data["muted"].toBool());
    static_cast<VideoWeb*>(page.data())->post(data);
}
void DouyinPlayer::received(const QJsonObject &obj) {
    if(frames && frames->buffer && player && obj["dyFrames"].toString()==videoId) {
        if(obj["error"].toBool()) {fail(QStringLiteral("无法显示网页解码画面，请打开原网页"));return;}
        if(frames->acceptAudio(obj)) return;
        if(obj.contains("format")) {
            auto frame=frames->copy(obj);
            if(!frame.isValid() || !player->videoSink()) {fail(QStringLiteral("网页画面格式不支持，请打开原网页"));return;}
            frameControl(player,{{"ack",true}});
            player->videoSink()->setVideoFrame(frame);
        }
        if(player && obj["length"].toInt()>0)
            emit frameState(player,obj["ms"].toInt(),obj["length"].toInt(),obj["playing"].toBool());
        return;
    }
    if(!pending || obj["chunk"].toString()!=request) return;
    request.clear();
    auto cb=std::exchange(pending,{});
    cb(0,{});
}
