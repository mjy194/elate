#include "x11/uiloop.hpp"

#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <stdexcept>
#include <utility>

namespace elt::runtime::x11 {
    uiloop::uiloop(Display *display, handler dispatch)
        : _display(display), _dispatch(std::move(dispatch)), _wakeup(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {
        if (_wakeup < 0)
            throw std::runtime_error("could not create X11 pump wake fd");
    }

    uiloop::~uiloop() {
        close(_wakeup);
    }

    pump_result uiloop::pump(std::size_t budget) {
        for (std::size_t i = 0; i < budget; ++i) {
            if (!XPending(_display))
                return {};
            XEvent event{};
            XNextEvent(_display, &event);
            if (!_dispatch(event))
                return {};
        }
        return {true, std::nullopt};
    }

    void uiloop::wait(wait_delay delay) {
        // Xlib can already hold events even when the server fd is no longer readable.
        if (XPending(_display))
            return;
        const auto timeout = delay ? static_cast<int>(std::clamp<long long>(delay->count(), 0, INT_MAX)) : -1;
        pollfd fds[]{{ConnectionNumber(_display), POLLIN, 0}, {_wakeup, POLLIN, 0}};
        if (poll(fds, 2, timeout) < 0) {
            if (errno == EINTR)
                return;
            throw std::runtime_error("X11 event wait failed");
        }
        if ((fds[0].revents | fds[1].revents) & (POLLERR | POLLHUP | POLLNVAL))
            throw std::runtime_error("X11 event source disconnected");
        if (fds[1].revents & POLLIN) {
            eventfd_t value{};
            if (eventfd_read(_wakeup, &value) < 0 && errno != EINTR && errno != EAGAIN)
                throw std::runtime_error("X11 pump wake read failed");
        }
    }

    void uiloop::wake() {
        while (eventfd_write(_wakeup, 1) < 0) {
            if (errno == EAGAIN)
                return;  // Already signaled.
            if (errno != EINTR)
                throw std::runtime_error("X11 pump wake failed");
        }
    }
}  // namespace elt::runtime::x11
