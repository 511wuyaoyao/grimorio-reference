#pragma once
#include "../core/RequestBudget.h"

namespace BiliBudget {
using NetworkBudget::Decision;
using NetworkBudget::playback;
inline constexpr NetworkBudget::Limits limits{200,10,4000,45000,3600000,21600000};
inline Decision reserve(const QString &dir,qint64 now,bool restricted=false,qint64 retry=0,bool foreground=false,bool success=false) {
    return NetworkBudget::reserve(dir,now,limits,restricted,retry,foreground,success);
}
}
