#include "MovePlan.h"
#include "Reader.h"
#include <QJsonDocument>
#include <cassert>
int main() {
    using namespace Douyin;
    Reader reader;
    reader.visited.insert("20");
    assert(!reader.canContinue("20") && !reader.canContinue("") && reader.canContinue("40"));
    assert(endpoint(QUrl("https://www.douyin.com/aweme/v1/web/collects/list"))==Page::Directory);
    assert(endpoint(QUrl("https://www.douyin.com/aweme/v1/web/collects/video/list/"))==Page::Videos);
    assert(endpoint(QUrl("https://notdouyin.com/aweme/v1/web/collects/list/"))==Page::Other);
    const auto obj=QJsonDocument::fromJson(R"({"collects_id":7000000000000000005,"collects_name":"A","total_number":2})").object();
    const auto f=folder(obj);
    assert(f.id=="7000000000000000005" && f.title=="A" && f.count==2);
    assert(folder({{"id","77"},{"name","B"}}).count==-1);
    assert(folder({{"id","not-a-number"},{"name","A"}}).id.isEmpty());
    auto first=QJsonDocument::fromJson(R"({"aweme_list":[{"aweme_id":"7531234567890123456","desc":"foo"}],"cursor":10,"has_more":1})").object();
    auto last=QJsonDocument::fromJson(R"({"aweme_list":[{"aweme_id":"7531234567890123457","aweme_type":68}],"has_more":0})").object();
    Works works;
    assert(works.add("0",first) && !works.complete(1));
    assert(works.add("10",last) && works.complete(2) && !works.complete(1));
    assert(works.cards.last()["url"].toString().contains("/note/"));
    Works partial;
    assert(partial.add("10",last) && !partial.complete(1));
    Works repeated;
    assert(repeated.add("0",first) && repeated.add("10",first) && repeated.add("10",last));
    assert(!repeated.complete(2));
    const QMap<QString,Folder> folders={{"1",{"1","A",2}},{"2",{"2","B",0}}};
    MovePlan plan;
    QJsonObject queue{{"7531234567890123456",QJsonObject{{"from","1"},{"to","2"},{"issued",false}}}};
    assert(plan.load(queue,folders));
    Works empty;
    empty.last=true;
    assert(plan.observe(folders["2"],empty)==MovePlan::Wait);
    assert(plan.observe(folders["1"],works)==MovePlan::Issue);
    plan.issued=true;
    assert(plan.observe(folders["1"],works)==MovePlan::Conflict);
    plan.observed.clear();
    Works src=works,dst=empty;
    dst.cards.insert(plan.code,src.cards.take(plan.code));
    assert(plan.observe({"2","B",1},dst)==MovePlan::Wait);
    assert(plan.observe({"1","A",1},src)==MovePlan::Confirm);
    assert(plan.observe({"1","A",1},partial)==MovePlan::Conflict);
    auto dup=folders;
    dup["2"].title="A";
    assert(!plan.load(queue,dup));
    return 0;
}
