#include "../../src/nucleo.h"
#include "../../src/video_web_window.h"
#include <QSettings>
bool Nucleo::douyinPaused() const {
    return QSettings().value("douyin/paused/"+raiz(),false).toBool();
}
void Nucleo::setDouyinPaused(bool paused) {
    QSettings().setValue("douyin/paused/"+raiz(),paused);
    emit douyinChanged();
    if(!paused) runDouyin(true);
}
#ifdef Q_OS_WIN
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>
#include "MirrorWindow.h"

void Nucleo::syncDouyin() {runDouyin(false);}
void Nucleo::refreshDouyinFolder(const QString &local)
{
    const auto f=m_douyinFolders.value(local).toObject();
    const auto remote=f["remote"].toString();
    if (remote.isEmpty() || f["hidden"].toBool() || douyinPaused())
        return emit aviso(QStringLiteral("请先启用此抖音收藏夹的同步"),true);
    if (f["pending"].toBool())
        return emit aviso(QStringLiteral("该收藏夹有待核对的移动，请先完成同步"),true);
    if (m_douyinReading==remote || m_douyinRefresh.contains(remote))
        return emit aviso(QStringLiteral("该收藏夹正在更新或已排队"),false);
    emit aviso(QStringLiteral("已优先排队更新「%1」").arg(f["title"].toString()),false);
    if (!douyinBusy()) return runDouyin(true,remote);
    m_douyinRefresh.append(remote);
    emit douyinChanged();
    if (m_douyinRefresh.size()>1) return;
    auto *guard=new QObject(this);
    connect(this,&Nucleo::douyinChanged,guard,[this,guard]{
        if (douyinBusy() || m_douyinRefresh.isEmpty()) return;
        guard->deleteLater();
        const auto queued=m_douyinRefresh;
        m_douyinRefresh.clear();
        for(const auto &id:queued)
            for(const auto &key:m_douyinFolders.keys())
                if(m_douyinFolders.value(key).toObject()["remote"].toString()==id)
                    refreshDouyinFolder(key);
    },Qt::QueuedConnection);
}

void Nucleo::runDouyin(bool background, const QString &remote)
{
    if(douyinBusy() || raiz().isEmpty() || douyinPaused() || (background && m_douyinFolders.isEmpty())) return;
    auto *page=new VideoWeb(QUrl("https://www.douyin.com/user/self"),{},background);
    if(background) page->canNavigate=[] {return true;};
    auto *mirror=new DouyinMirror(page,raiz(),background);
    mirror->refresh=remote;
    m_douyinReading=remote;
    connect(this,&QObject::destroyed,page,&QWidget::close);
    m_douyinSyncing=true;
    m_douyinStatus=QStringLiteral("正在读取抖音收藏夹目录…");
    emit douyinChanged();
    auto active=std::make_shared<bool>(true);
    mirror->reading=[this](const QString &id){m_douyinReading=id; emit douyinChanged();};
    mirror->focused=[this]{return m_douyinFolders.value(m_focusFolder).toObject()["remote"].toString();};
    mirror->onCovers=[this](const QJsonObject &urls){emit douyinCoverUrls(urls);};
    mirror->status=[this](QString message){
        m_douyinStatus=message;
        emit douyinChanged();
    };
    mirror->stopped=[this,active,page,background,remote]{
        if (!remote.isEmpty()) emit aviso(m_douyinStatus,false);
        if(background) page->deleteLater();
        *active=false;
        m_douyinSyncing=false;
        m_douyinReading.clear();
        emit douyinChanged();
        if(m_douyinDeferred) {
            m_douyinDeferred=false;
            QTimer::singleShot(1000,this,[this]{runDouyin(true);});
        }
    };
    connect(page,&QObject::destroyed,this,[this,active]{
        if(!*active) return;
        m_douyinSyncing=false;
        m_douyinReading.clear();
        m_douyinStatus=QStringLiteral("已关闭同步窗口，保留已同步内容");
        emit douyinChanged();
    });
    mirror->commit=[this,mirror](QJsonObject command){
        const auto ticket=mandar(command);
        if(!ticket) return false;
        m_douyinTicket=ticket;
        auto *watch=new QObject(mirror);
        connect(this,&Nucleo::mcpEvent,watch,[watch,mirror,ticket](const QJsonObject &ev){
            if(quint64(ev["cmd"].toInteger())!=ticket) return;
            watch->deleteLater();
            mirror->committed(ev["tipo"]=="hecho",ev["mensaje"].toString());
        });
        return true;
    };
}
#else
void Nucleo::syncDouyin() {}
void Nucleo::refreshDouyinFolder(const QString &) {}
void Nucleo::runDouyin(bool,const QString &) {}
#endif
