#pragma once
#include <QObject>
#include <QCache>
#include <QMediaPlayer>
#include <QPointer>
#include <QJsonObject>
#include <functional>
class BiliModule;

class BiliPlayer final : public QObject {
    Q_OBJECT
  public:
    explicit BiliPlayer(BiliModule *module);
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
    Q_PROPERTY(int current READ current NOTIFY choicesChanged)
    QVariantList choices() const { return menu; }
    int current() const { return selected; }
    Q_INVOKABLE void startOfficial(QObject *target, const QUrl &link);
    Q_INVOKABLE void frameControl(QObject *target,const QVariantMap &options);
    Q_INVOKABLE void selectQuality(int quality);
    ~BiliPlayer() override;
    Q_INVOKABLE bool accepts(const QUrl &link) const;
    Q_INVOKABLE void restart(QObject *target, const QUrl &link, int quality);
    Q_INVOKABLE void start(QObject *target, const QUrl &link);
    Q_INVOKABLE QString capture(QObject *target);
    Q_INVOKABLE void release(QObject *target);
  signals:
    void frameState(QObject *target,int ms,int length,bool playing);
    void ready(QObject *target);
    void failed(QObject *target, const QString &message);
    void choicesChanged();

  private:
    struct Source {
        QUrl url, audio;
        qint64 size = 0, audioSize = 0;
        QByteArray videoHead, audioHead;
    };
    QPointer<QWidget> official;
    struct WebFrames *frames=nullptr;
    QString officialId;
    BiliModule *module;
    struct Playlist {
        QJsonObject data;
        qint64 expires;
    };
    QCache<QString, Playlist> sources{32};
    QJsonObject tracks;
    QVariantList menu;
    QString key;
    bool switching = false;
    int selected = 0;
    void choose(int quality);
    QMetaObject::Connection errorConnection, frameConnection;
    bool allowed();
    void openSource(const QString &key, Source source);
    void attachSource(const QString &key, Source source);

    void fail(const QString &message);
    QPointer<QMediaPlayer> player, soundtrack;

    quint64 generation = 0;
};
