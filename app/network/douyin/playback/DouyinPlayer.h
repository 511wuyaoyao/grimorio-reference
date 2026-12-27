#pragma once
#include <QMediaPlayer>
#include <QPointer>
#include <QWidget>
#include <QTimer>
#include <QCache>
#include <QDateTime>

class DouyinPlayer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY qualityChanged)
public:
    int quality() const;
    void setQuality(int value);
    class DouyinCovers *covers=nullptr;
    using Chunk=std::function<void(qint64,QByteArray)>;
    void range(const QUrl &url,qint64 start,qint64 end,Chunk callback);
    ~DouyinPlayer() override;
    Q_INVOKABLE bool accepts(const QUrl &url) const;
    Q_INVOKABLE void start(QObject *target,const QUrl &url);
    Q_INVOKABLE void frameControl(QObject *target,const QVariantMap &options);
    Q_INVOKABLE void pausePicture(QObject *target,bool paused);
    Q_INVOKABLE void selectPage(QObject *target,int index);
    Q_INVOKABLE void release(QObject *target);
    Q_INVOKABLE QString capture(QObject *target);
signals:
    void qualityChanged();
    void album(QObject *target,int index,int count,const QUrl &image,bool hasMusic);
    void frameState(QObject *target,int position,int duration,bool playing);
    void musicReady(QObject *target);
    void ready(QObject *target);
    void failed(QObject *target,const QString &message);
private:
    QPointer<QMediaPlayer> player, soundtrack;
    class DouyinFrames *frames=nullptr;
    void attachMusic(const QUrl &url,bool preferMusic);
    QPointer<QWidget> page;
    QMetaObject::Connection error, destroyedPlayer, frameConnection;
    quint64 generation=0;
    QString videoId, request;
    Chunk pending;
    QPointer<QTimer> probe;
    QTimer rangeTimeout;
    bool retained=false;
    bool reused=false;
    bool switched=false;
    struct Recent {QUrl url; qint64 expires;};
    QCache<QString,Recent> recent{8};
    int activeQuality=0;
    bool ordinary=false;
    void received(const QJsonObject &obj);
    int count=1,index=0;
    class AlbumImage *picture=nullptr;
    QPointer<class QNetworkReply> download;
    void loadPage();
    void checkMusic(int remaining);
    void clear(bool keepPage=false);
    void fail(const QString &message);
};
