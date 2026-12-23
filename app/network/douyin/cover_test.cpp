#include "DouyinCovers.h"
#include "PageData.h"
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlComponent>
#include <QTemporaryDir>
#include <cassert>
struct CoverTest {
    static void run() {
        QTemporaryDir tmp;
        assert(tmp.isValid());
        const QString id="7531234567890123456", url="https://p3-pc-sign.douyinpic.com/test.jpg";
        const QJsonObject items{{"card",id},{"alias",id}};
        Douyin::Works w;
        assert(w.add("0",QJsonDocument::fromJson(R"({"aweme_list":[{"aweme_id":"7531234567890123456","video":{"cover":{"url_list":["https://p3-pc-sign.douyinpic.com/test.jpg"]}}}],"has_more":0})").object()));
        assert(w.covers[id]==url);
        assert(NetworkCovers::priority({"visible",id},id).first()==id);
        DouyinCovers c(tmp.path());
        c.paused=[]{return true;};
        c.setCatalog(items);
        c.remember(w.covers);
        c.setFocusItems({"card","alias"});
        assert(c.folderTotal()==1 && c.folderCached()==0);
        QHash<QString,QUrl> urls{{id,QUrl(url)},{"other",QUrl(url)}};
        assert(NetworkCovers::idleJob({id,"other"},urls,{},10,{id})==id);
        assert(NetworkCovers::idleJob({id,"other"},urls,{{id,20}},10,{id})=="other");
        assert(c.total()==1 && c.cached()==0 && c.urls.size()==1);
        assert(NetworkCovers::idleJob(c.missing,c.urls,{},10)==id);
        assert(NetworkCovers::idleJob(c.missing,c.urls,{{id,20}},10).isEmpty());
        assert(!c.allowed(QUrl("https://douyinpic.com.invalid/x")));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("douyinCovers",&c);
        QQmlComponent comp(&engine,QUrl::fromLocalFile(QFileInfo("cover-ui/NetworkCover.qml").absoluteFilePath()));
        if(comp.isError()) qWarning()<<comp.errors();
        QScopedPointer<QObject> view(comp.createWithInitialProperties({{"itemId","card"},{"link","example"}}));
        assert(view && view->property("dy").toString()==id);
        assert(view->property("image").toUrl().isEmpty());
        c.play(id);
        QImage image(960,1280,QImage::Format_RGB32);
        image.fill(Qt::black);
        assert(!c.frame(id,image));
        for(int y=0;y<640;++y) for(int x=0;x<960;++x) image.setPixel(x,y,0xffffffff);
        assert(c.frame(id,image) && c.cached()==1 && c.folderCached()==1);
        assert(view->property("image").toUrl()==c.local(id));
        assert(c.local(id).path().contains("/frames/"));
        QByteArray bytes;
        QBuffer buf(&bytes);buf.open(QIODevice::WriteOnly);
        image.save(&buf,"PNG");
        assert(!NetworkCovers::store(c.folder,id,"not an image"));
        assert(NetworkCovers::store(c.folder,id,bytes));
        c.complete(id);
        assert(view->property("image").toUrl()==c.local(id));
        assert(!c.local(id).path().contains("/frames/"));
        view->setProperty("link","");
        assert(view->property("image").toUrl().isEmpty() && c.viewers.isEmpty());
        DouyinCovers other(tmp.path());
        other.setCatalog(items);
        assert(other.cached()==1 && other.urls.value(id)==QUrl(url));
        assert(QImage(other.local(id).toLocalFile()).size()==QSize(600,800));
        qInfo()<<"Cover UI refresh, priority, frame fallback, replacement, restart PASS";
    }
};
int main(int argc,char **argv){QGuiApplication app(argc,argv);CoverTest::run();}
