#pragma once
#include "PageData.h"

namespace Douyin {
struct MovePlan {
    QString code,from,to,step;
    bool issued=false,verifying=false;
    QMap<QString,bool> observed;
    bool active() const {return !code.isEmpty();}
    bool load(const QJsonObject &pending,const QMap<QString,Folder> &folders) {
        if(pending.isEmpty()) return false;
        code=pending.keys().first();
        const auto entry=pending[code].toObject();
        from=entry["from"].toString();
        to=entry["to"].toString();
        issued=entry["issued"].toBool();
        if(!folders.contains(from) || !folders.contains(to) || from==to ||
           code.size()<10 || number(code)!=code) return false;
        for(const auto &id:{from,to}) {
            int n=0;
            for(const auto &f:folders) if(f.title==folders[id].title) ++n;
            if(n!=1) return false;
        }
        return true;
    }
    enum Decision { Wait, Issue, Confirm, Conflict };
    Decision observe(const Folder &folder,const Works &works) {
        if(!works.complete(folder.count) || (folder.id!=from && folder.id!=to)) return Conflict;
        observed[folder.id]=works.cards.contains(code);
        if(observed.size()!=2) return Wait;
        if(!observed[from] && observed[to]) return Confirm;
        if(observed[from] && !observed[to] && !issued && !verifying) return Issue;
        return Conflict;
    }
    QJsonObject command(bool confirmed) const {
        return {{"cmd","douyin_check"},{"code",code},{"from",from},{"to",to},
                {"confirmed",confirmed},{"retry",false}};
    }
    QJsonObject arguments(const QMap<QString,Folder> &folders) const {
        return {{"step",step},{"code",code},{"from",from},{"to",to},
                {"source",folders[from].title},{"target",folders[to].title}};
    }
};
}
