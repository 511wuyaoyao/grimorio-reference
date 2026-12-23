#pragma once
#include <QBuffer>
#include <QDir>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QHash>
namespace NetworkCovers {
inline bool store(const QString &folder,const QString &code,const QByteArray &data) {
    if(data.isEmpty() || data.size()>8*1024*1024) return false;
    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly))
        return false;
    QImageReader reader(&buffer);
    const auto size = reader.size();
    if (!size.isValid() || qint64(size.width()) * size.height() > 64000000)
        return false;
    if (size.width() > 800 || size.height() > 800)
        reader.setScaledSize(size.scaled(800, 800, Qt::KeepAspectRatio));
    const auto image = reader.read();
    if (image.isNull() || !QDir().mkpath(folder))
        return false;
    QSaveFile out(folder + "/" + code + ".jpg");
    if (!out.open(QIODevice::WriteOnly) || !image.save(&out, "JPEG", 88) || !out.commit())
        return false;
    return true;
}
inline bool frame(const QString &folder,const QString &code,const QImage &image) {
    if (image.isNull()) return false;
    const auto thumb = image.width()>800 || image.height()>800
        ? image.scaled(800,800,Qt::KeepAspectRatio,Qt::SmoothTransformation) : image;
    // Skip black lead-ins and solid transition frames.
    const auto sample = thumb.scaled(32,18).convertToFormat(QImage::Format_RGB32);
    int lo=255, hi=0;
    for (int y=0;y<sample.height();++y) for (int x=0;x<sample.width();++x) {
        const int luma=qGray(sample.pixel(x,y));
        lo=qMin(lo,luma);
        hi=qMax(hi,luma);
    }
    if (hi-lo<16) return false;
    const auto dir=folder+"/frames";
    if (!QDir().mkpath(dir)) return false;
    QSaveFile out(dir+"/"+code+".jpg");
    return (out.open(QIODevice::WriteOnly) && thumb.save(&out,"JPEG",88) && out.commit());
}
inline QStringList priority(const QSet<QString> &pending,const QString &playing) {
    auto work=pending.values();
    if(!playing.isEmpty() && work.removeOne(playing)) work.prepend(playing);
    return work;
}
inline QString idleJob(const QSet<QString> &missing,const QHash<QString,QUrl> &urls,
                       const QHash<QString,qint64> &retry,qint64 now,const QSet<QString> &focus={}) {
    for(const auto &id:focus)
        if(missing.contains(id) && urls.contains(id) && retry.value(id)<=now) return id;
    for(const auto &id:missing) if(urls.contains(id) && retry.value(id)<=now) return id;
    return {};
}
}

