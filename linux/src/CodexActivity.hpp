#pragma once

#include <cstring>
#include <string>
#include <string_view>
#include <glib-unix.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include "../../shared/CodexTurnState.hpp"

class CodexActivity {
public:
    CodexActivity() = default;
    CodexActivity(const CodexActivity&) = delete;
    CodexActivity& operator=(const CodexActivity&) = delete;
    ~CodexActivity() { stop(); }

    bool listen() {
        if (fd_ != -1) return true;
        const std::string path = std::string(g_get_user_runtime_dir()) + "/kurocat-codex.sock";
        sockaddr_un address{};
        if (path.size() >= sizeof(address.sun_path)) return false;
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);

        struct stat previous{};
        if (lstat(path.c_str(), &previous) == 0 &&
            (!S_ISSOCK(previous.st_mode) || previous.st_uid != getuid() || unlink(path.c_str()) != 0)) {
            return false;
        }
        fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd_ == -1) return false;
        if (bind(fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
            close(fd_);
            fd_ = -1;
            return false;
        }
        path_ = path;
        if (chmod(path_.c_str(), S_IRUSR | S_IWUSR) != 0) {
            stop();
            return false;
        }
        watch_ = g_unix_fd_add(fd_, G_IO_IN, +[](gint fd, GIOCondition, gpointer data) -> gboolean {
            auto& activity = *static_cast<CodexActivity*>(data);
            char buffer[CodexTurnState::MessageCapacity];
            for (int i = 0; i < 32; ++i) {
                const ssize_t size = recv(fd, buffer, sizeof(buffer), MSG_TRUNC);
                if (size < 0) break;
                if (size > 0 && size < static_cast<ssize_t>(sizeof(buffer))) {
                    activity.state_.receive(std::string_view(buffer, size), now());
                }
            }
            return G_SOURCE_CONTINUE;
        }, this);
        return true;
    }

    void stop() {
        if (watch_) g_source_remove(watch_);
        if (fd_ != -1) close(fd_);
        if (!path_.empty()) unlink(path_.c_str());
        watch_ = 0;
        fd_ = -1;
        path_.clear();
        state_ = {};
    }

    void preview() { state_.preview(now()); }
    CodexFrame frame() { return state_.frame(now()); }

private:
    static double now() { return g_get_monotonic_time() / 1e6; }

    int fd_ = -1;
    guint watch_ = 0;
    std::string path_;
    CodexTurnState state_;
};
