#include "traer.h"
#include "nucleo.h"
#include "../network/bilibili/RequestPolicy.h"
#include "video_web_window.h"
#include <QBuffer>
#include <QPainter>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QDateTime>
#include "../network/core/CoverCache.h"
#ifdef Q_OS_WIN
#include <QPushButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QInputDialog>
#include <memory>
#include <QLineEdit>
#include <QListWidget>
#include <QDialogButtonBox>
#include <QSettings>
#endif

namespace {
QUrl enlace(const QString &texto)
{
    static const QRegularExpression link(QStringLiteral(R"(https?://[^\s<>"，。]+)"),
                                         QRegularExpression::CaseInsensitiveOption);
    QUrl u(link.match(texto).captured());
    if (!u.isValid() || !u.userInfo().isEmpty() || u.port() != -1) return {};
    const auto host = u.host().toLower();
    const auto path = u.path();
    static const QRegularExpression yt(QStringLiteral(R"(^/(?:shorts/|embed/|live/)?([\w-]{11})/?$)"));
    static const QRegularExpression insta(QStringLiteral(R"(^/(?:[\w.]+/)?(reel|reels|p|tv)/([\w-]{1,64})/?$)"));
    if (host=="instagram.com" || host=="www.instagram.com" || host=="m.instagram.com") {
        const auto m=insta.match(path);
        if (!m.hasMatch()) return {};
        return QUrl("https://www.instagram.com/"+QString(m.captured(1)=="p"?"p":"reel")+"/"+m.captured(2)+"/");
    }
    const bool shortUrl=host=="youtu.be" || host=="www.youtu.be";
    const bool embed=host=="youtube-nocookie.com" || host=="www.youtube-nocookie.com";
    if (shortUrl || embed || host=="youtube.com" || host=="www.youtube.com" || host=="m.youtube.com" || host=="music.youtube.com") {
        QString id;
        if (!shortUrl && !embed && path=="/watch") {
            auto ids=QUrlQuery(u).allQueryItemValues("v");
            if (ids.size()!=1 || !yt.match("/"+ids.first()).hasMatch() || ids.first().size()!=11) return {};
            id=ids.first();
        } else {
            const bool bare=path.count('/')==1 || (path.count('/')==2 && path.endsWith('/'));
            if (shortUrl!=bare || (embed && !path.startsWith("/embed/"))) return {};
            id=yt.match(path).captured(1);
        }
        if(id.isEmpty()) return {};
        return QUrl("https://www.youtube.com/watch?v="+id);
    }
    static const QRegularExpression pagina(QStringLiteral(
        R"(^(?:(?:[\w-]+\.)*bilibili\.com/(?:video/|bangumi/play/)|b23\.tv/|(?:[\w-]+\.)*xiaohongshu\.com/(?:explore/|discovery/item/|user/profile/)|(?:www\.)?douyin\.com/(?:video|note)/|v\.douyin\.com/|xhslink\.com/).+)"));
    if (!pagina.match(host + path + (u.hasQuery() ? "?" + u.query() : QString())).hasMatch()) return {};
    u.setScheme("https");
    return u;
}
}

bool Traer::esVideoWeb(const QString &texto) const { return !enlace(texto).isEmpty(); }

void Traer::guardarVideoWeb(const QString &texto, const QString &carpeta)
{
    const auto u = enlace(texto);
    if (u.isEmpty()) {
        emit aviso(QStringLiteral("请粘贴抖音、哔哩哔哩、YouTube、Instagram 或小红书的视频页面链接"), true);
        return;
    }
    const auto site = u.host().contains("bilibili") || u.host()=="b23.tv" ? QStringLiteral("哔哩哔哩")
                    : u.host().contains("douyin") ? QStringLiteral("抖音")
                    : u.host()=="www.instagram.com" ? QStringLiteral("Instagram")
                    : u.host().contains("youtu") ? QStringLiteral("YouTube") : QStringLiteral("小红书");
    const auto key = u.path()=="/watch" ? QUrlQuery(u).queryItemValue("v") : u.path().section('/',-1,-1,QString::SectionSkipEmpty);
    const auto title = site + " - " + key.left(64);
    QImage card(640,360,QImage::Format_RGB32);
    card.fill(QColor(32,38,46));
    QPainter p(&card);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(101,201,198));
    p.drawPolygon(QPolygonF{{296,81},{296,165},{366,123}});
    p.setPen(Qt::white);
    QFont font = p.font();
    font.setPixelSize(34);
    p.setFont(font);
    p.drawText(QRect(0,196,640,54),Qt::AlignCenter,site);
    font.setPixelSize(21);
    p.setFont(font);
    p.setPen(QColor(188,201,214));
    p.drawText(QRect(0,252,640,44),Qt::AlignCenter,p.fontMetrics().elidedText(key,Qt::ElideMiddle,570));
    p.end();
    QBuffer buf;
    buf.open(QIODevice::WriteOnly);
    card.save(&buf,"JPEG",85);
    const QString html = QStringLiteral("<!doctype html><meta charset=utf-8><meta name=\"grimorio:captura\" content=\"data:image/jpeg;base64,%1\"><title>%2</title><a href=\"%3\">%2</a>")
        .arg(QString::fromLatin1(buf.data().toBase64()),title.toHtmlEscaped(),u.toString(QUrl::FullyEncoded).toHtmlEscaped());
    if (m_nucleo->isIndexFolder(carpeta)) {
        m_nucleo->indexVideo(carpeta, u.toString(QUrl::FullyEncoded), title, html);
        return;
    }
    guardarDatos(html.toUtf8(),"text/html",title,carpeta,u.toString(QUrl::FullyEncoded));
}

void Traer::reproducirWeb(const QString &texto)
{
    const auto url = enlace(texto);
    if (url.isEmpty()) return;
#ifdef Q_OS_WIN
    if (url.host().contains("bilibili") || url.host()=="b23.tv") {
        auto d=BiliPolicy::enter(BiliPolicy::Account);
        if (d.failed || d.waitMs) { emit aviso(QStringLiteral("离线或访问受限，暂不能打开 B 站网页"),true); return; }
    }
    const bool official = url.host()=="bilibili.com" || url.host().endsWith(".bilibili.com") || url.host()=="b23.tv";
    static QPointer<VideoWeb> active;
    if (official && active && active->openOfficial(url)) return;
    auto *web = new VideoWeb(url, {}, false, official);
    if (url.host()=="www.instagram.com") {
        for(int delay:{1800,5500,12000}) QTimer::singleShot(delay,web,[self=QPointer<Traer>(this),web,url]{
            web->readPage(":/instagram/poster.js",[self,url](QJsonArray a){
                if(self && a.size()==2 && enlace(a[0].toString())==url)
                    self->requestSocialCover(self->socialCode(url.toString()),QUrl(a[1].toString()));
            });
        });
    }
    if (official) {
        active = web;
        web->onRestriction=BiliPolicy::monitor(BiliPolicy::Account);
        web->canNavigate=[] { auto d=BiliPolicy::state(); return !d.failed && !d.blocked; };
    }
#else
    QDesktopServices::openUrl(url);
#endif
}
#include "../network/core/Collections.inc"
