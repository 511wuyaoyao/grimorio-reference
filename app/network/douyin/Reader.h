#pragma once
#include "PageData.h"
#include <QUuid>
#include <QSet>
#include <QJsonDocument>

namespace Douyin {
struct Reader {
    QString ticket,id,cursor;
    QSet<QString> visited;
    void reset() { ticket.clear(); visited.clear(); }
    QJsonObject start(QString folder,QString offset) {
        id=folder;
        cursor=offset;
        ticket=QUuid::createUuid().toString(QUuid::WithoutBraces);
        return {{"read",ticket},{"id",id},{"cursor",cursor}};
    }
    enum Result { Ignore, PageReady, Fallback, Stop };
    Result parse(const QJsonObject &reply,QJsonObject &data,QString &reason) {
        if(ticket.isEmpty() || reply["read"].toString()!=ticket) return Ignore;
        ticket.clear();
        const int status=reply["status"].toInt();
        if(status!=200) {
            if(status==0 && reply["status"].isDouble()) {
                const auto failure=reply["failure"].toString();
                reason=failure=="timeout"?QStringLiteral("直接读取超过 12 秒"):
                    failure=="fetch"?QStringLiteral("网页请求未取得响应"):QStringLiteral("直接读取异常");
                return Fallback;
            }
            if(status==404 || status==405) {reason=QStringLiteral("读取路径不可用");return Fallback;}
            reason=status==401?QStringLiteral("请在窗口中登录后点「重新读取」"):
                status==403 || status==412 || status==429?QStringLiteral("访问受限或需要验证，已停止同步"):
                status==0?QStringLiteral("未收到有效读取状态"):QStringLiteral("读取失败，HTTP %1").arg(status);
            return Stop;
        }
        data=QJsonDocument::fromJson(reply["body"].toString().toUtf8()).object();
        if(data.contains("status_code") && number(data["status_code"])!="0") {
            reason=QStringLiteral("平台未允许本次读取，请检查登录或验证提示");return Stop;
        }
        const QString key=id.isEmpty()?"collects_list":"aweme_list";
        if(!data[key].isArray() && data["data"].toObject()[key].isArray()) data=data.value("data").toObject();
        if(data.contains("status_code") && number(data["status_code"])!="0") {
            reason=QStringLiteral("抖音返回业务错误，读取已停止");return Stop;
        }
        if(!data[key].isArray() || (id.isEmpty() && data[key].toArray().isEmpty() && cursor=="0")) {
            reason=QStringLiteral("未取得有效列表");return Fallback;
        }
        data["status_code"]=0;
        visited.insert(cursor);
        return PageReady;
    }
    bool canContinue(const QString &next) const {
        return !next.isEmpty() && !visited.contains(next) && visited.size()<2500;
    }
};
}
