#include "win32/uiloop.hpp"

#include <algorithm>
#include <stdexcept>

namespace elt::runtime::win32 {
    uiloop::uiloop() : _wakeup(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
        if (!_wakeup)
            throw std::runtime_error("could not create Win32 pump wake event");
    }

    uiloop::~uiloop() {
        CloseHandle(_wakeup);
    }

    pump_result uiloop::pump(std::size_t budget) {
        MSG msg{};
        for (std::size_t i = 0; i < budget; ++i) {
            if (!PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                return {};
            if (msg.message == WM_QUIT)
                return {false, static_cast<int>(msg.wParam)};
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return {true, std::nullopt};
    }

    void uiloop::wait(wait_delay delay) {
        const auto timeout = delay ? static_cast<DWORD>(std::clamp(*delay, std::chrono::milliseconds::zero(),
                                                                   std::chrono::milliseconds{INFINITE - 1u})
                                                            .count())
                                   : INFINITE;
        if (MsgWaitForMultipleObjectsEx(1, &_wakeup, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
            throw std::runtime_error("Win32 message wait failed");
    }

    void uiloop::wake() {
        if (!SetEvent(_wakeup))
            throw std::runtime_error("Win32 pump wake failed");
    }
}  // namespace elt::runtime::win32
