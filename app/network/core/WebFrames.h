#pragma once
#include <wrl.h>
#include <WebView2.h>
#include <QVideoFrame>
#include <QJsonObject>
#include <atomic>
#include <cstring>
#include "WebAudioSink.h"
#include <QTimer>
#include <QIODevice>
#include <memory>

// One writable staging buffer. Qt owns the presented frame; only acknowledge
// a copy after validating the shape and copying all planes out of the WebView.
struct WebFrames {
    Microsoft::WRL::ComPtr<ICoreWebView2_4> view;
    Microsoft::WRL::ComPtr<ICoreWebView2SharedBuffer> buffer;
    static constexpr int capacity=4096*2160*3/2;
    // PCM occupies a bounded ring after the video planes. Only the WASAPI
    // sink renders it, so Windows sees the same application as local media.
    static constexpr int block=1024*2*sizeof(qint16), slotsCount=8;
    std::unique_ptr<WebAudioSink> audio;
    bool output=false;
    bool muted=true, routed=false;
    static constexpr int tagsOffset=capacity+block*slotsCount;
    qint64 lastSeq=-1;
    void muteBrowser(bool value) {
        Microsoft::WRL::ComPtr<ICoreWebView2_8> browser;
        if(view && SUCCEEDED(view.As(&browser))) browser->put_IsMuted(value);
    }
    QByteArray queued;
    QTimer retry;
    bool priming=true;
    QTimer recover;
    void resetOutput() {
        retry.stop();
        queued.clear();
        priming=true;
        output=false;
        if(audio) audio->stop();
        audio.reset();
        prepareAudio();
        if(!output) recover.start(1000);
    }
    void drain() {
        if(!output || queued.isEmpty()) return;
        if(recover.isActive() || (priming && queued.size()<3*block)) return;
        priming=false;
        const int written=audio->write(queued.constData(),int(queued.size()));
        if(written<0){recover.start(200);return;}
        if(written>0) queued.remove(0,written);
        if(!queued.isEmpty()) retry.start(5);
    }
    void prepareAudio() {
        audio=std::make_unique<WebAudioSink>();
        output=audio->open();
        if(output) audio->setVolume(muted ? 0 : 1);
        else audio.reset();
    }
    bool acceptAudio(const QJsonObject &msg) {
        if(!msg.contains("pcm")) return false;
        const int slot=msg["pcm"].toInt(-1);
        BYTE *src=nullptr;
        if(!output || !buffer || slot<0 || slot>=slotsCount ||
           FAILED(buffer->get_Buffer(&src)) || !src) return true;
        const auto seq=msg["seq"].toInteger(-1);
        if(seq<0 || seq%slotsCount!=slot || seq<=lastSeq) return true;
        if(seq>=0xffffffffLL) return true;
        const auto *tag=reinterpret_cast<const volatile quint32*>(src+tagsOffset)+slot;
        if(*tag!=quint32(seq+1)) return true;
        std::atomic_thread_fence(std::memory_order_acquire);
        QByteArray pcm(reinterpret_cast<const char*>(src+capacity+slot*block),block);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if(*tag!=quint32(seq+1)) return true;
        lastSeq=seq;
        if(!routed) {
            routed=true;
            muteBrowser(true);
        }
        if(!muted) {
            if(queued.size()>block*6) queued.remove(0,block);
            if(!audio->started) priming=true;
            queued.append(pcm);
            drain();
        }
        return true;
    }
    bool start(const QString &id) {
        Microsoft::WRL::ComPtr<ICoreWebView2Environment> env;
        Microsoft::WRL::ComPtr<ICoreWebView2Environment12> shared;
        Microsoft::WRL::ComPtr<ICoreWebView2_17> host;
        retry.setSingleShot(true);
        retry.setTimerType(Qt::PreciseTimer);
        recover.setSingleShot(true);
        QObject::connect(&retry,&QTimer::timeout,&retry,[this]{drain();});
        QObject::connect(&recover,&QTimer::timeout,&recover,[this]{resetOutput();});
        prepareAudio();
        const auto json=QStringLiteral("{\"dyFrames\":\"%1\",\"pcmOffset\":%2}").arg(id).arg(output?capacity:0).toStdWString();
        return view && SUCCEEDED(view.As(&host)) && SUCCEEDED(view->get_Environment(&env))
            && SUCCEEDED(env.As(&shared)) && SUCCEEDED(shared->CreateSharedBuffer(tagsOffset+slotsCount*sizeof(quint32),&buffer))
            && SUCCEEDED(host->PostSharedBufferToScript(buffer.Get(),COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_WRITE,json.c_str()));
    }
    void mute(bool value) {
        muted=value;
        if(value) { queued.clear(); priming=true; }
        if(audio) audio->setVolume(value ? 0 : 1);
        muteBrowser(routed || value);
    }
    QVideoFrame copy(const QJsonObject &o) {
        const int w=o["w"].toInt(),h=o["h"].toInt();
        const auto format=o["format"].toString();
        BYTE *src=nullptr;
        if(!buffer || w<2 || h<2 || w>4096 || h>4096 || (w&1) || (h&1)
           || w*h>capacity*2/3 || (format!="NV12" && format!="I420")
           || FAILED(buffer->get_Buffer(&src)) || !src) return {};
        const bool nv=format=="NV12";
        QVideoFrameFormat layout(QSize(w,h),nv?QVideoFrameFormat::Format_NV12:QVideoFrameFormat::Format_YUV420P);
        layout.setColorSpace(o["hd"].toBool()?QVideoFrameFormat::ColorSpace_BT709:QVideoFrameFormat::ColorSpace_BT601);
        layout.setColorRange(o["full"].toBool()?QVideoFrameFormat::ColorRange_Full:QVideoFrameFormat::ColorRange_Video);
        QVideoFrame frame(layout);
        if(!frame.map(QVideoFrame::WriteOnly)) return {};
        for(int i=0;i<(nv?2:3);++i) {
            const int cols=i && !nv?w/2:w, rows=i?h/2:h;
            auto *dst=frame.bits(i);
            for(int y=0;y<rows;++y) {
                std::memcpy(dst+y*frame.bytesPerLine(i),src,cols);
                src+=cols;
            }
        }
        frame.unmap();
        frame.setStartTime(qint64(o["ms"].toInt())*1000);
        return frame;
    }
};

