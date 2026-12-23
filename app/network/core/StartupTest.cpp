#include <QtWidgets>
#include <QtMultimedia>
#include <windows.h>
#include <psapi.h>
#include "../../src/video_web_window.h"
#include "../../network/bilibili/BiliModule.h"
#include "../../network/bilibili/playback/BiliPlayer.h"
#include "../../network/douyin/playback/DouyinPlayer.h"
#include "../../network/core/RangeDevice.h"
#include <cassert>
struct Provider {
    QByteArray data;
    int calls=0;
    std::function<void()> interrupt;
    void range(QUrl,qint64 first,qint64 end,std::function<void(qint64,QByteArray)> callback) {
        ++calls;
        if(interrupt) {interrupt();return;}
        assert(first>=OnlineMedia::headSize && end<data.size());
        callback(data.size(),data.mid(first,end-first+1));
    }
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setOrganizationName("Grimorio");app.setApplicationName("Grimorio");
    app.setQuitOnLastWindowClosed(false);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QTemporaryDir tmp;
    if(!tmp.isValid())return 2;
    QTimer::singleShot(120000,&app,[&]{app.exit(9);});
    if(argc==1 || app.arguments().contains("--io")) {
        using namespace OnlineMedia;
        assert(MediaChunk::parse(u"GRM1:1:12:YWJj").bytes=="abc");
        assert(MediaChunk::parse(u"GRM1:1:12:$$").bytes.isEmpty());
        assert(validHead(2,"ab") && !validHead(3,"ab"));
        Provider provider;
        provider.data.resize(5300123);
        for(int i=0;i<provider.data.size();i++)provider.data[i]=char(i%251);
        RangeDevice<Provider> device(&provider,{},provider.data.size(),nullptr,8,provider.data.left(headSize),true);
        auto *thread=QThread::create([&]{
            for(int offset:{0,262140,262144,2000000,2360000,5300000,0}){
                assert(device.seek(offset));
                QByteArray result;while(result.size()<16000 && !device.atEnd()){auto bytes=device.read(16000-result.size());assert(!bytes.isEmpty());result+=bytes;} assert(result==provider.data.mid(offset,16000));
            }
        });
        QEventLoop loop;
        QObject::connect(thread,&QThread::finished,&loop,&QEventLoop::quit);
        thread->start();loop.exec();thread->wait();delete thread;
        assert(provider.calls==3);
        device.cancel();
        assert(device.atEnd() && !device.seek(0) && device.read(8).isEmpty());
        for(int i=0;i<25;i++) {
            RangeDevice<Provider> stream(&provider,{},provider.data.size(),nullptr,8,provider.data.left(headSize));
            provider.interrupt=[&]{stream.cancel();};
            auto *reader=QThread::create([&]{
                assert(stream.seek(headSize));
                assert(stream.read(4096).isEmpty() && stream.atEnd());
            });
            QObject::connect(reader,&QThread::finished,&loop,&QEventLoop::quit);
            reader->start();loop.exec();reader->wait();delete reader;
        }
        provider.interrupt={};
        fprintf(stderr,"CHECK in-flight cancellations passed\n");
        if(argc>1)return 0;
        QStandardPaths::setTestModeEnabled(true);
        app.setApplicationName("GrimorioStartupTest");
        auto *pool=PlaybackEnvironment::shared();
        int completed=0,reuses=0;
        std::function<void()> next;
        next=[&]{
            if(pool->active()) {app.exit(10);return;}
            if(completed==120) {
                QTimer::singleShot(38000,&app,[&]{
                    DWORD end=0;GetProcessHandleCount(GetCurrentProcess(),&end);
                    fprintf(stderr,"CHECK idle handles=%lu active=%d resident=%d cycles=%d reused=%d\n",end,pool->active(),pool->resident(),completed,reuses);
                    if(pool->active() || !pool->resident() || reuses<110 || end>460) {app.exit(5);return;}
                    auto *restart=new VideoWeb(QUrl("about:blank"),{},true,true);
                    restart->onReady=[&,restart](ICoreWebView2_4*){
                        fprintf(stderr,"CHECK reopened after idle reused=%d\n",restart->reusedController);
                        restart->deleteLater();
                        QTimer::singleShot(50,&app,[&,pool]{app.exit(pool->active()?6:0);});
                    };
                });return;
            }
            auto *w=new VideoWeb(QUrl("about:blank"),{},true,true);
            w->onReady=[&,w](ICoreWebView2_4 *view){
                if(w->reusedController) ++reuses;
                QTimer::singleShot(50,w,[&,w]{
                    w->deleteLater();++completed;
                    if(completed%20==0) {
                        PROCESS_MEMORY_COUNTERS_EX mem{};DWORD handles=0;
                        GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&mem,sizeof(mem));
                        GetProcessHandleCount(GetCurrentProcess(),&handles);
                        fprintf(stderr,"CHECK %d privateKiB=%llu handles=%lu reused=%d\n",completed,mem.PrivateUsage/1024,handles,reuses);
                    }
                    QTimer::singleShot(120,&app,next);
                });
            };
        };
        QTimer::singleShot(0,&app,next);auto result=app.exec();return pool->resident()?11:result;
    }
    QVideoSink sink; QAudioOutput out;out.setMuted(true);
    QMediaPlayer v;v.setAudioOutput(&out);v.setVideoSink(&sink);
    BiliModule module(tmp.path()); BiliPlayer bili(&module); DouyinPlayer dy;
    QUrl link(app.arguments()[1]);
    bool isB=bili.accepts(link);
    if(!isB && !dy.accepts(link))return 8;
    QElapsedTimer elapsed;
    int round=0;bool waiting=false;
    auto start=[&]{
        ++round;waiting=true;elapsed.start();
        if(argc>2) link=QUrl(app.arguments().at(round));
        if(isB)bili.start(&v,link);else dy.start(&v,link);
    };
    auto ready=[&](QObject*){fprintf(stderr,"CHECK round %d ready=%lld\n",round,elapsed.elapsed());v.play();};
    auto fail=[&](QObject*,QString msg){fprintf(stderr,"CHECK failed %s\n",qPrintable(msg));app.exit(3);};
    QObject::connect(&bili,&BiliPlayer::ready,&app,ready);
    QObject::connect(&dy,&DouyinPlayer::ready,&app,ready);
    QObject::connect(&dy,&DouyinPlayer::failed,&app,fail);
    QObject::connect(&bili,&BiliPlayer::failed,&app,fail);
    QObject::connect(&v,&QMediaPlayer::errorOccurred,&app,[&]{fprintf(stderr,"CHECK decoder error\n");app.exit(4);});
    QObject::connect(&sink,&QVideoSink::videoFrameChanged,&app,[&](const QVideoFrame &f){
        if(!waiting||!f.isValid())return;
        waiting=false;
        fprintf(stderr,"CHECK round %d first=%lld %dx%d\n",round,elapsed.elapsed(),f.width(),f.height());
        v.pause();dy.release(&v);bili.release(&v);
        if(round==(argc>2?argc-1:2))app.quit();else QTimer::singleShot(500,&app,start);
    },Qt::QueuedConnection);
    QTimer::singleShot(0,&app,start);
    return app.exec();
}

