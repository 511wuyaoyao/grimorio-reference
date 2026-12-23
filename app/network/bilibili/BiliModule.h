#pragma once
#include <QObject>
#include <QPointer>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QElapsedTimer>
#include <QSet>
#include <functional>
class QWidget;
class QImage;

class BiliModule final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int folderTotal READ folderTotal NOTIFY coversChanged)
    Q_PROPERTY(int folderCached READ folderCached NOTIFY coversChanged)
    QStringList focusItems;
    QSet<QString> focusCodes;
    Q_PROPERTY(bool offline READ offline WRITE setOffline NOTIFY accountChanged)
    Q_PROPERTY(bool backgroundPaused READ backgroundPaused WRITE setBackgroundPaused NOTIFY accountChanged)
    Q_PROPERTY(QString confirmed MEMBER confirmed NOTIFY accountChanged)
    Q_PROPERTY(QString account READ account NOTIFY accountChanged)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY accountChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY accountChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY accountChanged)
    Q_PROPERTY(bool cooling READ cooling NOTIFY accountChanged)
    Q_PROPERTY(bool officialPlayback READ officialPlayback WRITE setOfficialPlayback NOTIFY playbackChanged)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(int coverTotal READ coverTotal NOTIFY coversChanged)
    Q_PROPERTY(int catalogVersion MEMBER catalogVersion NOTIFY catalogChanged)
    Q_PROPERTY(QString coverWarning MEMBER coverWarning NOTIFY coversChanged)
    Q_PROPERTY(int coverCount READ coverCount NOTIFY coversChanged)
  public:
    int folderTotal() const { return focusCodes.size(); }
    int folderCached() const {
        int n=0;
        for (const auto &codeId : focusCodes) if (!missingImages.contains(codeId)) ++n;
        return n;
    }
    void setFocusItems(const QStringList &items) {
        focusItems=items;
        focusCodes.clear();
        for (const auto &item : items) {
            const auto id=videoCode(item);
            if (!id.isEmpty()) focusCodes.insert(id);
        }
        emit coversChanged();
    }
    explicit BiliModule(const QString &root);
    ~BiliModule() override;
    QString account() const { return status; }
    bool loggedIn() const { return !profile.isEmpty(); }
    QString notice() const { return message; }
    bool checking() const { return checkingNow; }
    bool cooling() const { return cooldownTimer.isActive(); }
    bool officialPlayback() const;
    void setOfficialPlayback(bool enabled);
    int quality() const { return preferred; }
    int coverCount() const { return catalog.size()-missingImages.size(); }
    int coverTotal() const { return catalog.size(); }
    void setCatalog(const QJsonObject &cards);
    Q_INVOKABLE QString videoCode(const QString &id) const { return cardCodes.value(id); }
    Q_INVOKABLE QUrl cachedCover(const QString &bv);
    bool offline() const;
    bool backgroundPaused() const;
    void setOffline(bool);
    void setBackgroundPaused(bool);
    void setQuality(int value);
    Q_INVOKABLE void login();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QUrl cover(const QString &bv);
    Q_INVOKABLE void watch(const QString &bv, bool active);
    bool cacheFrame(const QString &bv, const QImage &image);
    void updateDetails(const QJsonObject &entries);
    bool storeCover(const QString &bv, const QByteArray &data);
    void remember(const QString &bv, QUrl image);
    using Chunk = std::function<void(qint64, QByteArray)>;
    void range(const QUrl &url, qint64 start, qint64 end, Chunk callback);
    void setMediaBackups(const QUrl &primary, const QJsonArray &urls);
    void cancel();
    void resolve(const QString &bv, int part, std::function<bool(QString)> reuse,
                 std::function<void(QJsonObject)> done);
  signals:
    void accountChanged();
    void playbackChanged();
    void qualityChanged();
    void coversChanged();
    void catalogChanged();
    void coverReady(const QString &bv);
    void profileChanged();

  private:
    int sequence = 0;
    QHash<int, Chunk> requests;
    QHash<QUrl,QUrl> backups;
    void readRange(const QUrl &url, qint64 start, qint64 end, Chunk callback, bool retry);
    QHash<QString,qint64> nextOffset;
    QHash<QString,QJsonObject> views;
    QHash<QString,qint64> viewExpiry;
    bool resolving = false;
    int preferred;
    QString status, profile, folder;
    QPointer<QWidget> page, loginWindow, coverPage;
    QHash<QString, int> viewers;
    QTimer queueTimer, cooldownTimer;
    QString message, confirmed;
    QHash<QString,qint64> retryAt;
    QString currentCover;
    void prioritizeCover(const QString &bv);
    void allowCover();
    QStringList coverWork(bool fill, qint64 now) const;
    qint64 fillAfter=0;
    bool checkingNow = false;
    void showCooldown(qint64 waitMs);
    QNetworkAccessManager images;
    QSet<QString> saved, pending, downloading;
    QHash<QString, QString> aids;
    QHash<QString, QUrl> urls;
    int catalogVersion=0;
    QString coverWarning;
    QHash<QString,QString> cardCodes;
    QSet<QString> catalog, missingImages, missingUrls, dirtyUrls, inFlight;
    QTimer persistTimer, idleTimer;
    QElapsedTimer activity;
    bool eventFilter(QObject *, QEvent *) override;
    bool idle() const;
    void saveUrls();
    void pump();
    void closePage();
    void updateAccount(const QJsonObject &obj);
};
