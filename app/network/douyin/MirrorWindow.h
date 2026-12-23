#pragma once
#include "PageData.h"
#include "MovePlan.h"
#include "Reader.h"
#include <QDateTime>
#include <QMessageBox>
#include <QListWidget>
#include <QPushButton>
#include <QFile>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QJsonDocument>

namespace {
class DouyinMirror final : public QObject {
    friend struct MirrorTest;
    VideoWeb *page;
    QLabel *label;
    QPushButton *choose,*retry;
    QString directoryIssue;
    Douyin::Reader reader;
    bool directDirectory=false, loginRetried=false, pageOnly=false;
    void usePage(QString why) {
        reader.reset();
        pageOnly=true;
        if(!started) {
            // Preserve partial rows for selection, but never reconcile deletions
            // from a mixture of a partial direct result and rendered page data.
            if(!order.isEmpty()) continuousDirectory=false;
            retry->setEnabled(true);
            directoryIssue=why;
            directDirectory=false;
            setPhase("favorites");
        } else {
            // Restart the current folder from the first web page. Never mix two page sequences.
            works={};
            setPhase(returning?"return":"favorites");
        }
        say(QStringLiteral("抖音 · %1，正在从网页读取").arg(why));
        if(!started && !background) inspectDirectory();
    }
    void acceptRead(const QJsonObject &reply) {
        if(ended || waiting || selecting || phase!="read") return;
        QString reason;
        QJsonObject data;
        const auto result=reader.parse(reply,data,reason);
        if(result==Douyin::Reader::Ignore) return;
        if(result==Douyin::Reader::Stop) {
            if(!background && reply["status"].toInt()==401 && !started) {
                setPhase("login");
                say(loginRetried ? reason : QStringLiteral("正在等待登录，检测到个人收藏后将自动读取"));
                return;
            }
            finish(QStringLiteral("抖音 · ")+reason);return;
        }
        if(result==Douyin::Reader::Fallback) {usePage(reason);return;}
        const auto id=reader.id, cursor=reader.cursor;
        if(id.isEmpty()) directDirectory=true;
        receive(id,cursor,data);
        if(ended || waiting || selecting || (started && id.isEmpty())) return;
        if(phase=="folders" || phase=="more") {
            const auto next=id.isEmpty()?nextCursor:works.cursor;
            if(reader.canContinue(next)) setPhase("read");
            else if(id.isEmpty()) {
                continuousDirectory=false;
                if(order.isEmpty()) usePage(QStringLiteral("未识别到收藏夹"));
                else selectFolders();
            } else {
                works.continuous=false;
                saveWorks();
            }
        } else if(phase=="read") usePage(QStringLiteral("列表格式未识别"));
    }
    void readTick() {
        if(!reader.ticket.isEmpty()) {
            if(ticks>10) usePage(QStringLiteral("等待网页响应超时"));
            return;
        }
        const auto args=reader.start(started?targets.first():QString(),started?works.cursor:nextCursor);
        const auto ticket=reader.ticket;
        page->readPage(":/douyin/read.js",[this,ticket](QJsonArray result){
            if(ended || phase!="read" || ticket!=reader.ticket) return;
            const auto step=result.isEmpty()?QString():result.first().toString();
            if(step=="started") {ticks=0;return;}
            reader.ticket.clear();
            if(step=="restricted") {finish(QStringLiteral("抖音 · 请在网页完成验证后再同步"));return;}
            if(step=="unsupported") {usePage(QStringLiteral("当前网页无法直接读取"));return;}
            if(step=="login") say(QStringLiteral("抖音 · 等待登录，完成后自动读取"));
            if(ticks>=(background?10:120)) {
                if(background) finish(QStringLiteral("抖音 · 请打开同步窗口检查登录"));
                else usePage(QStringLiteral("个人主页尚未就绪"));
            }
        },args);
    }

