#include "Recovery.h"
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <cassert>
int main() {
    using namespace BiliRecovery;
    QTemporaryDir tmp;
    const auto path = tmp.filePath("test.ini");
    const auto op = QJsonDocument::fromJson(R"({"kind":"membership","bv":"BV1","add":["2"],"del":["1"]})").object();
    auto state = QJsonDocument::fromJson(R"({"uid":"42","pending":{"BV1":{"desired":{"2":true,"1":false},"issued":["1","2"]}}})").object();
    assert(current(state,"42",op));
    assert(!current(state,"43",op));
    auto reverse = op; reverse["add"]=op["del"]; reverse["del"]=op["add"];
    assert(!current(state,"42",reverse));
    auto partial=op; partial["del"]=QJsonArray{};
    assert(!current(state,"42",partial));
    auto other=op; other["bv"]="BV2";
    assert(remaining({op,other},{}).size()==2);
    {QSettings st(path,QSettings::IniFormat); st.setValue("pending",endpoints(op));st.sync();}
    auto tried=QSettings(path,QSettings::IniFormat).value("pending").toStringList();
    assert(remaining({op,partial,other},tried)==QJsonArray{other});
    assert(remaining({QJsonObject{{"kind","create"}}},{}).isEmpty());
    assert(remaining({reverse},tried).size()==1);
    qInfo("recovery tests passed");
}
