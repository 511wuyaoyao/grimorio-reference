#pragma once
#include <QDesktopServices>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrl>
#include <functional>
#ifdef Q_OS_WIN
#include <QPointer>
#include <QStandardPaths>
#include <QDir>
#include <QWidget>
#include <QTimer>
#include <QShowEvent>
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>
#include "../network/core/PlaybackEnvironment.h"
#include "../network/core/MediaChunk.h"
#include <QUrlQuery>

namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

class VideoWeb final : public QWidget {
    ComPtr<ICoreWebView2Controller> controller;
    QUrl url;
    bool pooled=false;
    bool matchesPage(const QUrl &source) const {
        if (source==url) return true;
        if (scriptResource!=":/bilibili/playback/official.js" ||
            source.adjusted(QUrl::RemoveQuery|QUrl::RemoveFragment)!=url.adjusted(QUrl::RemoveQuery|QUrl::RemoveFragment))
            return false;
        auto part=[](const QUrl &u){
            const auto values=QUrlQuery(u).allQueryItemValues("p");
            return values.isEmpty()?1:(values.size()==1?values.first().toInt():-1);
        };
        return part(source)==part(url);
    }
    inline static bool playbackStopping=false;
    QVector<std::function<void()>> detach;
    // Park at most one controller per origin. Reuse only after the old
    // document is gone. The parking window never owns playback callbacks.
    struct Parking : QWidget {
        ComPtr<ICoreWebView2Controller> spare;
        QTimer idle;
        bool clean=false;
        EventRegistrationToken finished{};
        ~Parking() override {drop();}
        Parking(){
            idle.setTimerType(Qt::PreciseTimer);
            idle.setSingleShot(true);
            connect(&idle,&QTimer::timeout,this,[this]{drop();});
            connect(qApp,&QCoreApplication::aboutToQuit,this,[this]{drop();deleteLater();});
        }
        void drop(){
            idle.stop();
            if(spare) {spare->Close();spare.Reset();}
            clean=false;
        }
        void park(ICoreWebView2Controller *ctrl){
            ComPtr<ICoreWebView2> view;
            if(spare || QCoreApplication::closingDown() ||
               FAILED(ctrl->get_CoreWebView2(&view)) ||
               FAILED(ctrl->put_ParentWindow(reinterpret_cast<HWND>(winId())))) {
                ctrl->Close();return;
            }
            spare=ctrl;
            view->Stop();
            ctrl->put_IsVisible(FALSE);
            auto done=Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [self=QPointer<Parking>(this)](ICoreWebView2 *w,ICoreWebView2NavigationCompletedEventArgs *args){
                    BOOL ok=FALSE; LPWSTR source=nullptr;
                    if(self && SUCCEEDED(args->get_IsSuccess(&ok)) && ok &&
                       SUCCEEDED(w->get_Source(&source)) && source && wcscmp(source,L"about:blank")==0)
                        self->clean=true;
                    CoTaskMemFree(source);return S_OK;
                });
            if(FAILED(view->add_NavigationCompleted(done.Get(),&finished)) ||
               FAILED(view->Navigate(L"about:blank"))) {drop();return;}
            idle.start(30000);
        }
        ComPtr<ICoreWebView2Controller> take(HWND hwnd){
            if(!clean || !spare) return {};
            ComPtr<ICoreWebView2> view;
            if(FAILED(spare->get_CoreWebView2(&view)) ||
               FAILED(view->remove_NavigationCompleted(finished)) ||
               FAILED(spare->put_ParentWindow(hwnd))) {drop();return {};}
            clean=false;idle.stop();
            return std::move(spare);
        }
    };
    Parking *parking() const {
        static QPointer<Parking> bili,dy,official;
        auto &slot = (!hiddenHost || url.host()=="www.bilibili.com") ? official : (url.host()=="api.bilibili.com" ? bili : dy);
        if(!slot)slot=new Parking;
        return slot;
    }
    bool hiddenHost=false;
    QWidget *toolbar=nullptr;
    void ajustar() {
        if (!controller) return;
        RECT bounds{};
        GetClientRect(reinterpret_cast<HWND>(winId()), &bounds);
        if (toolbar) {
            const int h=toolbar->sizeHint().height();
            toolbar->setGeometry(0,0,width(),h);
            bounds.top=qRound(h*devicePixelRatioF());
        }
        controller->put_Bounds(bounds);
    }
    void resizeEvent(QResizeEvent *) override { ajustar(); }
    void fallo() {
        setWindowTitle(QStringLiteral("网页播放器不可用，正在打开系统浏览器"));
        if (reply) {
            QTimer::singleShot(0, this, [this] {
                if (reply) reply({{"error", QStringLiteral("无法连接网页，请检查网络及 WebView2")}});
            });
            return;
        }
        if (!hiddenHost && (!canNavigate || canNavigate())) QDesktopServices::openUrl(url);
        close();
    }