    bool probing=false;
    void inspectDirectory() {
        if(probing || started || ended || selecting || waiting || !order.isEmpty()) return;
        probing=true;
        page->readPage(":/douyin/navigate.js",[this](QJsonArray items){
            probing=false;
            if(ended || started || selecting || waiting || !order.isEmpty() || items.isEmpty()) return;
            if(items.first().toString()=="stop") {finish(QStringLiteral("网页要求验证或限制访问，已停止同步"));return;}
            if(items.first().toString()!="scan" || items.size()<2) return;
            if(background || !pending().isEmpty()) return;
            items.removeFirst();
            continuousDirectory=false;
            for(const auto &item:items) {
                const auto f=Douyin::folder(item.toObject());
                if(f.id.isEmpty() || folders.contains(f.id)) continue;
                folders.insert(f.id,f);
                order<<f.id;
            }
            if(!order.isEmpty()) {
                say(QStringLiteral("从网页识别到 %1 个收藏夹，未显示的目录保持原状").arg(order.size()));
                selectFolders();
            }
        },{{"action","scan"}});
    }
    QTimer timer;
    QMap<QString,Douyin::Folder> folders;
    QStringList order, targets;
    QSet<QString> hidden;
    QString root;
    Douyin::MovePlan move;
    bool marking=false, scriptPending=false;
    QJsonObject pending() const {
        QFile file(root+"/douyin.json");
        if(!file.open(QIODevice::ReadOnly)) return {};
        return QJsonDocument::fromJson(file.readAll()).object()["pending"].toObject();
    }
    void beginMove(QJsonObject queue) {
        if(!directoryDone || !continuousDirectory || !move.load(queue,folders)) {
            finish(QStringLiteral("抖音 · 移动的目录不完整、重名或已变化，已保留待办"));
            return;
        }
        started=true;
        retry->setEnabled(false);
        choose->setEnabled(false);
        targets={move.to,move.from};
        advance();
    }
    void verifyMove() {
        move.step.clear();
        move.observed.clear();
        move.verifying=true;
        targets={move.to,move.from};
        returning=true;
        advance();
    }
    void moveStep() {
        if(scriptPending) return;
        scriptPending=true;
        page->readPage(":/douyin/move.js",[this](QJsonArray result){
            scriptPending=false;
            if(ended || waiting || phase!="move" || result.isEmpty()) return;
            const auto next=result.first().toString();
            if(next=="stop") { finish(QStringLiteral("抖音 · 无法唯一确认作品或目标，移动待核对")); return; }
            if(next=="verify") {verifyMove(); return;}
            move.step=next;
            ticks=0;
        },move.arguments(folders));
    }
    Douyin::Works works;
    // Douyin sends first pages while the folder picker is still open.
    // Keep only parsed link cards for this window. A write must re-read both ends.
    QMap<QString,Douyin::Works> firstPages;
    bool seeded=false;
    QJsonObject scans;
    int skipped=0, incremental=0;
    // Only background reads may stop at a known first page. Never infer removals.
    bool checkHead(const Douyin::Folder &f) {
        if(!refresh.isEmpty() || !background || move.active() || !works.continuous || works.head.isEmpty() ||
           f.count<works.cards.size() || works.head.size()!=works.cards.size()) return false;
        const auto scan=scans.value(f.id).toObject();
        if(onCovers && !scan["covers_v1"].toBool()) return false;
        const auto age=QDateTime::currentSecsSinceEpoch()-scan["audit"].toInteger();
        const int oldCount=scan["count"].toInt(-1);
        const auto old=scan["head"].toVariant().toStringList();
        if(age<0 || age>=86400 || old.isEmpty() || oldCount<old.size()) return false;
        const int added=f.count-oldCount;
        if(added==0 && works.head==old) {
            if(onCovers) onCovers(works.covers);
            ++skipped;
            ++done;
            targets.removeFirst();
            reader.reset();
            // Defer so the current WebView callback cannot process the next folder.
            waiting=true;
            QTimer::singleShot(0,this,[this]{if(!ended) committed(true,{});});
            return true;
        }
        if(works.last || added<=0 || added>works.head.size()-2) return false;
        const auto overlap=works.head.mid(added);
        if(old.mid(0,overlap.size())!=overlap) return false;
        for(int i=0;i<added;++i) if(old.contains(works.head[i])) return false;
        ++incremental;
        saveWorks(true);
        return true;
    }
    void webPage(const QString &id,const QString &cursor,const QJsonObject &data) {
        if(ended || phase=="read") return;
        if(!id.isEmpty() && !move.active() && folders.contains(id) &&
           (selecting || waiting || targets.isEmpty() || targets.first()!=id)) {
            if(cursor!="0" || data["status_code"].toInt(-1)!=0 || firstPages.size()>=1000) return;
            Douyin::Works parsed;
            if(parsed.add(cursor,data) && parsed.continuous && parsed.cards.size()<=200 &&
               (!parsed.cards.isEmpty() || folders[id].count==0) &&
               parsed.cards.size()>=firstPages.value(id).cards.size()) firstPages[id]=parsed;
            return;
        }
        if(!id.isEmpty() && !targets.isEmpty() && targets.first()==id && cursor=="0" && seeded) {
            if(data["status_code"].toInt(-1)==0 && data["aweme_list"].toArray().size()<=works.cards.size()) return;
            works={};
            seeded=false;
        }
        receive(id,cursor,data);
    }
    QString phase="read",last;
    int ticks=0,done=0,partial=0,directoryAttempts=0;
    bool selecting=false,started=false,waiting=false,ended=false,returning=false;
    bool background=false,directoryDone=false,continuousDirectory=true;
    QString nextCursor="0";
    QSet<QString> known;
    void say(QString text) { label->setText(text); status(text); }
    void setPhase(QString action) { phase=action; ticks=0; if(action=="directory") directoryAttempts=0; }
    void finish(QString text) {
        if(ended) return;
        ended=true;
        firstPages.clear();
        retry->setEnabled(false);
        timer.stop();
        choose->setEnabled(false);
        say(text);
        stopped();
    }
    void advance() {
        if(targets.isEmpty()) {
            if(!refresh.isEmpty()) {
                finish((partial ? QStringLiteral("抖音 · 未完整核对「%1」") : QStringLiteral("抖音 · 已更新「%1」")).arg(folders[refresh].title));
                return;
            }
            finish(QStringLiteral("抖音 · 已处理 %1 个收藏夹 · 首页未变 %2 · 增量更新 %3 · 未完整核对 %4")
                   .arg(done).arg(skipped).arg(incremental).arg(partial));
            return;
        }
        // Reorder only between folders, never interrupt paging or a write verification.
        if (!move.active() && focused) {
            const int pos=targets.indexOf(focused());
            if (pos>0) targets.move(pos,0);
        }
        if (reading) reading(targets.first());
        works={};
        seeded=false;
        const auto &f=folders[targets.first()];
        if(pageOnly && !move.active() && firstPages.contains(f.id)) {
            works=firstPages.take(f.id);
            seeded=true;
            if(checkHead(f)) return;
            if(works.complete(f.count)) {saveWorks();return;}
            if(works.last) works.last=false;
        }
        if(move.active()) say((move.verifying?QStringLiteral("抖音 · 回读核对 · "):QStringLiteral("抖音 · 移动前核对 · "))+f.title);
        else say(QStringLiteral("抖音 · 第 %1/%2 个 · %3").arg(done+1).arg(done+targets.size()).arg(f.title));
        reader.reset();
        // A move still needs a visible source folder and a fresh post-write directory.
        if(move.active() || pageOnly) setPhase(returning?"return":directDirectory?"favorites":"open");
        else setPhase("read");
    }
    void submit(QJsonArray batch,bool directory=false) {
        waiting=true;
        if(!commit({{"cmd","douyin_sync"},{"folders",batch},{"directory_complete",directory && directoryDone && continuousDirectory}})) finish(QStringLiteral("素材库未就绪，已停止同步"));
    }
    void saveWorks(bool delta=false) {
        const auto &f=folders[targets.first()];
        if(move.active()) {
            const auto decision=move.observe(f,works);
            targets.removeFirst();
            returning=true;
            if(decision==Douyin::MovePlan::Wait) {advance();return;}
            if(decision==Douyin::MovePlan::Conflict && move.issued && !move.verifying &&
               move.observed.size()==2 && move.observed.value(move.from) && !move.observed.value(move.to) &&
               pending()[move.code].toObject()["next"].isString()) {
                marking=false;
                waiting=true;
                if(!commit({{"cmd","douyin_replan"},{"code",move.code},{"from",move.from},{"to",move.to}}))
                    finish(QStringLiteral("暂时无法更新移动队列"));
                return;
            }
            if(!background && decision==Douyin::MovePlan::Conflict && move.issued && !move.verifying &&
               move.observed.size()==2 && move.observed.value(move.from) && !move.observed.value(move.to)) {
                waiting=true;
                const auto answer=QMessageBox::question(page,QStringLiteral("抖音移动尚未生效"),
                    QStringLiteral("两端核对显示作品 %1 仍在「%2」。重新移动到「%3」？")
                        .arg(move.code,folders[move.from].title,folders[move.to].title),
                    QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
                if(answer==QMessageBox::Yes) {
                    marking=true;
                    auto command=move.command(false);
                    command["retry"]=true;
                    if(!commit(command)) finish(QStringLiteral("暂时无法提交移动"));
                    return;
                }
            }
            if(decision==Douyin::MovePlan::Conflict) {
                finish(QStringLiteral("抖音 · 两端数据不完整或上次移动未确认，已保留待办")); return;
            }
            marking=decision==Douyin::MovePlan::Issue;
            waiting=true;
            if(!commit(move.command(!marking))) finish(QStringLiteral("移动队列暂不可用"));
            return;
        }
        if(onCovers) onCovers(works.covers);
        const bool full=!delta && works.complete(f.count);
        if(!delta && !full) ++partial;
        auto record=f.record();
        record["complete"]=full;
        record["head"]=QJsonArray::fromStringList(works.head);
        record["scanned"]=works.last && works.continuous;
        record["delta"]=delta;
        QJsonArray cards;
        for(const auto &card:works.cards) cards.append(card);
        record["cards"]=cards;
        targets.removeFirst();
        ++done;
        returning=true;
        submit({record});
    }
    void selectFolders() {
        if(ended || started || selecting || order.isEmpty()) return;
        reader.reset();
        if(!refresh.isEmpty()) {
            if(!known.contains(refresh) || hidden.contains(refresh) || !folders.contains(refresh) ||
               !directoryDone || !continuousDirectory) {
                finish(QStringLiteral("抖音 · 未能核对目标收藏夹，请检查目录"));return;
            }
            started=true;
            targets={refresh};
            advance();
            return;
        }
        const auto queue=pending();
        if(!queue.isEmpty()) {beginMove(queue);return;}
        if(background) {
            if(!directoryDone || !continuousDirectory) {
                finish(QStringLiteral("抖音 · 目录未完整加载，请打开同步窗口检查"));return;
            }
            started=true;
            QJsonArray batch;
            for(const auto &id:order) {
                const bool skip=hidden.contains(id) || !known.contains(id);
                if(!skip) targets<<id;
                batch.append(folders[id].record(skip));
            }
            submit(batch,true);
            return;
        }
        retry->setEnabled(false);
        selecting=true;
        choose->setEnabled(false);
        auto *dialog=new QDialog(page);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(QStringLiteral("抖音收藏夹 · 选择同步范围"));
        dialog->resize(520,560);
        auto *layout=new QVBoxLayout(dialog);
        layout->addWidget(new QLabel(directoryDone?QStringLiteral("已读取收藏夹目录。未勾选的文件夹将隐藏。"):
            QStringLiteral("仅列出已加载的目录。未加载的文件夹保持原状。"),dialog));
        auto *list=new QListWidget(dialog);
        layout->addWidget(list);
        for(const auto &id:order) {
            const auto &f=folders[id];
            auto *item=new QListWidgetItem(f.title+(f.count>=0?QStringLiteral("  ·  %1 项").arg(f.count):QString()),list);
            item->setData(Qt::UserRole,id);
            item->setCheckState(hidden.contains(id)?Qt::Unchecked:Qt::Checked);
        }
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,dialog);
        buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存并同步"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
        connect(dialog,&QDialog::finished,this,[this,list](int code){
            selecting=false;
            if(ended) return;
            if(code!=QDialog::Accepted) { finish(QStringLiteral("未提交同步选择")); return; }
            started=true;
            QJsonArray batch;
            for(int i=0;i<list->count();++i) {
                const auto *item=list->item(i);
                const auto id=item->data(Qt::UserRole).toString();
                const bool selected=item->checkState()==Qt::Checked;
                if(selected) targets<<id;
                else firstPages.remove(id);
                batch.append(folders[id].record(!selected));
            }
            submit(batch,true);
        });
        dialog->open();
    }
    void receive(QString id,QString cursor,QJsonObject data) {
        if(ended || selecting || waiting || phase=="move") return;
        if(!started && id.isEmpty() && phase=="login") setPhase("listen");
        if(id.isEmpty() && data["data"].isObject() && !data.contains("collects_list") &&
           data["data"].toObject().contains("collects_list") && data["status_code"].toInt()==0) {
            auto inner=data["data"].toObject();
            inner["status_code"]=0;
            receive({},cursor,inner);
            return;
        }
        if(data["status_code"].toInt(-1)!=0 && !(data["status_code"].isUndefined() &&
           (id.isEmpty()?data["collects_list"].isArray():data["aweme_list"].isArray()))) {
            finish(QStringLiteral("抖音未返回有效收藏，请检查登录或网页提示后重试")); return;
        }
        if(id.isEmpty()) {
            if(started) {
                for(auto entry:data["collects_list"].toArray()) {
                    const auto f=Douyin::folder(entry.toObject());
                    if(!folders.contains(f.id)) continue;
                    if(move.active() && f.title!=folders[f.id].title) {
                        finish(QStringLiteral("目录已改名，移动已暂停，请重新核对"));return;
                    }
                    folders[f.id]=f;
                }
                if(phase=="favorites" || phase=="directory" || phase=="return" || phase=="waitDirectory") setPhase("open");
                return;
            }
            const auto list=data["collects_list"].toArray();
            if(cursor.isEmpty() || cursor!=nextCursor) continuousDirectory=false;
            nextCursor=Douyin::number(data["cursor"]);
            if(nextCursor.isEmpty()) nextCursor=Douyin::number(data["max_cursor"]);
            for(auto entry:list) {
                auto f=Douyin::folder(entry.toObject());
                if(f.id.isEmpty() || folders.contains(f.id)) {continuousDirectory=false; continue;}
                if(!folders.contains(f.id)) order<<f.id;
                folders.insert(f.id,f);
                last=f.title;
            }
            if(order.isEmpty()) {
                directoryIssue=!data["collects_list"].isArray()?QStringLiteral("目录数据格式未识别"):
                    list.isEmpty()?QStringLiteral("网页返回的收藏夹列表为空"):QStringLiteral("目录缺少有效名称或编号");
                say(directoryIssue);
                return;
            }
            choose->setEnabled(true);
            say(QStringLiteral("已发现 %1 个抖音收藏夹").arg(order.size()));
            directoryDone=data["has_more"]==false || Douyin::number(data["has_more"])=="0";
            if(directoryDone) selectFolders(); else setPhase("folders");
            return;
        }
        if(targets.isEmpty() || id!=targets.first() || !works.add(cursor,data)) return;
        seeded=false;
        say(QStringLiteral("抖音 · 第 %1/%2 个 · %3 · 已读取 %4 项")
            .arg(done+1).arg(done+targets.size()).arg(folders[id].title).arg(works.cards.size()));
        if(cursor=="0" && checkHead(folders[id])) return;
        if(works.last || works.cards.size()>=50000) saveWorks();
        else if(pageOnly && !move.active() && cursor=="0" &&
                (phase=="open" || phase=="favorites" || phase=="directory" || phase=="waitDirectory" || phase=="return")) {
            // The directory preloads previews before the folder has been opened.
            seeded=true;
        } else setPhase("more");
    }
    void tick() {
        if(ended || selecting || waiting) return;
        if(phase=="read") {++ticks;readTick();return;}
        if(phase=="login") {
            if(!loginRetried) page->readPage(":/douyin/read.js",[this](QJsonArray result){
                if(ended || phase!="login" || result.isEmpty()) return;
                if(result.first().toString()=="restricted") {
                    finish(QStringLiteral("抖音 · 请先完成网页验证"));return;
                }
                if(result.first().toString()=="ready") {
                    loginRetried=true;
                    say(QStringLiteral("正在重新读取收藏夹目录…"));
                    setPhase("read");
                }
            },{{"checkLogin",true}});
            return;
        }
        if(phase=="move" && ticks>=6) {
            if(move.step=="confirm" || move.step=="target") { verifyMove(); return; }
            finish(QStringLiteral("网页未提供可确认的移动控件，待办已保留"));return;
        }
        if(++ticks> (!background && !started && phase=="favorites" ? 120 : 12)) {
            if(!started && !order.isEmpty()) { selectFolders(); return; }
            if(started && !targets.isEmpty()) { saveWorks(); return; }
            const auto reason=directoryIssue.isEmpty()?QStringLiteral("未收到收藏夹目录数据"):directoryIssue;
            if(background) {finish(QStringLiteral("抖音 · ")+reason); return;}
            setPhase("listen");
            say(reason+QStringLiteral("，仍在监听。可点「重新读取」刷新网页"));
            inspectDirectory();
            return;
        }
        if(phase=="move") {moveStep();return;}
        if(phase=="listen" || (phase=="waitDirectory" && ticks>=3)) { if(ticks%3==0) inspectDirectory(); return; }
        if(!started && !background && ticks%5==0) inspectDirectory();
        if(phase=="wait" || phase=="waitDirectory") return;
        QJsonObject args{{"action",phase},{"last",last}};
        if(phase=="directory") args["checkOnly"]=directoryAttempts>0 && (ticks%3!=0 || directoryAttempts>=2);
        if(phase=="open" && !targets.isEmpty()) {
            const auto &f=folders[targets.first()];
            int matches=0;
            for(const auto &candidate:folders) if(candidate.title==f.title) ++matches;
            args["title"]=f.title;
            args["id"]=f.id;
            args["duplicate"]=matches>1;
            if(ticks==5) say(QStringLiteral("请在网页中点开「%1」，未读到时会跳过").arg(f.title));
        }
        page->readPage(":/douyin/navigate.js",[this,action=phase](QJsonArray result){
            if(ended || waiting || selecting || phase!=action || result.isEmpty()) return;
            const auto step=result.first().toString();
            if(step=="stop") finish(QStringLiteral("网页要求验证或限制访问，已停止同步"));
            else if(step=="return") setPhase("favorites");
            else if(step=="open") setPhase(seeded?"more":"wait");
            else if(step=="tab" && action=="favorites") {
                setPhase("directory");
                say(QStringLiteral("抖音 · 正在打开「收藏夹」标签…"));
            } else if(action=="directory") {
                if(step=="tab") ++directoryAttempts;
                if(step=="selected") {
                    setPhase("waitDirectory");
                    say(QStringLiteral("抖音 · 已进入收藏夹，等待读取目录…"));
                } else if((step=="missing" && ticks>=3) || (step=="unconfirmed" && directoryAttempts>=2)) {
                    directoryIssue=QStringLiteral("尚未确认进入「收藏夹」");
                    say(QStringLiteral("请点击「视频」左边的「收藏夹」，程序会继续读取"));
                }
            }
        },args);
    }
    void observe(ICoreWebView2_4 *web) {
        EventRegistrationToken token{};
        web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [guard=QPointer<DouyinMirror>(this)](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs *args)->HRESULT {
                if(!guard || guard->ended || guard->reader.ticket.isEmpty()) return S_OK;
                LPWSTR source=nullptr;
                if(FAILED(args->get_Source(&source))) return S_OK;
                const QUrl origin(QString::fromWCharArray(source));
                CoTaskMemFree(source);
                if(origin.scheme()!="https" || origin.host()!="www.douyin.com" || origin.port(443)!=443 ||
                    (!origin.path().startsWith("/user/") && origin.path()!="/")) return S_OK;
                LPWSTR json=nullptr;
                if(FAILED(args->get_WebMessageAsJson(&json))) return S_OK;
                const auto reply=QJsonDocument::fromJson(QString::fromWCharArray(json).toUtf8()).object();
                CoTaskMemFree(json);
                if(reply["read"].toString()==guard->reader.ticket)
                    QTimer::singleShot(0,guard,[guard,reply]{guard->acceptRead(reply);});
                return S_OK;
            }).Get(),&token);
        web->add_WebResourceResponseReceived(Callback<ICoreWebView2WebResourceResponseReceivedEventHandler>(
            [guard=QPointer<DouyinMirror>(this)](ICoreWebView2 *view,ICoreWebView2WebResourceResponseReceivedEventArgs *args)->HRESULT {
                if(!guard || guard->ended) return S_OK;
                LPWSTR source=nullptr;
                if(FAILED(view->get_Source(&source))) return S_OK;
                const QUrl current(QString::fromWCharArray(source));
                CoTaskMemFree(source);
                if(current.scheme()!="https" || current.host()!="www.douyin.com" ||
                   (!current.path().startsWith("/user/") && current.path()!="/")) return S_OK;
                ComPtr<ICoreWebView2WebResourceRequest> req;
                ComPtr<ICoreWebView2WebResourceResponseView> response;
                LPWSTR uri=nullptr;
                if(FAILED(args->get_Request(&req)) || !req || FAILED(req->get_Uri(&uri))) return S_OK;
                const QUrl url(QString::fromWCharArray(uri));
                CoTaskMemFree(uri);
                const auto endpoint=Douyin::endpoint(url);
                if(endpoint==Douyin::Page::Other) return S_OK;
                const bool directory=endpoint==Douyin::Page::Directory;
                if(directory && guard->phase!="read") guard->directoryIssue=QStringLiteral("网页已请求目录，未取得响应内容");
                const auto query=QUrlQuery(url);
                const QString id=directory?QString():Douyin::number(query.queryItemValue("collects_id"));
                if(!directory && (id.isEmpty() || !guard->folders.contains(id))) return S_OK;
                const auto cursor=query.hasQueryItem("cursor")?Douyin::number(query.queryItemValue("cursor")):
                    query.hasQueryItem("max_cursor")?Douyin::number(query.queryItemValue("max_cursor")):QString("0");
                int code=0;
                if(FAILED(args->get_Response(&response)) || !response || FAILED(response->get_StatusCode(&code))) return S_OK;
                // Honor an explicit denial even if the JS transport reports only a fetch error.
                if(guard->phase=="read" && code!=403 && code!=412 && code!=429) return S_OK;
                if(code!=200) {
                    guard->finish(QStringLiteral("抖音返回 HTTP %1，已停止同步").arg(code));
                    return S_OK;
                }
                response->GetContent(Callback<ICoreWebView2WebResourceResponseViewGetContentCompletedHandler>(
                    [guard,id,cursor](HRESULT hr,IStream *stream)->HRESULT {
                        if(!guard || guard->ended || FAILED(hr) || !stream) return S_OK;
                        QByteArray body;
                        char buffer[32768];
                        ULONG n=0;
                        for(;;) {
                            if(FAILED(stream->Read(buffer,sizeof buffer,&n))) return S_OK;
                            if(!n) break;
                            body.append(buffer,n);
                            if(body.size()>16*1024*1024) return S_OK;
                        }
                        auto data=QJsonDocument::fromJson(body).object();
                        QTimer::singleShot(0,guard,[guard,id,cursor,data]{guard->webPage(id,cursor,data);});
                        return S_OK;
                    }).Get());
                return S_OK;
            }).Get(),&token);
    }
