#pragma once
#include <wrl.h>
#include <WebView2.h>
#include <QVideoFrame>
#include <QJsonObject>
#include <cstring>

// One writable staging buffer. Qt owns the presented frame; only acknowledge
// a copy after validating the shape and copying all planes out of the WebView.
struct WebFrames {
    Microsoft::WRL::ComPtr<ICoreWebView2_4> view;
    Microsoft::WRL::ComPtr<ICoreWebView2SharedBuffer> buffer;
    static constexpr int capacity=4096*2160*3/2;
    bool start(const QString &id) {
        Microsoft::WRL::ComPtr<ICoreWebView2Environment> env;
        Microsoft::WRL::ComPtr<ICoreWebView2Environment12> shared;
        Microsoft::WRL::ComPtr<ICoreWebView2_17> host;
        const auto json=QStringLiteral("{\"dyFrames\":\"%1\"}").arg(id).toStdWString();
        return view && SUCCEEDED(view.As(&host)) && SUCCEEDED(view->get_Environment(&env))
            && SUCCEEDED(env.As(&shared)) && SUCCEEDED(shared->CreateSharedBuffer(capacity,&buffer))
            && SUCCEEDED(host->PostSharedBufferToScript(buffer.Get(),COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_WRITE,json.c_str()));
    }
    void mute(bool value) {
        Microsoft::WRL::ComPtr<ICoreWebView2_8> audio;
        if(view && SUCCEEDED(view.As(&audio))) audio->put_IsMuted(value);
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

