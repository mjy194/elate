#include <windows.h>

#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <win32/uiloop.hpp>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        using namespace std::chrono_literals;

        constexpr wchar_t file_dialog_title[] = L"Open trusted JSX source or JS bundle";
        constexpr wchar_t swatch_class_name[] = L"ElateTestColorSwatch";

        void wait_until(const auto &ready, const char *error, std::chrono::milliseconds timeout = 5000ms) {
            const auto deadline = std::chrono::steady_clock::now() + timeout;
            do {
                if (ready())
                    return;
                std::this_thread::sleep_for(20ms);
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error(error);
        }

        HWND find(std::string_view title) {
            const std::string name(title);
            const auto window = FindWindowA("ElateNativeWindow", name.c_str());
            if (!window)
                throw std::runtime_error("Win32 test window not found");
            return window;
        }

        std::wstring quote_arg(const std::wstring &arg) {
            std::wstring out;
            out.push_back(L'"');
            std::size_t backslashes = 0;
            for (const wchar_t ch : arg) {
                if (ch == L'\\') {
                    ++backslashes;
                } else if (ch == L'"') {
                    out.append(backslashes * 2 + 1, L'\\');
                    out.push_back(L'"');
                    backslashes = 0;
                } else {
                    if (backslashes) {
                        out.append(backslashes, L'\\');
                        backslashes = 0;
                    }
                    out.push_back(ch);
                }
            }
            if (backslashes)
                out.append(backslashes * 2, L'\\');
            out.push_back(L'"');
            return out;
        }

        HWND find_file_dialog(DWORD owner_pid) {
            struct query {
                    DWORD _pid;
                    HWND _found{nullptr};
            } state{owner_pid};

            EnumWindows(
                [](HWND hwnd, LPARAM lp) -> BOOL {
                    auto *ctx = reinterpret_cast<query *>(lp);
                    DWORD pid = 0;
                    GetWindowThreadProcessId(hwnd, &pid);
                    if (pid != ctx->_pid || !IsWindowVisible(hwnd))
                        return TRUE;
                    wchar_t cls[64]{};
                    if (!GetClassNameW(hwnd, cls, 64) || std::wcscmp(cls, L"#32770") != 0)
                        return TRUE;
                    wchar_t title[128]{};
                    if (GetWindowTextW(hwnd, title, 128) && std::wcscmp(title, file_dialog_title) == 0) {
                        ctx->_found = hwnd;
                        return FALSE;
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&state));
            return state._found;
        }

        HWND find_filename_edit(HWND dlg) {
            if (const auto combo_ex = GetDlgItem(dlg, 1148)) {
                const auto combo = FindWindowExW(combo_ex, nullptr, L"ComboBox", nullptr);
                if (const auto edit = FindWindowExW(combo ? combo : combo_ex, nullptr, L"Edit", nullptr))
                    return edit;
            }
            return GetDlgItem(dlg, 1152);
        }

        void send_ctrl_key(WORD vk) {
            INPUT inputs[4]{};
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki.wVk = VK_CONTROL;
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki.wVk = vk;
            inputs[2].type = INPUT_KEYBOARD;
            inputs[2].ki.wVk = vk;
            inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
            inputs[3].type = INPUT_KEYBOARD;
            inputs[3].ki.wVk = VK_CONTROL;
            inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
            if (SendInput(4, inputs, sizeof(INPUT)) != 4)
                throw std::runtime_error("could not send Win32 shortcut key");
        }
    }  // namespace

    struct dpi_override::state {
            unsigned _previous_dpi{0};
            bool _had_env{false};
            std::wstring _previous_env;
    };

    dpi_override::dpi_override() : _state(std::make_unique<state>()) {
#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
        _state->_previous_dpi = runtime::win32::test_dpi_override();
        wchar_t buffer[32]{};
        const DWORD len = GetEnvironmentVariableW(L"ELATE_TEST_DPI", buffer, 32);
        if (len > 0 && len < 32) {
            _state->_had_env = true;
            _state->_previous_env.assign(buffer, len);
        }
#endif
    }

    dpi_override::~dpi_override() {
#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
        if (!_state)
            return;
        runtime::win32::set_test_dpi_override(_state->_previous_dpi);
        SetEnvironmentVariableW(L"ELATE_TEST_DPI", _state->_had_env ? _state->_previous_env.c_str() : nullptr);
#endif
    }

    bool dpi_override::active() const noexcept {
#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
        return _state != nullptr;
#else
        return false;
#endif
    }

    void dpi_override::set_dpi(int dpi) {
#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
        if (!active() || dpi <= 0)
            return;
        runtime::win32::set_test_dpi_override(static_cast<unsigned>(dpi));
        const std::wstring env_value = std::to_wstring(dpi);
        SetEnvironmentVariableW(L"ELATE_TEST_DPI", env_value.c_str());
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND hwnd, LPARAM lp) -> BOOL {
                wchar_t cls[64]{};
                if (!GetClassNameW(hwnd, cls, 64) || std::wcscmp(cls, L"ElateNativeWindow") != 0)
                    return TRUE;
                RECT rect{};
                if (GetWindowRect(hwnd, &rect)) {
                    const auto next_dpi = static_cast<WORD>(lp);
                    SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(next_dpi, next_dpi), reinterpret_cast<LPARAM>(&rect));
                }
                return TRUE;
            },
            static_cast<LPARAM>(dpi));
