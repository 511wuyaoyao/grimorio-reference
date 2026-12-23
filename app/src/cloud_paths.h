#pragma once
#include "grimorio.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace CloudPaths {
    static QString path() {
        const auto dir = qEnvironmentVariable("OneDrive");
        return dir.isEmpty() ? QString() : QDir::fromNativeSeparators(QDir(dir).absoluteFilePath("Grimorio.grimorio"));
    }
    static bool prepare(const QString &root) {
        if (path().isEmpty() || QDir(root)!=QDir(path())) return true;
        QFile marker(QDir(root).filePath("onedrive.json"));
        if (!marker.exists()) return true;
        if (!marker.open(QIODevice::ReadOnly)) return false;
        const auto config = QJsonDocument::fromJson(marker.readAll()).object();
        const auto local = QDir::toNativeSeparators(QDir(root).absoluteFilePath(".."));
        const auto base = QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(local)));
        const auto stored = config["originalRoot"].toString();
        if (stored.isEmpty() || !QDir::isAbsolutePath(stored) || !QDir(base).exists()) return false;
        return grim_cloud_paths(stored.toUtf8().constData(), base.toUtf8().constData()) != 0;
    }
}
