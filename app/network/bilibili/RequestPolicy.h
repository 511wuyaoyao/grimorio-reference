#pragma once
#include "RequestBudget.h"
#include <QSettings>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QTimer>

namespace BiliPolicy {
using BiliBudget::Decision;
enum Job { Media, Account, Edit, Sync, Metadata, Image };
inline QString directory() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/BiliSync";
}
inline qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
inline bool offline() { return QSettings().value("bili/offline",false).toBool(); }
inline bool paused() { return QSettings().value("bili/backgroundPaused",false).toBool(); }
inline QElapsedTimer urgent;
inline QElapsedTimer syncPriority;
inline bool syncActive = false;
inline bool resolvingMedia = false;
inline bool unsafe = false;
inline qint64 monotonicEnd = 0;
inline qint64 ticks() { static QElapsedTimer t; if(!t.isValid()) t.start(); return t.elapsed(); }
inline qint64 retryDelay(QString value, qint64 time) {
    bool ok = false;
    auto seconds = value.trimmed().toLongLong(&ok);
    if (ok) return qBound<qint64>(0,seconds,253402300799LL)*1000;
    value=value.trimmed();
    if (value.endsWith(" GMT")) value.replace(value.size()-3,3,"+0000");
    const auto date=QDateTime::fromString(value,Qt::RFC2822Date);
    return date.isValid()?qMax<qint64>(0,date.toMSecsSinceEpoch()-time):0;
}
inline void log(Job job, const char *event, int code=0, qint64 delay=0) {
    const auto dir = directory();
    if (!QDir().mkpath(dir)) return;
    static QString last;
    const auto day = QDate::currentDate().toString(Qt::ISODate);
    if (last != day) {
        last = day;
        for (const auto &name : QDir(dir).entryList({"policy-????-??-??.jsonl"},QDir::Files)) {
            auto date = QDate::fromString(name.mid(7,10),Qt::ISODate);
            if (date.isValid() && date.daysTo(QDate::currentDate())>=7) QFile::remove(dir+"/"+name);
        }
    }
    QFile f(dir+"/policy-"+day+".jsonl");
    if (f.open(QIODevice::Append)) f.write(QJsonDocument(QJsonObject{
        {"ms",now()},{"job",int(job)},{"event",QString::fromLatin1(event)},{"code",code},{"delayMs",delay}
    }).toJson(QJsonDocument::Compact)+"\n");
}
inline Decision state() {
    if (unsafe || offline()) return {0,false,true};
    auto d = BiliBudget::playback(directory(),now());
    if (d.blocked) monotonicEnd = qMax(monotonicEnd,ticks()+d.waitMs);
    if (monotonicEnd>ticks()) return {qMax<qint64>(1,monotonicEnd-ticks()),true};
    return d;
}
inline Decision enter(Job job, bool fill=false, bool currentCover=false) {
    auto d = state();
    if (d.failed || d.blocked) return d;
    if (job>=Edit && paused()) return {2000};
    if (job==Sync || job==Edit) syncPriority.start();
    if (job>=Sync && !(job==Image && currentCover && !fill) && (resolvingMedia || (urgent.isValid() && urgent.elapsed()<2500))) return {500};
    if ((job==Metadata || fill) && (syncActive || (syncPriority.isValid() && syncPriority.elapsed()<1500))) return {1500};
    const bool foreground = job<=Account || (job==Image && !fill);
    if (!foreground || d.recovery)
        d = BiliBudget::reserve(directory(),now(),false,0,foreground);
    if (!d.waitMs && !d.failed) log(job,"permit");
    return d;
}
inline Decision restrictFor(Job job, int code, QString retry={}) {
    auto d = BiliBudget::reserve(directory(),now(),true,retryDelay(retry,now()));
    if (d.failed) unsafe = true;
    monotonicEnd = qMax(monotonicEnd,ticks()+d.waitMs);
    log(job,"restricted",code,d.waitMs);
    return d;
}
inline auto monitor(Job job) {
    return [job](int code,const QString &retry) { restrictFor(job,code,retry); };
}
inline void success(Job job) {
    // On Windows an open QFile prevents QSaveFile from replacing requests.json.
    // playback closes its read handle before reserve takes the write lock.
    const auto snapshot=BiliBudget::playback(directory(),now());
    if (snapshot.recovery) {
        const auto result=BiliBudget::reserve(directory(),now(),false,0,false,true);
        if (result.failed || result.waitMs) {
            log(job,"recovery-write-failed",0,result.waitMs);
            return;
        }
        log(job,"recovered");
    }
    log(job,"success");
}
inline int delay(qint64 ms) { return int(qBound<qint64>(1LL,ms,3600000LL)); }
}
