#pragma once
#include <QIODevice>
#include <QUrl>
#include <QCache>
#include <QSemaphore>
#include <QThread>
#include <atomic>
#include <memory>
#include <cstring>

namespace OnlineMedia {
inline constexpr qint64 headSize=256*1024;
inline bool validHead(qint64 total,const QByteArray &bytes) {
    return total>0 && bytes.size()==qMin(total,headSize);
}
// Qt demuxes on its worker thread. Only the WebView runs on the UI thread.
// Never block the UI while waiting for it, including during cancellation.
template<typename Provider>
class RangeDevice final : public QIODevice {
    static constexpr qint64 block = 2 * 1024 * 1024;
    QCache<qint64, QByteArray> cache;
    Provider *module;
    const QUrl url;
    const qint64 length;
    const QByteArray head;
    std::atomic_bool cancelled{false};
    struct Request {
        QSemaphore done;
        QByteArray bytes;
    };
    const bool prefetch;
    std::shared_ptr<Request> ahead;
    qint64 aheadOffset=-1;
    std::shared_ptr<Request> beginRead(qint64 offset) {
        const auto end = offset + qMin(block,length-offset) - 1;
        auto request = std::make_shared<Request>();
        QMetaObject::invokeMethod(
            this,
            [this, request, offset, end] {
                if (cancelled)
                    return;
                module->range(url, offset, end,
                              [request, expected = length, count=end-offset+1](qint64 total, QByteArray data) {
                                  if (expected == total && data.size()==count)
                                      request->bytes = std::move(data);
                                  request->done.release();
                              });
            },
            Qt::QueuedConnection);
        return request;
    }
    QByteArray load(qint64 offset) {
        if (QThread::currentThread()==thread()) return {};
        auto request = ahead && aheadOffset==offset ? std::move(ahead) : beginRead(offset);
        for (int i = 0; i < 400 && !cancelled; i++) {
            if (request->done.tryAcquire(1, 50))
                return std::move(request->bytes);
        }
        return {};
    }

  public:
    RangeDevice(Provider *owner, QUrl u, qint64 size, QObject *parent, int mb, QByteArray first, bool lookAhead=false)
        : QIODevice(parent), cache(mb * 1024 * 1024 - int(first.size())), module(owner),
          url(std::move(u)), length(size), head(std::move(first)), prefetch(lookAhead) {
        Q_ASSERT(validHead(length,head));
        open(ReadOnly | Unbuffered);
    }
    void cancel() { cancelled = true; }
    ~RangeDevice() override { cancel(); }
    qint64 size() const override { return length; }
    bool atEnd() const override { return cancelled || pos()>=length; }
    bool seek(qint64 p) override { return !cancelled && p >= 0 && p <= length && QIODevice::seek(p); }

  protected:
    qint64 writeData(const char *, qint64) override { return -1; }
    qint64 readData(char *dst, qint64 count) override {
        if (cancelled)
            return -1;
        if (pos() >= length || count <= 0)
            return 0;
        if(pos()<head.size()) {
            const auto n=qMin<qint64>(count,head.size()-pos());
            std::memcpy(dst,head.constData()+pos(),size_t(n));
            return n;
        }
        const auto offset = head.size() + (pos()-head.size()) / block * block;
        auto *bytes = cache.object(offset);
        if (!bytes) {
            QByteArray data = load(offset);
            if (cancelled)
                return -1;
            if (data.isEmpty())
                return -1;
            bytes = new QByteArray(std::move(data));
            cache.insert(offset, bytes, bytes->size());
        }
        const auto start = pos() - offset;
        const auto n = qMin<qint64>(count, bytes->size() - start);
        if (n <= 0)
            return -1;
        std::memcpy(dst, bytes->constData() + start, size_t(n));
        const auto next=offset+block;
        if (prefetch && start+n>=block/2 && next<length && !cache.contains(next) &&
            (!ahead || (next!=aheadOffset && ahead->done.available()))) {
            aheadOffset=next;
            ahead=beginRead(next);
        }
        return n;
    }
};
}

