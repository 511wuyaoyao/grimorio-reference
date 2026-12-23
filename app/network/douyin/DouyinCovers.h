#pragma once
#include "../core/CoverCache.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCoreApplication>
#include <QDateTime>
#include <QRegularExpression>
#include <QEvent>
#include <functional>

class DouyinCovers final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int folderTotal READ folderTotal NOTIFY changed)
    Q_PROPERTY(int folderCached READ folderCached NOTIFY changed)
    QStringList focusItems;
    QSet<QString> focusCodes;
    Q_PROPERTY(int revision MEMBER revision NOTIFY catalogChanged)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int cached READ cached NOTIFY changed)
    Q_PROPERTY(QString warning MEMBER warning NOTIFY changed)
    QString folder,path,playing,warning;
    QNetworkAccessManager network;
    QTimer timer;
    QElapsedTimer activity;
    QJsonObject cards;
    QHash<QString,QUrl> urls;
    QHash<QString,int> viewers;
    QHash<QString,qint64> retry;
    QSet<QString> codes,missing,frames;
    int revision=0;
    qint64 next=0;
    bool fetching=false;
    friend struct CoverTest;
    static bool valid(const QString &id) {
        static const QRegularExpression re("^[1-9][0-9]{9,21}$");
        return re.match(id).hasMatch();
    }
    static bool allowed(const QUrl &u) {
        const auto h=u.host();
        return u.isValid() && u.scheme()=="https" && u.userInfo().isEmpty() && u.port()==-1 &&
            !u.path().isEmpty() && u.toEncoded().size()<=8192 &&
            (h.endsWith(".douyinpic.com") || h.endsWith(".byteimg.com") ||
             h.endsWith(".douyincdn.com") || h.endsWith(".pstatp.com"));
    }
    bool eventFilter(QObject*,QEvent *e) override {
        switch(e->type()) {
        case QEvent::KeyPress: case QEvent::MouseMove: case QEvent::MouseButtonPress:
        case QEvent::Wheel: case QEvent::TouchBegin: case QEvent::TouchUpdate:
            activity.restart();break;
        default:break;
        }
        return false;
    }
    bool has(const QString &id) const {return QFileInfo(folder+"/"+id+".jpg").size()>0;}
    void pump() {
        const auto now=QDateTime::currentMSecsSinceEpoch();
        if(fetching || now<next || (paused && paused()) || qEnvironmentVariableIsSet("GRIMORIO_SIN_RED")) return;
        QSet<QString> pending;
        for(auto it=viewers.begin();it!=viewers.end();++it)
            if(missing.contains(it.key()) && urls.contains(it.key()) && retry.value(it.key())<=now)
                pending.insert(it.key());
        if(!playing.isEmpty() && urls.contains(playing) && retry.value(playing)<=now && !has(playing))
            pending.insert(playing);
        const auto work=NetworkCovers::priority(pending,playing);
        if(work.isEmpty() && (!playing.isEmpty() || activity.elapsed()<15000 || (busy && busy()))) return;
        const auto id=work.isEmpty()?NetworkCovers::idleJob(missing,urls,retry,now,focusCodes):work.first();
        if(id.isEmpty()) return;
        if(has(id)) {complete(id);return;}
        const auto url=urls.value(id);
        if(!allowed(url)) return;
        fetching=true;
        QNetworkRequest req(url);
        req.setTransferTimeout(12000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        auto *reply=network.get(req);
        connect(reply,&QNetworkReply::readyRead,reply,[reply]{
            if(reply->bytesAvailable()>8*1024*1024) reply->abort();
        });
        connect(reply,&QNetworkReply::finished,this,[this,reply,id,url]{
            const auto now=QDateTime::currentMSecsSinceEpoch();
            const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            fetching=false;
            next=now+1000;
            if(status==200 && reply->error()==QNetworkReply::NoError &&
               NetworkCovers::store(folder,id,reply->readAll())) complete(id);
            else {
                if(url==urls.value(id)) retry[id]=now+3600000;
                if(status==429 || status==412 || reply->hasRawHeader("Retry-After")) {
                    const auto wait=reply->rawHeader("Retry-After").toLongLong();
                    next=now+1000*qBound(900LL,wait,86400LL);
                } else if(status==403 || !status || status>=500) next=now+60000;
            }
            reply->deleteLater();
        });
    }
    void complete(const QString &id) {
        missing.remove(id);frames.remove(id);retry.remove(id);
        emit coverReady(id);emit changed();
    }
    void readUrls(const QJsonObject &entries) {
        for(auto it=entries.begin();it!=entries.end();++it) {
            const QUrl url(it.value().toString(),QUrl::StrictMode);
            if(valid(it.key()) && allowed(url) && urls.value(it.key())!=url) {
                urls.insert(it.key(),url);
                retry.remove(it.key());
            }
        }
    }
public:
    std::function<bool()> paused,busy;
    explicit DouyinCovers(const QString &root)
        :folder(root+"/cache/douyin/covers"),path(root+"/cache/douyin/cover-urls.json") {
        QFile file(path);
        if(file.open(QIODevice::ReadOnly)) readUrls(QJsonDocument::fromJson(file.readAll()).object());
        activity.start();
        QCoreApplication::instance()->installEventFilter(this);
        connect(&timer,&QTimer::timeout,this,&DouyinCovers::pump);
        timer.start(1500);
    }
    int folderTotal() const { return focusCodes.size(); }
    int folderCached() const {
        int n=0;
        for (const auto &codeId : focusCodes) if (!missing.contains(codeId) || frames.contains(codeId)) ++n;
        return n;
    }
    void setFocusItems(const QStringList &items) {
        focusItems=items;
        focusCodes.clear();
        for (const auto &item : items) {
            const auto id=code(item);
            if (!id.isEmpty()) focusCodes.insert(id);
        }
        emit changed();
    }
    int total() const {return codes.size();}
    int cached() const {return total()-missing.size()+frames.size();}
    void remember(const QJsonObject &entries) {
        if(entries.isEmpty()) return;
        readUrls(entries);
        auto fail=[this]{warning=QStringLiteral("封面地址保存失败，请检查素材库同步状态");emit changed();};
        if(!QDir().mkpath(QFileInfo(path).absolutePath())) return fail();
        QFile old(path);
        QJsonObject merged;
        if(old.exists()) {
            if(!old.open(QIODevice::ReadOnly)) return fail();
            const auto doc=QJsonDocument::fromJson(old.readAll());
            if(!doc.isObject()) return fail();
            merged=doc.object();
            old.close();
        }
        for(auto it=entries.begin();it!=entries.end();++it)
            if(urls.contains(it.key())) merged.insert(it.key(),urls.value(it.key()).toString(QUrl::FullyEncoded));
        const auto data=QJsonDocument(merged).toJson(QJsonDocument::Compact);
        QSaveFile out(path);
        if(!out.open(QIODevice::WriteOnly) || out.write(data)!=data.size() || !out.commit()) return fail();
        if(!warning.isEmpty()) {warning.clear();emit changed();}
        pump();
    }
    void setCatalog(const QJsonObject &items) {
        cards=items;
        codes.clear();missing.clear();frames.clear();
        for(auto it=items.begin();it!=items.end();++it) {
            const auto id=it.value().toString();
            if(!valid(id) || codes.contains(id)) continue;
            codes.insert(id);
            if(has(id)) continue;
            missing.insert(id);
            if(QFileInfo(folder+"/frames/"+id+".jpg").size()>0) frames.insert(id);
        }
        ++revision;
        setFocusItems(focusItems);emit catalogChanged();
    }
    Q_INVOKABLE QString code(const QString &item) const {return cards.value(item).toString();}
    Q_INVOKABLE QUrl local(const QString &id) const {
        if(!valid(id)) return {};
        for(const auto &file:{folder+"/"+id+".jpg",folder+"/frames/"+id+".jpg"})
            if(QFileInfo(file).size()>0) return QUrl::fromLocalFile(file);
        return {};
    }
    Q_INVOKABLE void watch(const QString &id,bool visible) {
        if(!valid(id)) return;
        if(visible) {
            ++viewers[id];
            QTimer::singleShot(300,this,&DouyinCovers::pump);
        } else if(viewers.contains(id) && --viewers[id]<=0) viewers.remove(id);
    }
    void play(const QString &id) {playing=id;if(!id.isEmpty()) pump();}
    bool frame(const QString &id,const QImage &image) {
        if(id!=playing || !valid(id) || !local(id).isEmpty()) return true;
        if(!NetworkCovers::frame(folder,id,image)) return false;
        if(missing.contains(id)) frames.insert(id);
        emit coverReady(id);emit changed();
        return true;
    }
signals:
    void changed();
    void catalogChanged();
    void coverReady(const QString &id);
};
