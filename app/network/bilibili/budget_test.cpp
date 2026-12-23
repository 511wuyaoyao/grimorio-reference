#include "RequestPolicy.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cassert>

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("GrimorioPolicyTests");
    QCoreApplication::setApplicationName(QString::number(QCoreApplication::applicationPid()));
    assert(BiliPolicy::retryDelay("7200",0)==7200000);
    assert(BiliPolicy::retryDelay("Thu, 01 Jan 1970 01:00:00 GMT",0)==3600000);
    assert(BiliPolicy::retryDelay("invalid",0)==0);
    BiliPolicy::urgent.start();
    assert(BiliPolicy::enter(BiliPolicy::Sync).waitMs>0);
    assert(BiliPolicy::enter(BiliPolicy::Image).waitMs>0);
    BiliPolicy::resolvingMedia=true;
    assert(!BiliPolicy::enter(BiliPolicy::Image,false,true).waitMs);
    assert(BiliPolicy::enter(BiliPolicy::Image,true,true).waitMs>0);
    assert(BiliPolicy::enter(BiliPolicy::Metadata).waitMs>0);
    BiliPolicy::resolvingMedia=false;
    assert(!BiliPolicy::enter(BiliPolicy::Media).waitMs);
    QList<qint64> samples;
    for (int i=0;i<100;++i) {
        QElapsedTimer t; t.start();
        const auto gate=BiliPolicy::enter(BiliPolicy::Media);
        assert(!gate.failed && !gate.waitMs);
        samples.append(t.nsecsElapsed());
    }
    std::sort(samples.begin(),samples.end());
    printf("Synthetic media admission P50 %.3f ms P95 %.3f ms\n",samples[49]/1e6,samples[94]/1e6);
    BiliPolicy::urgent.invalidate();
    BiliPolicy::resolvingMedia=true;
    assert(BiliPolicy::enter(BiliPolicy::Sync).waitMs);
    BiliPolicy::resolvingMedia=false;
    QSettings().setValue("bili/backgroundPaused",true);
    assert(BiliPolicy::enter(BiliPolicy::Image).waitMs);
    assert(!BiliPolicy::enter(BiliPolicy::Media).waitMs);
    QSettings().setValue("bili/offline",true);
    for(auto job:{BiliPolicy::Media,BiliPolicy::Account,BiliPolicy::Edit,BiliPolicy::Sync,BiliPolicy::Metadata,BiliPolicy::Image})
        assert(BiliPolicy::enter(job).failed);
    QSettings().clear();
    BiliPolicy::syncPriority.invalidate();
    const auto policyDir=BiliPolicy::directory();
    const auto past=BiliPolicy::now()-3601000;
    assert(BiliBudget::reserve(policyDir,past,true).blocked);
    assert(!BiliPolicy::enter(BiliPolicy::Metadata).waitMs);
    assert(BiliPolicy::enter(BiliPolicy::Account).waitMs>0);
    BiliPolicy::success(BiliPolicy::Metadata);
    const auto login=BiliPolicy::enter(BiliPolicy::Account);
    assert(!login.failed && !login.waitMs && !login.recovery);
    assert(!BiliPolicy::state().recovery);
    // Idle image traffic consumes the same sliding budget as sync metadata.
    assert(BiliPolicy::enter(BiliPolicy::Image,true).waitMs>0);
    assert(!BiliPolicy::enter(BiliPolicy::Image).waitMs);
    assert(!BiliPolicy::enter(BiliPolicy::Media).waitMs);
    QTemporaryDir trial;
    assert(trial.isValid());
    auto p=trial.path();
    assert(BiliBudget::reserve(p,10000,true,7200000).waitMs==7200000);
    assert(BiliBudget::reserve(p,10001,true).waitMs==7199999);
    assert(BiliBudget::playback(p,1).failed);
    assert(!BiliBudget::reserve(p,7210000,false,0,true).waitMs);
    assert(BiliBudget::reserve(p,7210001).waitMs==29999);
    BiliBudget::reserve(p,7210002,false,0,false,true);
    assert(!BiliBudget::reserve(p,7210003).waitMs);
    assert(BiliBudget::reserve(p,7210004,true).waitMs==21600000);
    QTemporaryDir store;
    assert(store.isValid());
    const auto dir = store.path();
    qint64 now = 100000000;
    const qint64 start = now;
    for (int i=1;i<=200;++i) {
        auto slot = BiliBudget::reserve(dir,now);
        assert(!slot.failed && !slot.blocked && !slot.waitMs);
        const auto delay = BiliBudget::reserve(dir,now).waitMs;
        if(i<200) assert(delay == (i%10 ? 4000 : 45000));
        else assert(now+delay == start+3600000);
        const auto play = BiliBudget::playback(dir,now);
        assert(!play.failed && !play.blocked && !play.waitMs);
        assert(BiliBudget::reserve(dir,now).waitMs == delay);
        now += delay;
    }
    assert(!BiliBudget::reserve(dir,now).waitMs);
    assert(BiliBudget::reserve(dir,now,true).waitMs==3600000);
    assert(BiliBudget::reserve(dir,now+1,true).waitMs==3599999);
    assert(BiliBudget::reserve(dir,now+1).blocked);
    assert(BiliBudget::playback(dir,now+1).waitMs==3599999);
    now += 3600000;
    assert(!BiliBudget::playback(dir,now).blocked);
    assert(!BiliBudget::reserve(dir,now).blocked);
    assert(BiliBudget::reserve(dir,now,true).waitMs==21600000);
    QFile corrupt(dir+"/requests.json");
    assert(corrupt.open(QIODevice::WriteOnly));
    corrupt.write("bad");
    corrupt.close();
    assert(BiliBudget::reserve(dir,now).failed);
    assert(BiliBudget::playback(dir,now).failed);
}


