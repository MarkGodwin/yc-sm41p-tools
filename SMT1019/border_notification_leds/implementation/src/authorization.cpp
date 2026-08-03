#include "wallpanel_led/authorization.h"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace wallpanel_led {
namespace {
constexpr const char* kReleasePackage = "xyz.wallpanel.app";
constexpr const char* kDebugPackage = "xyz.wallpanel.app.debug";
}

bool isAuthorizedUid(uid_t uid, const std::string& packageListPath) {
    if (uid == 0) return true;

    std::ifstream packages(packageListPath);
    std::string line;
    while (std::getline(packages, line)) {
        std::istringstream fields(line);
        std::string packageName;
        std::string uidText;
        if (!(fields >> packageName >> uidText)) continue;
        if (packageName != kReleasePackage && packageName != kDebugPackage) continue;

        char* end = nullptr;
        errno = 0;
        const unsigned long parsed = std::strtoul(uidText.c_str(), &end, 10);
        if (errno == 0 && end != uidText.c_str() && *end == '\0' && parsed == uid) return true;
    }
    return false;
}

}  // namespace wallpanel_led
