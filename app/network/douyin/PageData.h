#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QUrlQuery>

namespace Douyin {
enum class Page { Other, Directory, Videos };
inline Page endpoint(const QUrl &url) {
    if(url.scheme()!="https" || !(url.host()=="douyin.com" || url.host().endsWith(".douyin.com")))
        return Page::Other;
    auto path=url.path();
    if(path.endsWith('/')) path.chop(1);
    if(path=="/aweme/v1/web/collects/list") return Page::Directory;
    if(path=="/aweme/v1/web/collects/video/list") return Page::Videos;
    return Page::Other;
}
inline QString number(QJsonValue v) {
    const auto text=v.isString()?v.toString():QString::number(v.toInteger(-1));
    static const QRegularExpression digits("^[0-9]{1,22}$");
    return digits.match(text).hasMatch()?text:QString{};
}
inline QString field(const QJsonObject &o,QStringList names) {
    for (auto &k:names) {
        auto value=o[k].toString().simplified();
        if (!value.isEmpty()) return value;
    }
    return {};
}
struct Folder {
    QString id,title;
    int count=-1;
    QJsonObject record(bool hidden=false) const {
        return {{"id",id},{"title",title},{"hidden",hidden},{"count",count<0?QJsonValue(QJsonValue::Null):QJsonValue(count)}};
    }
};
inline Folder folder(QJsonObject obj) {
    auto id=number(obj["collects_id"]);
    if(id.isEmpty()) id=number(obj["collect_id"]);
    if(id.isEmpty()) id=number(obj["id"]);
    auto title=field(obj,{"collects_name","collect_name","name","title","collects_title"});
    int count=-1;
    for(const auto &key:{"total_number","aweme_count","collects_count","total","count","video_count"}) {
        bool ok=false;
        const int n=number(obj[key]).toInt(&ok);
        if(ok) { count=n; break; }
    }
    if(id=="0" || title.isEmpty() || title.size()>80) return {};
    return {id,title,count};
}
inline QString coverUrl(const QJsonObject &item) {
    const auto video=item["video"].toObject();
    auto first=[](const QJsonObject &image)->QString {
        for(const auto &entry:image["url_list"].toArray()) {
            const auto url=entry.toString();
            if(url.size()<=8192 && url.startsWith("https://")) return url;
        }
        return {};
    };
    for(const auto &key:{"cover","origin_cover","dynamic_cover"}) {
        const auto url=first(video[key].toObject());
        if(!url.isEmpty()) return url;
    }
    const auto images=item["images"].toArray();
    return images.isEmpty()?QString():first(images.first().toObject());
}
struct Works {
    QJsonObject covers;
    QMap<QString,QJsonObject> cards;
    QStringList head;
    QString cursor="0";
    bool continuous=true;
    bool last=false;
    bool add(QString start, QJsonObject data) {
        if(!data["aweme_list"].isArray() || last) return false;
        if(start!=cursor || start.isEmpty()) continuous=false;
        cursor=number(data["cursor"]);
        if(cursor.isEmpty()) cursor=number(data["max_cursor"]);
        for(auto row:data["aweme_list"].toArray()) {
            auto obj=row.toObject();
            auto id=number(obj["aweme_id"]);
            if(id.size()<10 || cards.contains(id)) { continuous=false; continue; }
            if(start=="0") head.append(id);
            const auto poster=coverUrl(obj);
            if(!poster.isEmpty()) covers.insert(id,poster);
            const bool note=!obj["images"].toArray().isEmpty() || obj["aweme_type"].toInt()==68;
            cards.insert(id,{{"url",QString("https://www.douyin.com/")+(note?"note/":"video/")+id},
                {"title",obj["desc"].toString().simplified().left(180)}});
        }
        const auto more=data["has_more"];
        last=more==false || number(more)=="0";
        return true;
    }
    bool complete(int count) const { return last && continuous && count==cards.size(); }
};
}