public:
    QString refresh;
    std::function<QString()> focused;
    std::function<void(QString)> reading;
    std::function<void(const QJsonObject&)> onCovers;
    std::function<void(QString)> status;
    std::function<void()> stopped;
    std::function<bool(QJsonObject)> commit;
    void committed(bool ok,QString msg) {
        if(!waiting || ended) return;
        waiting=false;
        if(!ok) {finish(msg);return;}
        if(!move.active()) {advance();return;}
        if(marking) {
            move.issued=true;
            move.step="manage";
            setPhase("move");
            say(QStringLiteral("抖音 · 正在移动 %1 → %2").arg(folders[move.from].title,folders[move.to].title));
        } else {
            const auto queue=pending();
            if(queue.isEmpty()) {finish(QStringLiteral("抖音 · 已核对来源和目标收藏夹"));return;}
            move={};
            beginMove(queue);
        }
    }
    DouyinMirror(VideoWeb *web,QString root,bool background):QObject(web),page(web),root(root),background(background) {
        QFile file(root+"/douyin.json");
        if(file.open(QIODevice::ReadOnly)) {
            const auto state=QJsonDocument::fromJson(file.readAll()).object();
            const auto bound=state["bindings"].toObject();
            for(const auto &id:bound.keys()) {
                known.insert(id);
                scans.insert(id,bound[id].toObject()["scan"]);
            }
            for(const auto &id:bound.keys())
                if(state["hidden"][bound[id].toObject()["local"].toString()].toBool()) hidden.insert(id);
        }
        auto *bar=new QWidget(page);
        auto *row=new QHBoxLayout(bar);
        label=new QLabel(QStringLiteral("请登录抖音，登录后将自动读取收藏夹。"),bar);
        label->setTextFormat(Qt::PlainText);
        label->setMinimumWidth(0);
        choose=new QPushButton(QStringLiteral("选择已加载的收藏夹"),bar);
        choose->setEnabled(false);
        retry=new QPushButton(QStringLiteral("重新读取"),bar);
        connect(retry,&QPushButton::clicked,this,[this]{
            if(ended || started || waiting || selecting) return;
            folders.clear();order.clear();last.clear();directoryIssue.clear();firstPages.clear();
            continuousDirectory=true;directoryDone=false;nextCursor="0";
            choose->setEnabled(false);
            reader.reset();
            directDirectory=false;
            pageOnly=false;
            loginRetried=false;
            setPhase("read");
            say(QStringLiteral("正在刷新抖音网页并重新读取目录…"));
            page->readPage(":/douyin/navigate.js",[](QJsonArray){},{{"action","reload"}});
        });
        auto *stop=new QPushButton(QStringLiteral("关闭"),bar);
        row->addWidget(label,1);
        row->addWidget(retry);
        row->addWidget(choose);
        row->addWidget(stop);
        page->setToolbar(bar);
        connect(choose,&QPushButton::clicked,this,&DouyinMirror::selectFolders);
        connect(stop,&QPushButton::clicked,page,&QWidget::close);
        page->onReady=[this](auto *view){ observe(view); };
        connect(&timer,&QTimer::timeout,this,&DouyinMirror::tick);
        timer.start(1800);
    }
};
}

