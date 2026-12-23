// Test the real Qt controller with an in-memory WebView and temporary library.
#include <QtWidgets>
#include <cassert>
#include <windows.h>
#include <wrl.h>
#include <WebView2.h>
namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
class VideoWeb : public QWidget {
public:
    std::function<void(ICoreWebView2_4*)> onReady;
    void setToolbar(QWidget*) {}
    QStringList steps;
    void readPage(const QString &resource,std::function<void(QJsonArray)> cb,QJsonObject args){
        if(resource.endsWith("read.js")) {cb({"started"});return;}
        if(resource.endsWith("move.js")){
            const QString step=args["step"].toString();
            steps<<step;
            const QStringList flow={"manage","select","move","target","confirm","verify"};
            cb({flow.at(flow.indexOf(step)+1)});
        } else cb({});
    }
};
}
#include "MirrorWindow.h"
namespace {
struct MirrorTest {
    static void direct() {
        QTemporaryDir tmp;
        VideoWeb page;
        DouyinMirror mirror(&page,tmp.path(),true);
        mirror.timer.stop();
        mirror.known={"7531234567890123456"};
        bool stopped=false;
        mirror.stopped=[&]{stopped=true;};
        mirror.status=[](QString){};
        QList<QJsonObject> commands;
        mirror.commit=[&](QJsonObject cmd){commands.append(cmd);return true;};
        auto send=[&](QByteArray body,int status=200) {
            mirror.tick();
            const auto key=mirror.reader.ticket;
            assert(!key.isEmpty());
            mirror.acceptRead({{"read","stale"},{"status",403}});
            assert(!stopped && mirror.reader.ticket==key);
            mirror.acceptRead({{"read",key},{"status",status},{"body",QString::fromUtf8(body)}});
        };
        send(R"({"status_code":0,"collects_list":[{"collects_id":7531234567890123456,"collects_name":"A","total_number":2}],"cursor":20,"has_more":1})");
        assert(!stopped && mirror.nextCursor=="20" && mirror.phase=="read");
        send(R"({"data":{"collects_list":[{"id":"2","name":"B","count":0}],"has_more":0}})");
        assert(commands.size()==1 && commands[0]["directory_complete"].toBool());
        assert(commands[0]["folders"].toArray().size()==2);
        mirror.targets.prepend("2");
        mirror.focused=[] {return QStringLiteral("7531234567890123456");};
        mirror.committed(true,{});
        send(R"({"aweme_list":[{"aweme_id":"7531234567890123457"}],"cursor":10,"has_more":1})");
        assert(mirror.works.cursor=="10" && mirror.phase=="read");
        assert(mirror.targets.takeLast()=="2");
        send(R"({"aweme_list":[{"aweme_id":"7531234567890123458"}],"has_more":0})");
        assert(commands.size()==2);
        const auto folder=commands.last()["folders"].toArray().first().toObject();
        assert(folder["complete"].toBool() && folder["cards"].toArray().size()==2);
        mirror.committed(true,{});
        assert(stopped && page.steps.isEmpty());
    }
    static void incremental(int count,int expected,bool manual=false,bool expired=false,bool preload=false) {
        QTemporaryDir tmp;
        const QString a="7531234567890123457", b="7531234567890123458", c="7531234567890123459";
        const auto audit=QDateTime::currentSecsSinceEpoch()-(expired?86401:1);
        QJsonObject scan{{"count",20},{"head",QJsonArray{a,b,c}},{"audit",audit}};
        QFile file(tmp.path()+"/douyin.json");
        assert(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{"bindings",QJsonObject{{"77",QJsonObject{{"local","f"},{"scan",scan}}}}}}).toJson());
        file.close();
        VideoWeb page;
        DouyinMirror m(&page,tmp.path(),!manual);
        m.timer.stop();
        m.status=[](QString){};
        m.stopped=[]{};
        m.started=true;
        m.targets={"77"};
        m.folders["77"]={"77","测试",count};
        m.pageOnly=preload;
        m.setPhase(preload?"directory":"read");
        QJsonObject cmd;
        m.commit=[&](QJsonObject q){cmd=q;return true;};
        const auto ids=(count==20 && expected==1)?QStringList{a,b,c}:QStringList{"7531234567890123460",a,b};
        QJsonArray rows;
        for(const auto &id:ids) rows.append(QJsonObject{{"aweme_id",id}});
        QJsonObject data{{"status_code",0},{"aweme_list",rows},{"cursor",3},{"has_more",1}};
        if(preload) {
            m.waiting=true;
            m.webPage("77","0",data);
            m.committed(true,{});
        } else {
            m.tick();
            m.acceptRead({{"read",m.reader.ticket},{"status",200},
                {"body",QString::fromUtf8(QJsonDocument(data).toJson())}});
        }
        if(expected==1) {
            QCoreApplication::processEvents();
            assert(m.skipped==1 && cmd.isEmpty() && m.ended);
        } else if(expected==2) {
            const auto row=cmd["folders"].toArray().first().toObject();
            assert(row["delta"].toBool() && !row["complete"].toBool() && !row["scanned"].toBool());
            assert(row["head"].toArray().first()==ids.first() && m.incremental==1);
        } else {
            assert(!m.waiting && !m.ended && cmd.isEmpty() && m.works.cursor=="3" && m.phase=="read");
        }
    }
    static void errors(int status,QString phase,bool stopped) {
        QTemporaryDir tmp;
        VideoWeb page;
        DouyinMirror mirror(&page,tmp.path(),false);
        mirror.timer.stop();
        mirror.stopped=[]{}; mirror.status=[](QString){};
        mirror.tick();
        mirror.acceptRead({{"read",mirror.reader.ticket},{"status",status},{"body","{}"}});
        assert(mirror.ended==stopped && mirror.phase==phase);
    }
    static void recover(bool noReply,bool paged=false) {
        QTemporaryDir tmp;
        VideoWeb page;
        DouyinMirror mirror(&page,tmp.path(),false);
        mirror.timer.stop();
        mirror.stopped=[]{}; mirror.status=[](QString){};
        mirror.tick();
        const auto ticket=mirror.reader.ticket;
        if(noReply) {
            for(int i=0;i<11;++i) mirror.tick();
        } else {
            mirror.acceptRead({{"read",ticket},{"status",0},{"failure","timeout"}});
        }
        assert(mirror.pageOnly && !mirror.ended && mirror.retry->isEnabled() && mirror.phase=="favorites");
        mirror.acceptRead({{"read",ticket},{"status",200},{"body","{}"}});
        assert(mirror.phase=="favorites");
        mirror.retry->click();
        assert(mirror.phase=="read" && !mirror.pageOnly && mirror.reader.ticket.isEmpty());
        mirror.tick();
        assert(!mirror.reader.ticket.isEmpty() && mirror.reader.ticket!=ticket);
        mirror.acceptRead({{"read",mirror.reader.ticket},{"status",0},{"failure","fetch"}});
        QJsonObject last;
        mirror.commit=[&](QJsonObject command){last=command;return true;};
        mirror.known={"77"};
        mirror.background=true;
        mirror.receive({},"0",{{"status_code",0},{"has_more",0},
            {"collects_list",QJsonArray{QJsonObject{{"id","77"},{"name","镜头"},{"count",paged?2:1}}}}});
        assert(last["directory_complete"].toBool());
        const QJsonObject prefetched{{"status_code",0},{"has_more",0},
            {"aweme_list",QJsonArray{QJsonObject{{"aweme_id","7531234567890123456"}}}}};
        auto first=prefetched;
        if(paged) {first["has_more"]=1;first["cursor"]=10;}
        if(noReply) mirror.webPage("77","0",first);
        mirror.committed(true,{});
        if(!noReply) {
            assert(mirror.phase=="open" && mirror.reader.ticket.isEmpty());
            mirror.webPage("77","0",first);
        }
        if(paged) {
            mirror.webPage("77","0",first);
            assert(mirror.phase=="open" && mirror.seeded && mirror.works.continuous);
            mirror.setPhase("more");
            mirror.webPage("77","10",{{"status_code",0},{"has_more",0},
                {"aweme_list",QJsonArray{QJsonObject{{"aweme_id","7531234567890123457"}}}}});
        }
        assert(last["folders"].toArray().first().toObject()["cards"].toArray().size()==(paged?2:1));
        assert(last["folders"].toArray().first().toObject()["complete"].toBool());
        mirror.committed(true,{});
        assert(mirror.ended);
    }
    static void run(bool interrupted,bool partial) {
        QTemporaryDir tmp;
        assert(tmp.isValid());
        const QString code="7531234567890123456";
        QFile file(tmp.path()+"/douyin.json");
        auto write=[&](bool issued,bool confirmed){
            QJsonObject q;
            if(!confirmed) q[code]=QJsonObject{{"from","1"},{"to","2"},{"issued",issued}};
            assert(file.open(QIODevice::WriteOnly|QIODevice::Truncate));
            file.write(QJsonDocument(QJsonObject{{"pending",q}}).toJson());
            file.close();
        };
        write(interrupted,false);
        VideoWeb page;
        DouyinMirror mirror(&page,tmp.path(),true);
        mirror.timer.stop();
        int marks=0,acks=0;
        bool stopped=false;
        mirror.stopped=[&]{ stopped=true; };
        mirror.status=[](QString){};
        mirror.commit=[&](QJsonObject cmd){
            assert(cmd["cmd"]=="douyin_check" && cmd["code"]==code);
            if(cmd["confirmed"].toBool()) {++acks;write(true,true);}
            else {++marks;write(true,false);}
            return true;
        };
        auto directory=[&](bool moved) {
            QJsonArray dirs;
            for(int i=1;i<=2;i++) dirs.append(QJsonObject{{"id",QString::number(i)},{"name",i==1?"A":"B"},{"count",int((i==2)==moved)}});
            mirror.receive({},"0",{{"status_code",0},{"collects_list",dirs},{"has_more",0}});
        };
        auto read=[&](QString id,bool has,bool complete=true){
            QJsonArray cards;
            if(has) cards.append(QJsonObject{{"aweme_id",code}});
            mirror.receive(id,"0",{{"status_code",0},{"aweme_list",cards},{"has_more",complete?0:1}});
        };
        mirror.background=false;
        mirror.setPhase("waitDirectory");
        for(int i=0;i<19;++i) mirror.tick();
        assert(!stopped && mirror.phase=="listen");
        mirror.background=true;
        directory(interrupted);
        read("2",interrupted,!partial);
        if(partial) {
            mirror.saveWorks();
            assert(stopped && !marks && !acks && !mirror.pending().isEmpty());
            return;
        }
        read("1",!interrupted);
        if(!interrupted) {
            assert(marks==1 && !acks && page.steps.isEmpty());
            mirror.committed(true,{});
            for(int i=0;i<5;++i) mirror.tick();
            assert(page.steps.join(",")=="manage,select,move,target,confirm");
            assert(!acks && !stopped);
            directory(true);
            read("2",true);
            assert(!acks);
            read("1",false);
        } else assert(!marks && page.steps.isEmpty());
        assert(acks==1);
        mirror.committed(true,{});
        assert(stopped && mirror.pending().isEmpty());
    }
};
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    MirrorTest::direct();
    MirrorTest::incremental(20,1);
    MirrorTest::incremental(21,2);
    MirrorTest::incremental(20,1,false,false,true);
    MirrorTest::incremental(21,2,false,false,true);
    MirrorTest::incremental(20,0); // same count, different IDs
    MirrorTest::incremental(21,0,true);
    MirrorTest::incremental(21,0,false,true);
    MirrorTest::incremental(25,0);
    MirrorTest::incremental(19,0);
    MirrorTest::recover(true);
    MirrorTest::recover(false);
    MirrorTest::recover(false,true);
    MirrorTest::recover(true,true);
    MirrorTest::errors(0,"favorites",false);
    MirrorTest::errors(403,"read",true);
    MirrorTest::errors(412,"read",true);
    MirrorTest::errors(429,"read",true);
    MirrorTest::errors(401,"login",false);
    MirrorTest::errors(200,"favorites",false);
    MirrorTest::run(false,false);
    MirrorTest::run(true,false);
    MirrorTest::run(false,true);
    qInfo()<<"Qt mirror flow, restart, incomplete read OK";
}
