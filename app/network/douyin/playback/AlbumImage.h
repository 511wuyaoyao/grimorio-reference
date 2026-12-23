#pragma once
#include <QBuffer>
#include <QMovie>
#include <QVideoFrame>
#include <QVideoSink>
#include <QPointer>
#include <QTimer>
#include <QImageReader>

// Public libwebp demux ABI bundled in grimorio_puente (libwebp-sys 0.9.6).
extern "C" {
struct WebPData { const unsigned char *bytes; size_t size; };
struct WebPAnimDecoder;
struct WebPAnimDecoderOptions;
int WebPGetInfo(const unsigned char*,size_t,int*,int*);
WebPAnimDecoder *WebPAnimDecoderNewInternal(const WebPData*,const WebPAnimDecoderOptions*,int);
int WebPAnimDecoderGetNext(WebPAnimDecoder*,unsigned char**,int*);
int WebPAnimDecoderHasMoreFrames(const WebPAnimDecoder*);
void WebPAnimDecoderReset(WebPAnimDecoder*);
void WebPAnimDecoderDelete(WebPAnimDecoder*);
}
class AlbumImage final : public QObject {
    QPointer<QVideoSink> sink;
    QBuffer buffer;
    QMovie movie;
    QTimer timer;
    WebPAnimDecoder *decoder=nullptr;
    int width=0,height=0,stamp=0;
    bool animated=false;
    void show(const QImage &img) {
        if(sink && !img.isNull()) sink->setVideoFrame(QVideoFrame(img));
    }
    bool advance() {
        if(!WebPAnimDecoderHasMoreFrames(decoder)) {WebPAnimDecoderReset(decoder);stamp=0;}
        unsigned char *pixels=nullptr;
        int end=0;
        if(!WebPAnimDecoderGetNext(decoder,&pixels,&end)) return false;
        if(WebPAnimDecoderHasMoreFrames(decoder)) animated=true;
        const auto image=QImage(pixels,width,height,QImage::Format_RGBA8888).copy();
        if(animated) timer.start(qBound(15,end-stamp,60000));
        stamp=end;
        show(image);
        return !image.isNull();
    }
public:
    AlbumImage(QVideoSink *target,QObject *owner):QObject(owner),sink(target) {
        timer.setSingleShot(true);
        connect(&timer,&QTimer::timeout,this,[this]{advance();});
    }
    ~AlbumImage() override {if(decoder) WebPAnimDecoderDelete(decoder);}
    bool load(const QByteArray &bytes) {
        if(!sink || bytes.isEmpty()) return false;
        buffer.setData(bytes);
        buffer.open(QIODevice::ReadOnly);
        const WebPData data{reinterpret_cast<const unsigned char*>(buffer.data().constData()),size_t(bytes.size())};
        if(WebPGetInfo(data.bytes,data.size,&width,&height)) {
            if(width<=0 || height<=0 || qint64(width)*height>32000000) return false;
            decoder=WebPAnimDecoderNewInternal(&data,nullptr,0x0107);
            return decoder && advance();
        }
        QImageReader reader(&buffer);
        const auto size=reader.size();
        if(!size.isValid() || qint64(size.width())*size.height()>32000000) return false;
        if(reader.supportsAnimation()) {
            buffer.seek(0);
            movie.setDevice(&buffer);
            connect(&movie,&QMovie::frameChanged,this,[this]{show(movie.currentImage());});
            movie.start();
            return movie.isValid();
        }
        const auto img=reader.read();
        show(img);
        return !img.isNull();
    }
    void pause(bool paused) {
        if(animated) {if(paused) timer.stop();else timer.start();}
        else if(movie.state()!=QMovie::NotRunning) movie.setPaused(paused);
    }
};
