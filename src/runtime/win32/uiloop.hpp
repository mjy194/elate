#pragma once

#include <windows.h>

#include <exception>

#include "../uiloop.hpp"

namespace elt::runtime::win32 {
    bool has_callback_error() noexcept;
    void capture_callback_error(std::exception_ptr error) noexcept;
    void rethrow_callback_error();

#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
    inline constexpr UINT test_dpi_changed = WM_APP + 39;
    unsigned test_dpi_override() noexcept;
    void set_test_dpi_override(unsigned dpi) noexcept;
#endif

    class dpi_scope {
        public:
            dpi_scope() : _previous(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {}

            ~dpi_scope() {
                if (_previous)
                    SetThreadDpiAwarenessContext(_previous);
            }

            dpi_scope(const dpi_scope &) = delete;
            dpi_scope &operator=(const dpi_scope &) = delete;

        private:
            DPI_AWARENESS_CONTEXT _previous;
    };

    class uiloop final : public uiloop_backend {
        public:
            uiloop();
            ~uiloop() override;
            uiloop(const uiloop &) = delete;
            uiloop &operator=(const uiloop &) = delete;

            pump_result pump(std::size_t budget) override;
            void wait(wait_delay) override;
            void wake() override;

        private:
            dpi_scope _dpi;
            HANDLE _wakeup;
    };
}  // namespace elt::runtime::win32
