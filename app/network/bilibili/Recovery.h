#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace BiliRecovery {
// Keep both halves of a move together. Never replay a stale batch.
inline QStringList endpoints(const QJsonObject &op) {
    QStringList ids;
    if (op["kind"] != "membership" || op["bv"].toString().isEmpty()) return {};
    for (const auto key : {"add","del"}) {
        for (const auto &id : op[key].toArray()) {
            if (id.toString().isEmpty()) return {};
            ids << op["bv"].toString()+"/"+key+"/"+id.toString();
        }
    }
    return ids;
}

inline QJsonArray remaining(const QJsonArray &actions, const QStringList &attempted) {
    QJsonArray result;
    for (const auto &v : actions) {
        const auto keys = endpoints(v.toObject());
        if (keys.isEmpty()) return {};
        bool blocked = false;
        for (const auto &key : keys) blocked |= attempted.contains(key);
        if (!blocked) result.append(v);
    }
    return result;
}

inline bool current(const QJsonObject &state, const QString &uid, const QJsonObject &op) {
    if (uid.isEmpty() || state["uid"] != uid || endpoints(op).isEmpty()) return false;
    const auto entry = state["pending"].toObject()[op["bv"].toString()].toObject();
    const auto desired = entry["desired"].toObject();
    if (desired.size() != op["add"].toArray().size()+op["del"].toArray().size()) return false;
    for (const auto key : {"add","del"}) {
        for (const auto &id : op[key].toArray()) {
            if (!entry["issued"].toArray().contains(id) ||
                desired[id.toString()] != QJsonValue(QString(key) == "add")) return false;
        }
    }
    return true;
}
}
