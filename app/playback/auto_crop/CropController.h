#pragma once
#include "BlackBarDetector.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThreadPool>
#include <QVideoSink>
#include <QVideoFrame>
#include <QPointer>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QVariantMap>

class CropController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QRectF area READ area NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool saved READ saved NOTIFY changed)
    QString dir,path,choice="auto";
    QJsonObject activeRecord;
    QRectF rect=AutoCrop::full,candidate;
    int hits=0,attempts=0;
    quint64 generation=0;
    bool busy=false,stored=true;
    double ratio=0;
    QElapsedTimer clock;
    void save() {
        if(path.isEmpty() || ratio<=0) return;
        QJsonObject data{{"mode",choice},{"x",rect.x()},{"y",rect.y()},
                         {"w",rect.width()},{"h",rect.height()},{"aspect",ratio}};
        activeRecord=data;
        QSaveFile file(path);
        auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
        stored=QDir().mkpath(dir) && file.open(QIODevice::WriteOnly) &&
               file.write(bytes)==bytes.size() && file.commit();
    }
    void accept(QRectF next) {
        if(next.isEmpty()) {hits=0;return;}
        if(!AutoCrop::close(next,candidate)) {candidate=next;hits=0;}
        ++hits;
        if(hits>=3 && !AutoCrop::close(candidate,rect)) {
            rect=candidate;
            save();
            emit changed();
        }
    }
    void reset() {
        ++generation;hits=attempts=0;clock.invalidate();rect=AutoCrop::full;
    }
public:
    CropController(QString root,QObject *parent):QObject(parent),dir(root+"/playback/crops") {}
    QRectF area() const {return rect;}
    QString mode() const {return choice;}
    bool saved() const {return stored;}
    static QString fileName(const QString &dir,const QString &key) {
        if (key.isEmpty()) return {};
        return dir+"/"+QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex())+".json";
    }
    static QJsonObject readRecord(const QString &file) {
        if(file.isEmpty()) return {};
        QFile f(file);
        if(!f.open(QIODevice::ReadOnly)) return {};
        auto d=QJsonDocument::fromJson(f.read(2048)).object();
        const auto m=d["mode"].toString();
        const auto r=region(d);
        if (!(d["aspect"].toDouble()>0) || r.width()<.05 || r.height()<.05 ||
            !AutoCrop::full.contains(r) ||
            (m!="auto" && m!="force" && m!="manual" && m!="original")) return {};
        return d;
    }
    static QRectF region(const QJsonObject &d) {
        if (d.isEmpty() || d["mode"].toString()=="original") return AutoCrop::full;
        return {d["x"].toDouble(),d["y"].toDouble(),d["w"].toDouble(),d["h"].toDouble()};
    }
    Q_INVOKABLE void open(QString key,double aspect) {
        reset();choice="auto";stored=true;ratio=aspect;
        const auto file=fileName(dir,key);
        if (file!=path) {
            path=file;
            activeRecord=readRecord(path);
        }
        const auto &d=activeRecord;
        if (!d.isEmpty() && (aspect==0 || std::abs(d["aspect"].toDouble()/aspect-1)<.02)) {
            choice=d["mode"].toString();
            rect=region(d);
        }
        emit changed();
    }
    Q_INVOKABLE void choose(QString m,QRectF r) {
        if(path.isEmpty() || ratio<=0) return;
        if(m=="manual" && (r.width()<.05 || r.height()<.05 || !AutoCrop::full.contains(r))) return;
        reset();choice=m;
        if(m=="manual") rect=r;
        save();emit changed();
    }
    Q_INVOKABLE void sample(QObject *output) {
        if(busy || ratio<=0 || path.isEmpty() || choice=="manual" || choice=="original") return;
        if(clock.isValid() && clock.elapsed()<(attempts<8 || (hits>0 && hits<3)?280:2400)) return;
        auto sink=qobject_cast<QVideoSink*>(output);
        if(!sink) return;
        auto frame=sink->videoFrame();
        if(!frame.isValid()) return;
        clock.start();++attempts;busy=true;
        QThreadPool::globalInstance()->start([self=QPointer<CropController>(this),frame,force=choice=="force",token=generation]{
            auto result=AutoCrop::detect(frame.toImage(),force);
            QMetaObject::invokeMethod(QCoreApplication::instance(),[self,result,token]{
                if(!self) return;
                self->busy=false;
                if(self->generation==token) self->accept(result);
            },Qt::QueuedConnection);
        });
    }
signals:
    void changed();
};
class CropFactory : public QObject {
    Q_OBJECT
    QString root;
public:
    explicit CropFactory(const QString &lib):root(lib){}
    Q_INVOKABLE QVariantMap preview(const QString &key) const {
        const auto record=CropController::readRecord(CropController::fileName(root+"/playback/crops",key));
        return {{"aspect",record["aspect"].toDouble()},{"area",CropController::region(record)},
                {"mode",record["mode"].toString()}};
    }
    Q_INVOKABLE QObject *create(QObject *owner) {return new CropController(root,owner);}
};
