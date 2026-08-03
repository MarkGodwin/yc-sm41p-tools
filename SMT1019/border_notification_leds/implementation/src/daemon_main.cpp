#include "wallpanel_led/authorization.h"
#include "wallpanel_led/controller.h"
#include "wallpanel_led/led_device.h"
#include "wallpanel_led/protocol.h"

#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace {

std::atomic<bool> gRunning{true};

void logMessage(bool error, const std::string& message) {
#ifdef __ANDROID__
    __android_log_write(error ? ANDROID_LOG_ERROR : ANDROID_LOG_INFO, "wallpanel-ledd", message.c_str());
#else
    dprintf(error ? STDERR_FILENO : STDOUT_FILENO, "wallpanel-ledd: %s\n", message.c_str());
#endif
}

void signalHandler(int) { gRunning = false; }

bool writeAll(int fd, const std::string& response) {
    size_t written = 0;
    while (written < response.size()) {
        const ssize_t count = write(fd, response.data() + written, response.size() - written);
        if (count > 0) {
            written += static_cast<size_t>(count);
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

bool readRequest(int fd, std::string* request) {
    request->clear();
    while (request->size() <= wallpanel_led::kMaximumRequestBytes) {
        char byte = '\0';
        const ssize_t count = read(fd, &byte, 1);
        if (count == 1) {
            if (byte == '\n') return !request->empty();
            request->push_back(byte);
            continue;
        }
        if (count < 0 && errno == EINTR) continue;
        return false;
    }
    return false;
}

void handleClient(int clientFd, wallpanel_led::LedController& controller) {
    const struct timeval timeout {2, 0};
    setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct ucred credentials {};
    socklen_t credentialsLength = sizeof(credentials);
    if (getsockopt(clientFd, SOL_SOCKET, SO_PEERCRED, &credentials, &credentialsLength) != 0 ||
        credentialsLength != sizeof(credentials)) {
        logMessage(true, std::string("SO_PEERCRED failed: ") + std::strerror(errno));
        writeAll(clientFd, wallpanel_led::errorResponse(wallpanel_led::ProtocolError::kUnauthorized));
        return;
    }

    const bool authorized = wallpanel_led::isAuthorizedUid(credentials.uid);
    if (!authorized) {
        logMessage(true, "rejected client uid " + std::to_string(credentials.uid));
        writeAll(clientFd, wallpanel_led::errorResponse(wallpanel_led::ProtocolError::kUnauthorized));
        return;
    }

    std::string request;
    if (!readRequest(clientFd, &request)) {
        writeAll(clientFd, wallpanel_led::errorResponse(wallpanel_led::ProtocolError::kBadRequest));
        return;
    }
    const std::string response = wallpanel_led::processRequest(request, true, controller);
    if (response == "ERR IO\n") {
        logMessage(true, "LED ioctl failed while processing " + request + ": " + controller.lastError());
    }
    writeAll(clientFd, response);
}

}  // namespace

int main() {
    const char* socketValue = std::getenv("ANDROID_SOCKET_wallpanel_led");
    if (socketValue == nullptr || *socketValue == '\0') {
        logMessage(true, "ANDROID_SOCKET_wallpanel_led is not set; socket must be created by init");
        return 1;
    }
    char* end = nullptr;
    errno = 0;
    const long parsedFd = std::strtol(socketValue, &end, 10);
    if (errno != 0 || end == socketValue || *end != '\0' || parsedFd < 0) {
        logMessage(true, "ANDROID_SOCKET_wallpanel_led is invalid");
        return 1;
    }
    const int serverFd = static_cast<int>(parsedFd);
    if (listen(serverFd, 8) != 0) {
        logMessage(true, std::string("listen failed: ") + std::strerror(errno));
        return 1;
    }

    struct sigaction action {};
    action.sa_handler = signalHandler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);
    signal(SIGPIPE, SIG_IGN);

    wallpanel_led::LedDevice device;
    wallpanel_led::LedController controller(device);
    const auto initialization = controller.initialize();
    if (!initialization.ok()) {
        logMessage(true, "LED startup off failed: " + initialization.detail);
    } else {
        logMessage(false, "ready; /dev/ledjni opened and LEDs set off");
    }

    while (gRunning) {
        struct pollfd pollFd {serverFd, POLLIN, 0};
        const int ready = poll(&pollFd, 1, 1000);
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0) {
            logMessage(true, std::string("poll failed: ") + std::strerror(errno));
            return 1;
        }
        if (ready == 0 || !(pollFd.revents & POLLIN)) continue;

        const int clientFd = accept4(serverFd, nullptr, nullptr, SOCK_CLOEXEC);
        if (clientFd < 0) {
            if (errno != EINTR) logMessage(true, std::string("accept failed: ") + std::strerror(errno));
            continue;
        }
        handleClient(clientFd, controller);
        close(clientFd);
    }
    logMessage(false, "clean shutdown; setting LEDs off");
    return 0;
}
