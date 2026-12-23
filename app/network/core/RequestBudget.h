#pragma once
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

namespace NetworkBudget {
struct Limits {
    int hourly, batch;
    qint64 spacingMs, pauseMs, cooldownMs, repeatMs;
};
struct Decision {
    qint64 waitMs = 0;
    bool blocked = false;
    bool failed = false;
    bool recovery = false;
};

// QSaveFile publishes the shared cooldown atomically. Interactive playback
// only reads it, without consuming or waiting for a background sync slot.
inline Decision playback(const QString &dir, qint64 now) {
    QFile file(dir + "/requests.json");
    if (!file.exists()) return {};
    if (!file.open(QIODevice::ReadOnly)) return {0,false,true};
    const auto state = QJsonDocument::fromJson(file.readAll()).object();
    if (!state["times"].isArray() || (state.contains("blockedUntil") && !state["blockedUntil"].isNull() && !state["blockedUntil"].isDouble()) || state.value("lastBlock").toInteger() > now + 1000) return {0,false,true};
    const auto until = state.value("blockedUntil").toInteger();
    return until > now ? Decision{until-now,true} : Decision{0,false,false,until>0};
}

// The lock covers reading and reserving a slot, never network I/O.
// Failed requests still consume their slots. No account identifiers are stored.
inline Decision reserve(const QString &dir, qint64 now, const Limits &limits, bool restricted = false, qint64 retry = 0, bool foreground = false, bool success = false) {
    const Decision failure{0,false,true};
    if (limits.hourly<=0 || limits.batch<=0 || limits.spacingMs<=0 || limits.pauseMs<=0 ||
        limits.cooldownMs<=0 || limits.repeatMs<=0) return failure;
    if (!QDir().mkpath(dir)) return failure;
    QLockFile lock(dir + "/requests.lock");
    if (!lock.tryLock(restricted ? 1500 : 30))
        return lock.error() == QLockFile::LockFailedError && !restricted ? Decision{1000} : failure;
    QFile file(dir + "/requests.json");
    QJsonObject state;
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) return failure;
        state = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        if (!state["times"].isArray() || (state.contains("blockedUntil") && !state["blockedUntil"].isNull() && !state["blockedUntil"].isDouble()) || state.value("lastBlock").toInteger() > now + 1000) return failure;
    }
    constexpr qint64 hour = 3600000;
    QJsonArray times;
    for (const auto &value : state["times"].toArray()) {
        const qint64 stamp = value.toInteger();
        if (stamp <= 0 || stamp > now + 86400000) return failure;
        if (stamp > now - hour) times.append(stamp);
    }
    const qint64 until = state.value("blockedUntil").toInteger();
    const qint64 last = state.value("lastBlock").toInteger();
    if (restricted) {
        const bool fresh = until <= now;
        const auto fallback = last && now - last < 24*hour ? limits.repeatMs : limits.cooldownMs;
        state["blockedUntil"] = qMax(fresh ? now + fallback : until, now + retry);
        if (fresh) state["lastBlock"] = now;
        state.remove("trialUntil");
    } else if (success) {
        if (until > now || !state.contains("trialUntil")) return {};
        state.remove("trialUntil");
        state.remove("blockedUntil");
    } else {
        if (until > now) return {until - now, true};
        if (until > 0) {
            const auto lease = state["trialUntil"].toInteger();
            if (lease > now) return {lease-now};
            state["trialUntil"] = now + 30000;
        } else if (foreground) return {};
        if (!foreground) {
        qint64 next = state["next"].toInteger();
        if (times.size() >= limits.hourly) next = qMax(next, times.first().toInteger() + hour);
        if (next > now) return {next - now};
        const int count = (state["batch"].toInt()+1)%limits.batch;
        state["batch"] = count;
        state["next"] = now + (count ? limits.spacingMs : limits.pauseMs);
        times.append(now);
        }
    }
    state["times"] = times;
    QSaveFile out(file.fileName());
    const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit()) return failure;
    return restricted ? Decision{state.value("blockedUntil").toInteger()-now,true} : Decision{};
}
}
