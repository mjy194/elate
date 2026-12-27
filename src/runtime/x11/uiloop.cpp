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
    uiloop::uiloop() : _wakeup(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {
        if (_wakeup < 0)
            throw std::runtime_error("could not create X11 pump wake fd");
    }

    uiloop::~uiloop() {
        close(_wakeup);
    }

    void uiloop::attach(source entry) {
        _sources.push_back(std::move(entry));
    }

    pump_result uiloop::pump(std::size_t budget) {
        std::size_t idle = 0;
        while (budget && idle < _sources.size()) {
            const auto &entry = _sources.front();
            if (!entry.active()) {
                _sources.pop_front();
                continue;
            }
            // Rotate before dispatch: callbacks may append sources without moving the running handler.
            _sources.splice(_sources.end(), _sources, _sources.begin());
            auto *display = entry._window.display();
            if (!XPending(display)) {
                ++idle;
                continue;
            }
            idle = 0;
            XEvent event{};
            XNextEvent(display, &event);
            entry._window.dispatch(event, entry._dispatch);
            --budget;
        }
        return {budget == 0, std::nullopt};
    }

    void uiloop::wait(wait_delay delay) {
        _sources.remove_if([](const source &entry) {
            return !entry.active();
        });
        _fds.resize(_sources.size() + 1);
        std::size_t count = 0;
        _fds[count++] = {_wakeup, POLLIN, 0};
        for (const auto &entry : _sources) {
            auto *display = entry._window.display();
            // Xlib can already hold events even when the server fd is no longer readable.
            if (XPending(display))
                return;
            _fds[count++] = {ConnectionNumber(display), POLLIN, 0};
        }
        const auto timeout = delay ? static_cast<int>(std::clamp<long long>(delay->count(), 0, INT_MAX)) : -1;
        if (poll(_fds.data(), count, timeout) < 0) {
            if (errno == EINTR)
                return;
            throw std::runtime_error("X11 event wait failed");
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (_fds[i].revents & (POLLERR | POLLHUP | POLLNVAL))
                throw std::runtime_error("X11 event source disconnected");
        }
        if (_fds[0].revents & POLLIN) {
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
