#include "../CropController.h"
#include <QTemporaryDir>
#include <QPainter>
#include <QTimer>
#include <cassert>
using namespace AutoCrop;
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QImage frame(540,960,QImage::Format_RGB32);
    frame.fill(Qt::black);
    assert(detect(frame,false).isEmpty());
    assert(poster(frame).size()==frame.size());
    {QPainter p(&frame); p.fillRect(0,328,540,304,Qt::cyan);}
    const QRectF target(0,328./960,1,304./960);
    assert(close(detect(frame,false),target));
    assert(close(detect(frame.transformed(QTransform().rotate(90)),false),QRectF(target.y(),0,target.height(),1)));
    const auto cover=poster(frame);
    assert(cover.width()==540 && std::abs(cover.height()-304)<=4);
    assert(frame.height()==960 && poster(cover).size()==cover.size());
    assert(poster(frame.transformed(QTransform().rotate(90))).size()==cover.size().transposed());
    QImage sub=frame.copy();
    {QPainter p(&sub);p.fillRect(100,760,340,30,Qt::white);}
    assert(detect(sub,false).bottom()>.82);
    const auto captioned=poster(sub);
    assert(captioned.height()>cover.height());
    assert(captioned.pixelColor(200,captioned.height()-10)==Qt::white);
    QTemporaryDir dir;
    assert(dir.isValid());
    QVideoSink sink;
    CropController c(dir.path(),nullptr);
    c.open("test",.5625);
    sink.setVideoFrame(QVideoFrame(frame));
    QTimer t;
    int phase=0;
    QObject::connect(&t,&QTimer::timeout,[&]{
        if(!phase && close(c.area(),target)) {
            CropFactory factory(dir.path());
            assert(close(factory.preview("test")["area"].toRectF(),target));
            assert(factory.preview("other")["area"].toRectF()==full);
            CropController reopened(dir.path(),nullptr);
            reopened.open("test",0);
            assert(close(reopened.area(),target));
            reopened.open("test",.5625);
            assert(close(reopened.area(),target));
            reopened.open("test",1.777);
            assert(reopened.area()==full);
            c.open("test",.5625);
            assert(close(c.area(),target));
            frame.fill(Qt::green);
            sink.setVideoFrame(QVideoFrame(frame));
            phase++;
        } else if(phase && c.area()==full) {
            c.choose("manual",target);
            c.open("test",.5625);
            assert(c.mode()=="manual" && close(c.area(),target));
            c.open("other",.5625);
            assert(c.area()==full && c.mode()=="auto");
            c.open("test",1.77);
            assert(c.area()==full);
            qInfo("crop tests passed");app.exit(0);
        }
        c.sample(&sink);
    });
    t.start(320);
    QTimer::singleShot(8000,[]{QCoreApplication::exit(2);});
    return app.exec();
}
