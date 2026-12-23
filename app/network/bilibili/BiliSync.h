#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QPointer>
#include <QString>
#include <QJsonObject>
#include <QJsonArray>
class Nucleo;
class QTimer;
class QWidget;

class BiliSync final : public QObject {
    Q_OBJECT
public:
    explicit BiliSync(Nucleo *core);
    // Login belongs to BiliModule.
    Q_PROPERTY(QJsonObject folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QJsonObject pendingMoves READ pendingMoves NOTIFY foldersChanged)
    Q_PROPERTY(QStringList queuedFolders READ queuedFolders NOTIFY estadoBili)
    QJsonObject pendingMoves() const { return m_moves; }
    QStringList queuedFolders() const { return m_upcoming + m_refreshQueue; }
    QJsonObject folders() const { return m_folders; }
    Q_INVOKABLE void setFolders(const QJsonObject &changes);
    Q_INVOKABLE void refreshFolder(const QString &local);
    Q_INVOKABLE void focusFolder(const QString &local);
    Q_INVOKABLE void activarBili(bool enabled);
    Q_PROPERTY(bool biliEnabled READ biliActivo NOTIFY estadoBili)
    Q_PROPERTY(bool biliBusy READ biliBusy NOTIFY estadoBili)
    Q_PROPERTY(bool biliError MEMBER m_biliError NOTIFY estadoBili)
    Q_PROPERTY(QString biliStatus READ statusText NOTIFY estadoBili)
    Q_PROPERTY(QString readingFolder MEMBER m_readingFolder NOTIFY estadoBili)
    Q_PROPERTY(double stageProgress MEMBER m_stageProgress NOTIFY estadoBili)
    QString statusText() const { return m_queueHint + m_biliStatus; }
    bool biliActivo() const;
    bool biliBusy() const { return m_running; }
signals:
    void foldersChanged();
    void estadoBili();
    void detailsReady(const QJsonObject &entries);
    void aviso(const QString &mensaje, bool error);
private:
    Nucleo *m_nucleo;
    QJsonObject m_folders, m_moves;
    QStringList m_upcoming;
    void reloadFolders();
    QJsonObject cache;
    QString cacheFile;
    QString m_biliStatus, m_queueHint;
    double m_stageProgress = -1;
    bool m_biliError = false;
    void iniciarBili();
    void syncBili(bool manual = false);
    void finBili(const QString &msg, bool error);
    QPointer<QWidget> m_bili;
    QTimer *m_debounce = nullptr;
    bool m_write = false;
    int m_pendingActions = 0;
    QJsonArray m_recovery;
    QString m_recoveryUid;
    QElapsedTimer m_elapsed;
    bool m_verify = false;
    bool m_manual = false;
    bool m_waiting = false;
    int m_round = 0;
    bool m_running = false;
    bool m_more = false;
    bool m_full = false;
    QString m_focus, m_readingFolder, m_refresh;
    QStringList m_refreshQueue;
    QTimer *m_permit = nullptr;
    QTimer *m_watchdog = nullptr;
    void openPage();
    void reserveRequest(bool opening);
    void restricted(const QString &reason, qint64 wait);
};