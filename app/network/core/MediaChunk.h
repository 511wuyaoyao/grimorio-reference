#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <WebView2.h>

namespace OnlineMedia {
// Text messages avoid serializing megabytes of Base64 to JSON. Decode in
// place in a single Latin-1 buffer. Caller verifies the page and request ID.
struct MediaChunk {
    QString id;
    qint64 size=0;
    QByteArray bytes;
    static MediaChunk parse(QStringView data) {
        if(!data.startsWith(u"GRM1:") || data.size()>2800000) return {};
        const auto a=data.indexOf(u':',5);
        if(a<6 || a>45) return {};
        const auto b=data.indexOf(u':',a+1);
        if(b<=a+1 || b>a+17) return {};
        const auto size=data.sliced(a+1,b-a-1).toLongLong();
        if(size<=0) return {};
        auto decoded=QByteArray::fromBase64Encoding(data.sliced(b+1).toLatin1(),
                                                   QByteArray::AbortOnBase64DecodingErrors);
        if(!decoded || decoded.decoded.isEmpty() || decoded.decoded.size()>2097152) return {};
        return {data.sliced(5,a-5).toString(),size,std::move(decoded.decoded)};
    }
    static bool read(ICoreWebView2WebMessageReceivedEventArgs *args, MediaChunk &result) {
        LPWSTR value=nullptr;
        if(FAILED(args->TryGetWebMessageAsString(&value)) || !value) return false;
        result=parse(QStringView(value));
        CoTaskMemFree(value);
        return true;
    }
};
}
