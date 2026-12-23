#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QObject>
#include <QVariantMap>

// Keep only millisecond boundaries, shared by all views of a library item.
class ClipStore : public QObject {
    Q_OBJECT
    QString dir;
    QString path(const QString &key) const {
        return dir + "/" + QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex() + ".json";
    }
public:
    explicit ClipStore(const QString &lib) : dir(lib + "/playback/clips") {}
    static bool valid(const QJsonArray &ranges) {
        if (ranges.isEmpty() || ranges.size() > 4096) return false;
        qint64 last = 0;
        for (const auto &entry : ranges) {
            const auto r = entry.toObject();
            const auto a = r["start"].toInteger(-1), b = r["end"].toInteger(-2);
            if (last < 0 || a < last || (b != -1 && b <= a)) return false;
            last = b;
        }
        return true;
    }
    Q_INVOKABLE QVariantList read(const QString &key) const {
        QFile file(path(key));
        if (key.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return {};
        const auto data = QJsonDocument::fromJson(file.readAll()).object();
        const auto ranges = data.contains("ranges") ? data["ranges"].toArray() : QJsonArray{data};
        return valid(ranges) ? ranges.toVariantList() : QVariantList{};
    }
    Q_INVOKABLE bool write(const QString &key, const QVariantList &items) {
        const auto ranges = QJsonArray::fromVariantList(items);
        if (key.isEmpty() || !valid(ranges)) return false;
        QSaveFile file(path(key));
        const auto bytes = QJsonDocument(QJsonObject{{"ranges",ranges}}).toJson(QJsonDocument::Compact);
        return QDir().mkpath(dir) && file.open(QIODevice::WriteOnly) &&
               file.write(bytes) == bytes.size() && file.commit();
    }
    Q_INVOKABLE bool clear(const QString &key) {
        QFile file(path(key));
        return !key.isEmpty() && (!file.exists() || file.remove());
    }
};

