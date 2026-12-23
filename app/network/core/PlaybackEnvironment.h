#pragma once
#include <QCoreApplication>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <utility>
#include <string>
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

namespace OnlineMedia {
// One GUI-thread environment for the fixed WebPlayer profile. Controllers are separately
// parked on blank pages after removing all playback handlers. No profile or account data is copied.
class PlaybackEnvironment final : public QObject {
    using Handler=ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Waiter { QPointer<QObject> owner; Ptr<Handler> callback; };
    QVector<Waiter> pending;
    Ptr<ICoreWebView2Environment> env;
    bool creating=false,closing=false;
    int users=0;
    void finish(HRESULT result,ICoreWebView2Environment *value) {
        creating=false;
        if(closing) return;
        if(SUCCEEDED(result) && value && users) env=value;
        auto callbacks=std::exchange(pending,{});
        for(auto &w:callbacks)
            if(w.owner && !closing) w.callback->Invoke(result,value);
    }
public:
    explicit PlaybackEnvironment(QObject *parent):QObject(parent) {
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,this,[this]{
            closing=true; pending.clear(); env.Reset();
        });
    }
    static PlaybackEnvironment *shared() {
        static QPointer<PlaybackEnvironment> pool;
        if(!pool) pool=new PlaybackEnvironment(QCoreApplication::instance());
        return pool;
    }
    bool resident() const {return bool(env);}
    int active() const {return users;}
    void acquire(QObject *owner,const std::wstring &profile,Handler *handler) {
        if(closing || users>=4) {handler->Invoke(E_ABORT,nullptr);return;}

        ++users;
        connect(owner,&QObject::destroyed,this,[this,owner]{
            pending.removeIf([owner](const Waiter &w){return !w.owner || w.owner==owner;});
            --users;
        });
        if(env) {
            Ptr<Handler> ready(handler);
            QTimer::singleShot(0,owner,[self=QPointer<PlaybackEnvironment>(this),ready]{
                if(self && !self->closing) ready->Invoke(S_OK,self->env.Get());
            });
            return;
        }
        pending.append(Waiter{owner,Ptr<Handler>(handler)});
        if(creating) return;
        creating=true;
        auto cb=Microsoft::WRL::Callback<Handler>(
            [self=QPointer<PlaybackEnvironment>(this)](HRESULT hr,ICoreWebView2Environment *value){
                if(self) self->finish(hr,value);
                return S_OK;
            });
        auto hr=CreateCoreWebView2EnvironmentWithOptions(nullptr,profile.c_str(),nullptr,cb.Get());
        if(FAILED(hr)) finish(hr,nullptr);
    }
};
}
