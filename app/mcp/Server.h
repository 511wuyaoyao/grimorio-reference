#pragma once
#include <QLocalServer>
#include <QLocalSocket>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QTimer>
#include <qt_windows.h>

namespace GrimMcp {
using Obj = QJsonObject;
using Arr = QJsonArray;
constexpr int maxInput = 65536;

inline QString endpoint(const QString &lib) {
    const auto path = QDir(lib).absolutePath().toCaseFolded().toUtf8();
    return "grimorio-mcp-" + QCryptographicHash::hash(qgetenv("USERNAME") + '\0' + path,
                                                    QCryptographicHash::Sha256).toHex();
}
inline QByteArray line(const Obj &o) {
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}
inline Obj fail(const QString &message) { return {{"error",message}}; }

inline Arr tools() {
    Arr result;
    auto add = [&](QString name, QString desc, Obj fields, Arr required, bool write=false) {
        if (write) {
            fields.insert("apply",Obj{{"type","boolean"},{"default",false}});
            desc += " 默认仅预览，用户授权后传 apply=true 执行。";
        }
        result.append(Obj{{"name",name},{"description",desc},
            {"annotations",Obj{{"readOnlyHint",!write}}},
            {"inputSchema",Obj{{"type","object"},{"properties",fields},
                               {"required",required},{"additionalProperties",false}}}});
    };
    Obj str{{"type","string"}};
    Obj ids{{"type","array"},{"items",str},{"minItems",1},{"maxItems",200},{"uniqueItems",true}};
    add("status","查询当前素材库和网络同步状态",{}, {});
    add("list_folders","列出文件夹 ID、父级、类型和直接素材数量",{}, {});
    add("search_items","按名称或 BV 号搜索，folder 限定直接成员，after 填上页 next",
        {{"folder",str},{"query",str},{"after",str},{"limit",Obj{{"type","integer"},{"minimum",1},{"maximum",200}}}}, {});
    add("create_folder","创建库内本地文件夹，folder 可指定父级，不创建磁盘目录",{{"name",str},{"folder",str}},{"name"},true);
    add("rename_folder","修改本地、索引或项目文件夹显示名，不改磁盘目录",{{"folder",str},{"name",str}},{"folder","name"},true);
    add("move_folder","移动本地、索引或项目文件夹，target 为同类父级 ID，空字符串表示根层。before 可指定排在其前的目标同级 ID",{{"folder",str},{"target",str},{"before",str}},{"folder","target"},true);
    add("delete_folder","只删除空的本地、索引或项目文件夹，不递归，不删除素材",{{"folder",str}},{"folder"},true);
    add("set_folder_color","为本地、索引或项目文件夹设置 #RRGGBB 颜色，空字符串清除",{{"folder",str},{"color",str}},{"folder","color"},true);
    add("create_project","创建项目引用文件夹，可用 folder 指定父项目",{{"name",str},{"folder",str}},{"name"},true);
    add("create_index","创建纯引用索引，可用 folder 指定父索引",{{"name",str},{"folder",str}},{"name"},true);
    add("add_references","向目标索引或项目添加引用，保留来源",{{"ids",ids},{"target",str}},{"ids","target"},true);
    add("remove_references","从目标索引或项目移除引用，保留来源",{{"ids",ids},{"target",str}},{"ids","target"},true);
    add("move_items","从 folder 移入 target。限本地之间或同平台已绑定收藏夹之间（B 站或抖音）。后者将同步到真实账号，committed 仅表示本地成功",
        {{"ids",ids},{"folder",str},{"target",str}},{"ids","folder","target"},true);
    return result;
}

inline void listen(QLocalServer &server, QString lib, Nucleo &core, BiliSync &sync) {
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QObject::connect(&server,&QLocalServer::newConnection,&server,[&server,lib,&core,&sync] {
        while (auto s = server.nextPendingConnection()) {
            s->setReadBufferSize(maxInput+1);
            QObject::connect(s,&QLocalSocket::disconnected,s,&QObject::deleteLater);
            QTimer::singleShot(55000,s,&QObject::deleteLater);
            auto reply = [s](Obj data) {
                s->write(line(data));
                s->disconnectFromServer();
            };
            auto receive = [s,lib,reply,&core,&sync] {
                if (s->property("sent").toBool()) return;
                if (!s->canReadLine() && s->bytesAvailable() <= maxInput) return;
                s->setProperty("sent",true);
                if (s->bytesAvailable()>maxInput) return reply(fail("请求过长"));
                auto request=QJsonDocument::fromJson(s->readLine()).object();
                auto name=request["name"].toString();
                auto args=request["arguments"].toObject();
                Obj schema;
                for (const auto &t: tools())
                    if (t.toObject()["name"]==name) schema=t.toObject()["inputSchema"].toObject();
                if (schema.isEmpty() || (request.contains("arguments") && !request["arguments"].isObject()))
                    return reply(fail("工具或参数无效"));
                for (const auto &k: args.keys())
                    if (!schema["properties"].toObject().contains(k)) return reply(fail("未知参数"));
                for (const auto &k: schema["required"].toArray())
                    if (!args.contains(k.toString())) return reply(fail("缺少参数"));
                if (name=="status") return reply({{"library",lib},{"bili_enabled",sync.biliActivo()},
                    {"douyin_busy",core.douyinBusy()},{"douyin_status",core.property("douyinStatus").toString()},{"bili_busy",sync.biliBusy()},{"bili_status",sync.property("biliStatus").toString()}});
                auto ticket=core.mcpCall(name,args);
                if (!ticket) return reply(fail("素材库未就绪"));
                QObject::connect(&core,&Nucleo::mcpEvent,s,[ticket,reply,s](const Obj &event) {
                    if (quint64(event["cmd"].toInteger())!=ticket) return;
                    if (event["tipo"]=="error") return reply(fail(event["mensaje"].toString()));
                    if (event["tipo"]=="hecho") {
                        s->setProperty("created",event["id"].toString());
                        return;
                    }
                    auto data=event["data"].toObject();
                    auto id=s->property("created").toString();
                    if (!id.isEmpty()) data.insert("id",id);
                    reply(data);
                });
            };
            QObject::connect(s,&QLocalSocket::readyRead,s,receive);
            receive();
        }
    });
    if (!server.listen(endpoint(lib))) qWarning() << "MCP:" << server.errorString();
}

inline Obj call(const QString &lib, const Obj &params) {
    auto bytes=line(params);
    if (bytes.size()>maxInput) return fail("请求过长");
    QLocalSocket socket;
    socket.connectToServer(endpoint(lib));
    if (!socket.waitForConnected(2000)) return fail("请先用新版 Grimorio 打开 " + lib);
    if (socket.write(bytes)!=bytes.size()) return fail("请求发送失败");
    QElapsedTimer timer;
    timer.start();
    while (!socket.canReadLine() && timer.elapsed()<50000)
        if (!socket.waitForReadyRead(int(50000-timer.elapsed()))) break;
    if (socket.canReadLine()) {
        auto doc=QJsonDocument::fromJson(socket.readLine());
        if (doc.isObject()) return doc.object();
    }
    return fail("连接中断或超时，执行结果未知，请重新查询后再操作");
}

inline Obj rpc(const QByteArray &input, const QString &lib) {
    auto doc=QJsonDocument::fromJson(input);
    auto req=doc.object();
    Obj out{{"jsonrpc","2.0"},{"id",req.value("id").isUndefined()?QJsonValue(QJsonValue::Null):req.value("id")}};
    auto error=[&](int code,QString msg) {
        out.insert("error",Obj{{"code",code},{"message",msg}});
        return out;
    };
    if (doc.isNull()) return error(-32700,"Parse error");
    auto method=req["method"].toString();
    if (method.isEmpty() || req["jsonrpc"]!="2.0") return error(-32600,"Invalid request");
    if (!req.contains("id")) return {};
    auto params=req["params"].toObject();
    Obj result;
    if (method=="initialize") {
        auto version=params["protocolVersion"].toString();
        if (!QStringList{"2024-11-05","2025-03-26","2025-06-18","2025-11-25"}.contains(version))
            version="2025-06-18";
        result={{"protocolVersion",version},{"capabilities",Obj{{"tools",Obj{}}}},
                {"serverInfo",Obj{{"name","grimorio"},{"version","1.0.0"}}}};
    } else if (method=="tools/list") result={{"tools",tools()}};
    else if (method=="tools/call") {
        auto data=call(lib,params);
        result={{"isError",data.contains("error")},
                {"content",Arr{Obj{{"type","text"},{"text",QString::fromUtf8(line(data))}}}}};
    } else if (method!="ping") return error(-32601,"Method not found");
    out.insert("result",result);
    return out;
}

inline int run(const QStringList &args) {
    if (args.size()!=4 || args[2]!="--lib" || !QDir::isAbsolutePath(args[3])) return 2;
    char chunk[8192];
    QByteArray pending;
    DWORD size;
    while (ReadFile(GetStdHandle(STD_INPUT_HANDLE),chunk,sizeof(chunk),&size,nullptr) && size) {
        pending.append(chunk,size);
        qsizetype end;
        while ((end=pending.indexOf('\n'))>=0) {
            if (end>maxInput) return 2;
            auto response=rpc(pending.left(end),args[3]);
            pending.remove(0,end+1);
            if (response.isEmpty()) continue;
            auto bytes=line(response);
            for (qsizetype offset=0;offset<bytes.size();) {
                DWORD n;
                if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),bytes.constData()+offset,
                               DWORD(bytes.size()-offset),&n,nullptr) || !n) return 1;
                offset+=n;
            }
        }
        if (pending.size()>maxInput) return 2;
    }
    return 0;
}
} // namespace GrimMcp
