#include "Version.h"

namespace icp
{

std::string versionString()
{
    // 与 CMakeLists.txt 中 project(... VERSION) 保持一致，改动时两处同步
    return "0.1.0";
}

long long cppStandard()
{
#if defined(__cplusplus)
    return static_cast<long long>(__cplusplus);
#else
    return 0;
#endif
}

}  // namespace icp