public:

    // Reuse the visible official player, including while its controller starts.
    bool openOfficial(const QUrl &next) {
        if (hiddenHost || !pooled || !isVisible() || (canNavigate && !canNavigate())) return false;
        if (isMinimized()) showNormal();
        raise();
        activateWindow();
        url = next;
        if (!controller) return true;
        ComPtr<ICoreWebView2> web;
        if (FAILED(controller->get_CoreWebView2(&web))) return false;
        LPWSTR current=nullptr;
        const bool same=SUCCEEDED(web->get_Source(&current)) && current &&
            QUrl(QString::fromWCharArray(current)) == next;
        CoTaskMemFree(current);
        if (!same && FAILED(web->Navigate(next.toString(QUrl::FullyEncoded).toStdWString().c_str()))) return false;
        return true;
    }
    bool resting=false;

    bool setResting(bool rest) {
        ComPtr<ICoreWebView2> core;
        ComPtr<ICoreWebView2_3> view;
        ComPtr<ICoreWebView2_19> memory;
        if(!controller || FAILED(controller->get_CoreWebView2(&core)) || FAILED(core.As(&view)))
            return false;
        resting=rest;
        if(SUCCEEDED(core.As(&memory))) memory->put_MemoryUsageTargetLevel(rest ?
            COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
        if(!rest) {
            ajustar();
            const auto hr=view->Resume();
            controller->put_IsVisible(TRUE);
            return SUCCEEDED(hr);
        }
        controller->put_IsVisible(FALSE);
        auto done=Callback<ICoreWebView2TrySuspendCompletedHandler>(
            [self=QPointer<VideoWeb>(this)](HRESULT hr,BOOL ok) {
                if(self && !self->resting && ok) self->setResting(false);
                return S_OK;
            });
        return SUCCEEDED(view->TrySuspend(done.Get()));
    }
    bool reusedController=false;
    void setToolbar(QWidget *bar) { toolbar=bar; bar->show(); ajustar(); }
    std::function<void(ICoreWebView2_4*)> onReady;
    static QByteArray playbackScript(QFile &file) {
        auto source=file.readAll();
        if(source.contains("/*GRIM_AUDIO*/")) {
            QFile audio(":/core/webAudio.js");
            if(audio.open(QIODevice::ReadOnly)) source.replace("/*GRIM_AUDIO*/",audio.readAll());
        }
        return source;
    }
    void readPage(const QString &resource,std::function<void(QJsonArray)> done, QJsonObject args={}) {
        QFile script(resource);
        ComPtr<ICoreWebView2> web;
        if (!controller || FAILED(controller->get_CoreWebView2(&web)) || !script.open(QIODevice::ReadOnly)) {
            done({}); return;
        }
        QPointer<VideoWeb> guard(this);
        auto handler=Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [guard,done](HRESULT hr,LPCWSTR data) -> HRESULT {
                if (guard) {
                    const auto rows=SUCCEEDED(hr) && data ?
                        QJsonDocument::fromJson(QString::fromWCharArray(data).toUtf8()).array() : QJsonArray{};
                    QTimer::singleShot(0,guard,[done,rows]{done(rows);});
                }
                return S_OK;
            });
        auto source=playbackScript(script);
        if (!args.isEmpty()) source += "(" + QJsonDocument(args).toJson(QJsonDocument::Compact) + ")";
        if (FAILED(web->ExecuteScript(QString::fromUtf8(source).toStdWString().c_str(),handler.Get()))) done({});
    }
    void revoke(std::function<void()> remove) {if(pooled) detach.append(std::move(remove));}
    ~VideoWeb() override {
        if(!controller) return;
        if(!pooled || QCoreApplication::closingDown() || playbackStopping) {controller->Close();return;}
        if(resting) setResting(false);

        for(auto &remove:detach) remove();
        detach.clear();
        parking()->park(controller.Get());
    }
    std::function<void(QJsonObject)> reply;
    std::function<void(OnlineMedia::MediaChunk)> onChunk;
    std::function<bool()> canNavigate;
    std::function<void(int,QString)> onRestriction;
    QString scriptResource;
    QJsonObject initial;
    void post(const QJsonObject &message) {
        ComPtr<ICoreWebView2> web;
        const auto json = QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact));
        if (!controller || FAILED(controller->get_CoreWebView2(&web)) ||
            FAILED(web->PostWebMessageAsJson(json.toStdWString().c_str()))) fallo();
    }
    void run(const QJsonObject &plan) {
        QFile file(scriptResource);
        ComPtr<ICoreWebView2> web;
        if (!file.open(QIODevice::ReadOnly) || !controller || FAILED(controller->get_CoreWebView2(&web))) {
            fallo(); return;
        }
        const auto script = playbackScript(file) + "(" + QJsonDocument(plan).toJson(QJsonDocument::Compact) + ")";
        if (FAILED(web->ExecuteScript(QString::fromUtf8(script).toStdWString().c_str(), nullptr))) fallo();
    }
    explicit VideoWeb(const QUrl &u, std::function<void(QJsonObject)> cb = {}, bool background=false, bool playback=false) : url(u), reply(std::move(cb)) {
        pooled=playback;
        if(pooled) connect(qApp,&QCoreApplication::aboutToQuit,this,[]{playbackStopping=true;});
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle("Grimorio  |  " + u.host());
        resize(1100,720);
        hiddenHost=background || bool(reply);
        if (hiddenHost) winId(); else show();
        const auto profile = QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/WebPlayer").toStdWString();
        QPointer<VideoWeb> self(this);
        auto ready = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [self](HRESULT hr, ICoreWebView2Controller *ctrl) -> HRESULT {
                if (!self) { if(ctrl) ctrl->Close(); return S_OK; }
                if (FAILED(hr) || !ctrl) { self->fallo(); return S_OK; }
                self->controller = ctrl;
                self->ajustar();
                ComPtr<ICoreWebView2> web;
                ComPtr<ICoreWebView2_4> v4;
                if (FAILED(ctrl->get_CoreWebView2(&web)) || FAILED(web.As(&v4))) {
                    self->fallo(); return S_OK;
                }
                EventRegistrationToken token{};
                v4->add_WebResourceResponseReceived(Callback<ICoreWebView2WebResourceResponseReceivedEventHandler>(
                    [self](ICoreWebView2*, ICoreWebView2WebResourceResponseReceivedEventArgs *args) {
                        if (!self || !self->onRestriction) return S_OK;
                        ComPtr<ICoreWebView2WebResourceResponseView> response;
                        ComPtr<ICoreWebView2HttpResponseHeaders> headers;
                        int status=0;
                        if (FAILED(args->get_Response(&response)) || !response ||
                            FAILED(response->get_StatusCode(&status)) || status<400) return S_OK;
                        LPWSTR value=nullptr;
                        if (SUCCEEDED(response->get_Headers(&headers)) && headers)
                            headers->GetHeader(L"Retry-After",&value);
                        const QString retry=value?QString::fromWCharArray(value):QString();
                        CoTaskMemFree(value);
                        if (status==412 || status==429 || !retry.isEmpty())
                            self->onRestriction(status,retry);
                        return S_OK;
                    }).Get(),&token);
                self->revoke([v4,token]{v4->remove_WebResourceResponseReceived(token);});
                if (self->onReady) self->onReady(v4.Get());
                v4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
                    [](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs *a) {
                        a->put_Cancel(TRUE); return S_OK;
                    }).Get(),&token);
                self->revoke([v4,token]{v4->remove_DownloadStarting(token);});
                web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs *a) {
                        a->put_Handled(TRUE); return S_OK;
                    }).Get(),&token);
                self->revoke([web,token]{web->remove_NewWindowRequested(token);});
                web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
                    [self](ICoreWebView2 *w, ICoreWebView2SourceChangedEventArgs*) {
                        LPWSTR uri=nullptr;
                        if (self && SUCCEEDED(w->get_Source(&uri))) {
                            self->setWindowTitle("Grimorio  |  " + QUrl(QString::fromWCharArray(uri)).host());
                            CoTaskMemFree(uri);
                        }
                        return S_OK;
                    }).Get(),&token);
                self->revoke([web,token]{web->remove_SourceChanged(token);});
                web->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
                    [self](ICoreWebView2 *w, IUnknown*) {
                        LPWSTR title=nullptr, uri=nullptr;
                        if (self && SUCCEEDED(w->get_DocumentTitle(&title)) && SUCCEEDED(w->get_Source(&uri))) {
                            self->setWindowTitle("Grimorio  |  " + QUrl(QString::fromWCharArray(uri)).host()
                                                 + "  |  " + QString::fromWCharArray(title).left(140));
                        }
                        CoTaskMemFree(uri);
                        CoTaskMemFree(title);
                        return S_OK;
                    }).Get(), &token);
                self->revoke([web,token]{web->remove_DocumentTitleChanged(token);});
                web->add_ContainsFullScreenElementChanged(Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
                    [self](ICoreWebView2 *w, IUnknown*) {
                        BOOL full = FALSE;
                        if (self && !self->hiddenHost && SUCCEEDED(w->get_ContainsFullScreenElement(&full))) {
                            if (full) self->showFullScreen();
                            else self->showNormal();
                        }
                        return S_OK;
                    }).Get(), &token);
                self->revoke([web,token]{web->remove_ContainsFullScreenElementChanged(token);});
                if (self->reply) {
                    ctrl->put_IsVisible(TRUE);
                    web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                        [self](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs *a) {
                            LPWSTR source = nullptr, data = nullptr;
                            if (self && SUCCEEDED(a->get_Source(&source)) &&
                                self->matchesPage(QUrl(QString::fromWCharArray(source)))) {
                                OnlineMedia::MediaChunk chunk;
                                if(self->onChunk && OnlineMedia::MediaChunk::read(a,chunk)) {
                                    if(!chunk.id.isEmpty()) self->onChunk(std::move(chunk));
                                } else if(SUCCEEDED(a->get_WebMessageAsJson(&data))) {
                                    auto obj = QJsonDocument::fromJson(QString::fromWCharArray(data).toUtf8()).object();
                                    if (self->reply) self->reply(obj);
                                }
                            }
                            CoTaskMemFree(source);
                            CoTaskMemFree(data);
                            return S_OK;
                        }).Get(), &token);
                self->revoke([web,token]{web->remove_WebMessageReceived(token);});
                    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                        [self](ICoreWebView2 *w, ICoreWebView2NavigationCompletedEventArgs *a) {
                            BOOL success = FALSE;
                            LPWSTR source = nullptr;
                            a->get_IsSuccess(&success);
                            ComPtr<ICoreWebView2NavigationCompletedEventArgs2> http;
                            int status = 0;
                            if (SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&http)))) http->get_HttpStatusCode(&status);
                            if (self && self->reply && (status == 403 || status == 412 || status == 429)) {
                                self->reply({{"pause",true},{"code",status},{"error",QStringLiteral("B 站拒绝请求（HTTP %1），已暂停").arg(status)}});
                                return S_OK;
                            }
                            if (self && success && SUCCEEDED(w->get_Source(&source)) &&
                                self->matchesPage(QUrl(QString::fromWCharArray(source))))
                                self->run(self->initial);
                            else if (self) self->fallo();
                            CoTaskMemFree(source);
                            return S_OK;
                        }).Get(), &token);
                self->revoke([web,token]{web->remove_NavigationCompleted(token);});
                }
                ctrl->put_IsVisible(TRUE);
                if (self->canNavigate && !self->canNavigate()) { self->fallo(); return S_OK; }
                if (FAILED(web->Navigate(self->url.toString(QUrl::FullyEncoded).toStdWString().c_str()))) self->fallo();
                return S_OK;
            });
        auto envReady = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [self,ready](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT {
                if(self && self->pooled && SUCCEEDED(hr) && env){
                    auto reused=self->parking()->take(reinterpret_cast<HWND>(self->winId()));
                    if(reused) {self->reusedController=true;return ready->Invoke(S_OK,reused.Get());}
                }
                if (self && (FAILED(hr) || !env || FAILED(env->CreateCoreWebView2Controller(
                        reinterpret_cast<HWND>(self->winId()), ready.Get())))) self->fallo();
                return S_OK;
            });
        if (playback) OnlineMedia::PlaybackEnvironment::shared()->acquire(this,profile,envReady.Get());
        else if (FAILED(CreateCoreWebView2EnvironmentWithOptions(nullptr,profile.c_str(),nullptr,envReady.Get())))
            fallo();
    }
};
}
#endif
