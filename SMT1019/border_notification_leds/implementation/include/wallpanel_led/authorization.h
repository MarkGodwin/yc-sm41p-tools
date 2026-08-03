#pragma once

#include <sys/types.h>

#include <string>

namespace wallpanel_led {

bool isAuthorizedUid(uid_t uid, const std::string& packageListPath = "/data/system/packages.list");

}  // namespace wallpanel_led
