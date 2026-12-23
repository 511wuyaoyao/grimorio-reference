#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QVideoSink>
#include <QVideoFrame>
#include "auto_crop/BlackBarDetector.h"

// One pair of optional overrides per library item. Index folders have no copy.
class CardStore final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    QDir dir;
    QSet<QString> files;
    QHash<QString,QString> names;
    QHash<QString,int> posterVersions;
    int rev=0;
    QString key(const QString &id) const {
        return QCryptographicHash::hash(id.toUtf8(),QCryptographicHash::Sha256).toHex();
    }
    bool remove(const QString &file) {
        QFile f(dir.filePath(file));
        if(f.exists() && !f.remove()) return false;
        files.remove(file);
        return true;
    }
    void publish() { ++rev; emit changed(); }
public:
    explicit CardStore(const QString &root):dir(root+"/playback/cards") {
        for(const auto &file:dir.entryList({"*.jpg","*.txt"},QDir::Files)) files.insert(file);
    }
    int revision() const {return rev;}
    Q_INVOKABLE QString title(const QString &id) {
        const auto file=key(id)+".txt";
        if(!files.contains(file)) return {};
        if(!names.contains(file)) {
            QFile f(dir.filePath(file));
            if(!f.open(QIODevice::ReadOnly)) return {};
            names.insert(file,QString::fromUtf8(f.read(4096)));
        }
        return names.value(file);
    }
    Q_INVOKABLE bool renameCard(const QString &id,const QString &text) {
        const auto name=text.trimmed();
        if(id.isEmpty() || name.size()>512) return false;
        const auto file=key(id)+".txt";
        if(name.isEmpty()) {
            if(!remove(file)) return false;
            names.remove(file);
        } else {
            QSaveFile out(dir.filePath(file));
            const auto bytes=name.toUtf8();
            if(!dir.mkpath(".") || !out.open(QIODevice::WriteOnly) ||
               out.write(bytes)!=bytes.size() || !out.commit()) return false;
            files.insert(file);
            names.insert(file,name);
        }
        publish();
        return true;
    }
    Q_INVOKABLE QString poster(const QString &id) const {
        const auto file=key(id)+".jpg";
        if(!files.contains(file)) return {};
        auto url=QUrl::fromLocalFile(dir.filePath(file));
        url.setQuery("v="+QString::number(posterVersions.value(file)));
        return url.toString();
    }
    Q_INVOKABLE bool resetPoster(const QString &id) {
        if(id.isEmpty() || !remove(key(id)+".jpg")) return false;
        publish();
        return true;
    }
    Q_INVOKABLE bool savePoster(const QString &id,QObject *output,QRectF area,const QString &mode) {
        auto sink=qobject_cast<QVideoSink*>(output);
        if(!sink || id.isEmpty()) return false;
        auto image=sink->videoFrame().toImage();
        if(image.isNull()) return false;
        // Preserve a confirmed player crop. During startup the three-sample
        // detector may still be waiting, so inspect this paused frame once.
        if(area==AutoCrop::full && (mode=="auto" || mode=="force")) {
            const auto detected=AutoCrop::detect(image,mode=="force");
            if(!detected.isEmpty()) area=detected;
        }
        const auto rect=QRectF(area.x()*image.width(),area.y()*image.height(),
                               area.width()*image.width(),area.height()*image.height())
                        .toAlignedRect().intersected(image.rect());
        if(rect.isEmpty()) return false;
        if(rect!=image.rect()) image=image.copy(rect);
        if(qMax(image.width(),image.height())>1080)
            image=image.scaled(1080,1080,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        const auto file=key(id)+".jpg";
        QSaveFile out(dir.filePath(file));
        if(!dir.mkpath(".") || !out.open(QIODevice::WriteOnly) ||
           !image.save(&out,"JPEG",91) || !out.commit()) return false;
        files.insert(file);
        posterVersions.insert(file,rev+1);
        publish();
        return true;
    }
signals:
    void changed();
};