#else
        static_cast<void>(dpi);
#endif
    }

    struct child_process::state {
            HANDLE _process{nullptr};
    };

    child_process::child_process(const std::filesystem::path &executable, const std::filesystem::path &argument)
        : _state(std::make_unique<state>()) {
        const std::wstring exe = executable.wstring();
        std::wstring cmdline = quote_arg(exe) + L" " + quote_arg(argument.wstring());
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION info{};
        if (!CreateProcessW(exe.c_str(), cmdline.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &info))
            throw std::runtime_error("could not start Win32 child process");
        CloseHandle(info.hThread);
        _state->_process = info.hProcess;
    }

    child_process::~child_process() {
        if (!_state || !_state->_process)
            return;
        TerminateProcess(_state->_process, 1);
        WaitForSingleObject(_state->_process, 5000);
        CloseHandle(_state->_process);
        _state->_process = nullptr;
    }

    int child_process::wait_exit() {
        if (!_state || !_state->_process)
            throw std::runtime_error("Win32 child process is not running");
        const DWORD wait = WaitForSingleObject(_state->_process, 10000);
        if (wait != WAIT_OBJECT_0)
            throw std::runtime_error("could not wait for Viewer to close");
        DWORD exit_code = 1;
        if (!GetExitCodeProcess(_state->_process, &exit_code))
            throw std::runtime_error("could not query Viewer exit code");
        CloseHandle(_state->_process);
        _state->_process = nullptr;
        return static_cast<int>(exit_code);
    }

    void open_file_dialog(std::string_view owner_title, const std::filesystem::path &path) {
        const auto owner = find(owner_title);
        DWORD owner_pid = 0;
        GetWindowThreadProcessId(owner, &owner_pid);
        AllowSetForegroundWindow(owner_pid);
        SetForegroundWindow(owner);
        send_ctrl_key('O');
        HWND dlg = nullptr;
        wait_until(
            [&] {
                return (dlg = find_file_dialog(owner_pid)) != nullptr;
            },
            "picker was not mapped");
        if (path.empty()) {
            PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
        } else {
            HWND edit = nullptr;
            wait_until(
                [&] {
                    return (edit = find_filename_edit(dlg)) != nullptr;
                },
                "picker filename input was not found");
            const std::wstring full = path.wstring();
            SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(full.c_str()));
            const auto ok = GetDlgItem(dlg, IDOK);
            PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(ok));
        }
        wait_until(
            [&] {
                return find_file_dialog(owner_pid) == nullptr;
            },
            "picker did not close");
    }

    struct color_swatch_target::state {
            struct window_data {
                    HBRUSH _brush{nullptr};
                    state *_owner{nullptr};
            };

            elt::rect _outer{};
            HWND _target{nullptr};
            HWND _child{nullptr};
            window_data _target_data{};
            window_data _child_data{};
            int _presses{0};
            int _releases{0};

            void pump_messages() const {
                MSG msg{};
                for (HWND hwnd : {_target, _child}) {
                    while (hwnd && PeekMessageW(&msg, hwnd, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                }
            }

            static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept {
                if (msg == WM_NCCREATE) {
                    const auto *cs = reinterpret_cast<const CREATESTRUCTW *>(lp);
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
                    return DefWindowProcW(hwnd, msg, wp, lp);
                }
                auto *data = reinterpret_cast<window_data *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
                if (!data)
                    return DefWindowProcW(hwnd, msg, wp, lp);
                switch (msg) {
                    case WM_MOUSEACTIVATE:
                        return MA_NOACTIVATE;
                    case WM_ERASEBKGND:
                        return 1;
                    case WM_PAINT: {
                        PAINTSTRUCT ps{};
                        if (const auto dc = BeginPaint(hwnd, &ps)) {
                            FillRect(dc, &ps.rcPaint, data->_brush);
                            EndPaint(hwnd, &ps);
                        }
                        return 0;
                    }
                    case WM_LBUTTONDOWN:
                    case WM_RBUTTONDOWN:
                        if (data->_owner)
                            ++data->_owner->_presses;
                        return 0;
                    case WM_LBUTTONUP:
                    case WM_RBUTTONUP:
                        if (data->_owner)
                            ++data->_owner->_releases;
                        return 0;
                    default:
                        return DefWindowProcW(hwnd, msg, wp, lp);
                }
            }
    };

    color_swatch_target::color_swatch_target(elt::rect outer, gfx::color outer_color, elt::rect inner,
                                             gfx::color inner_color)
        : _state(std::make_unique<state>()) {
        _state->_outer = outer;
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = state::proc;
        wc.hInstance = instance;
        wc.lpszClassName = swatch_class_name;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            throw std::runtime_error("could not register Win32 swatch window class");
        _state->_target_data._brush = CreateSolidBrush(RGB(outer_color._red, outer_color._green, outer_color._blue));
        _state->_target_data._owner = _state.get();
        _state->_child_data._brush = CreateSolidBrush(RGB(inner_color._red, inner_color._green, inner_color._blue));
        _state->_child_data._owner = _state.get();
        if (!_state->_target_data._brush || !_state->_child_data._brush)
            throw std::runtime_error("could not create Win32 swatch brushes");
        _state->_target = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, swatch_class_name, L"", WS_POPUP,
                                          outer._left, outer._top, outer.width(), outer.height(), nullptr, nullptr,
                                          instance, &_state->_target_data);
        if (!_state->_target)
            throw std::runtime_error("could not create Win32 swatch target window");
        _state->_child = CreateWindowExW(0, swatch_class_name, L"", WS_CHILD | WS_VISIBLE, inner._left, inner._top,
                                         inner.width(), inner.height(), _state->_target, nullptr, instance,
                                         &_state->_child_data);
        if (!_state->_child)
            throw std::runtime_error("could not create Win32 swatch child window");
        ShowWindow(_state->_target, SW_SHOWNOACTIVATE);
        UpdateWindow(_state->_target);
        UpdateWindow(_state->_child);
        GdiFlush();
    }

    color_swatch_target::~color_swatch_target() {
        if (!_state)
            return;
        if (_state->_child)
            DestroyWindow(_state->_child);
        if (_state->_target)
            DestroyWindow(_state->_target);
        if (_state->_child_data._brush)
            DeleteObject(_state->_child_data._brush);
        if (_state->_target_data._brush)
            DeleteObject(_state->_target_data._brush);
    }

    void color_swatch_target::click(int x, int y, mouse_button button) {
        if (!SetCursorPos(x, y))
            throw std::runtime_error("could not position Win32 test cursor");
        INPUT inputs[2]{};
        inputs[0].type = INPUT_MOUSE;
        inputs[0].mi.dwFlags = button == mouse_button::left ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_RIGHTDOWN;
        inputs[1].type = INPUT_MOUSE;
        inputs[1].mi.dwFlags = button == mouse_button::left ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_RIGHTUP;
        if (SendInput(2, inputs, sizeof(INPUT)) != 2)
            throw std::runtime_error("could not inject Win32 test click");
    }

    void color_swatch_target::press_escape() {
        INPUT inputs[2]{};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wVk = VK_ESCAPE;
        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wVk = VK_ESCAPE;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        if (SendInput(2, inputs, sizeof(INPUT)) != 2)
            throw std::runtime_error("could not inject Win32 Escape key");
    }

    bool color_swatch_target::input_captured() const {
        const auto surface = FindWindowW(L"ElatePixelPickSurface", nullptr);
        if (!surface || !IsWindowVisible(surface))
            return false;
        if ((GetWindowLongPtrW(surface, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0)
            return false;
        const POINT probe{_state->_outer._left + 10, _state->_outer._top + 10};
        return WindowFromPoint(probe) == surface;
    }

    bool color_swatch_target::click_leaked() {
        _state->pump_messages();
        return _state->_presses > 0 || _state->_releases > 0;
    }

    void color_swatch_target::verify_fail_closed(wnd &window) {
        SetCapture(_state->_target);
        const bool armed = window.pick_screen_color();
        const bool leaked = FindWindowW(L"ElatePixelPickSurface", nullptr) != nullptr;
        ReleaseCapture();
        if (armed)
            throw std::runtime_error("should not claim to have armed");
        if (leaked)
            throw std::runtime_error("partial pick surface leaked");
        if (!window.can_pick_screen_color())
            throw std::runtime_error("Win32 window should support screen color picking");
    }

    bool color_swatch_target::capture_released() const {
        return FindWindowW(L"ElatePixelPickSurface", nullptr) == nullptr && GetCapture() == nullptr;
    }

    bool color_swatch_target::received_click() {
        const auto deadline = std::chrono::steady_clock::now() + 2000ms;
        do {
            _state->pump_messages();
            if (_state->_presses > 0 && _state->_releases > 0)
                return true;
            std::this_thread::sleep_for(10ms);
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    void verify_decor(std::string_view title, ui::wnd_decor decor) {
        const auto window = find(title);
        const auto style = GetWindowLongPtrW(window, GWL_STYLE);
        if (((style & WS_CAPTION) == WS_CAPTION) != (decor == ui::wnd_decor::system))
            throw std::runtime_error("Win32 caption does not match the requested decorations");
        if (decor == ui::wnd_decor::custom) {
            RECT outer{};
            POINT origin{};
            if (!GetWindowRect(window, &outer) || !ClientToScreen(window, &origin) || origin.y != outer.top)
                throw std::runtime_error("Win32 reserved space for a second caption");
        }
    }

    void button(std::string_view title, bool down, int x, int y) {
        if (!PostMessageW(find(title), down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, MAKELPARAM(x, y)))
            throw std::runtime_error("failed to send Win32 test input");
    }

    void key(std::string_view title, core::input::key_code key, bool down, bool repeat) {
        using core::input::key_code;
        const WPARAM vk = key == key_code::tab ? VK_TAB : key == key_code::enter ? VK_RETURN : VK_SPACE;
        const auto scan = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
        const auto flags = 1ul | (scan << 16) | (repeat || !down ? 1ul << 30 : 0) | (!down ? 1ul << 31 : 0);
        if (!PostMessageW(find(title), down ? WM_KEYDOWN : WM_KEYUP, vk, static_cast<LPARAM>(flags)))
            throw std::runtime_error("could not request Win32 key event");
    }

    void damage(std::string_view title) {
        if (!RedrawWindow(find(title), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE))
            throw std::runtime_error("could not request Win32 exposure repaint");
    }

    void resize(std::string_view title, int width, int height) {
        const auto window = find(title);
        RECT outer{}, client{};
        if (!GetWindowRect(window, &outer) || !GetClientRect(window, &client) ||
            !SetWindowPos(window, nullptr, 0, 0, width + outer.right - outer.left - client.right,
                          height + outer.bottom - outer.top - client.bottom,
                          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
            throw std::runtime_error("failed to resize the Win32 test window");
    }

    void close(std::string_view title) {
        // Post the same close message as the system caption.
        if (!PostMessageW(find(title), WM_CLOSE, 0, 0))
            throw std::runtime_error("failed to request native Win32 close");
    }

    bool viewable(std::string_view title) {
        try {
            return IsWindowVisible(find(title)) != FALSE;
        } catch (const std::runtime_error &) {
            return false;
        }
    }

    bool pixel(std::string_view title, int x, int y, gfx::color expected) {
        const auto window = find(title);
        RECT area{};
        GetClientRect(window, &area);
        const auto screen = GetDC(window);
        if (!screen)
            return false;
        const auto dc = CreateCompatibleDC(screen);
        const auto bitmap = dc ? CreateCompatibleBitmap(screen, area.right, area.bottom) : nullptr;
        const auto previous = bitmap ? SelectObject(dc, bitmap) : nullptr;
        COLORREF color = CLR_INVALID;
        if (previous && previous != HGDI_ERROR) {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            if (pid == GetCurrentProcessId()) {
                SendMessageW(window, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                color = GetPixel(dc, x, y);
            } else if (PrintWindow(window, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT) ||
                       PrintWindow(window, dc, PW_CLIENTONLY)) {
                color = GetPixel(dc, x, y);
            } else {
                color = GetPixel(screen, x, y);
            }
            SelectObject(dc, previous);
        }
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        ReleaseDC(window, screen);
        return color == RGB(expected._red, expected._green, expected._blue);
    }

}  // namespace elt::test::desktop
