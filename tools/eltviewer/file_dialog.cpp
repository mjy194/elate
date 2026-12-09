#include "file_dialog.hpp"

#include <array>
#include <stdexcept>

#ifdef _WIN32
// clang-format off: the common dialog header uses Windows types.
#include <windows.h>
#include <commdlg.h>
// clang-format on
#else
#include <sys/wait.h>

#include <cstdio>
#include <string>
#endif

namespace elt::viewer {
    std::optional<std::filesystem::path> pick_bundle() {
#ifdef _WIN32
        std::array<wchar_t, 32768> path{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = GetActiveWindow();
        dialog.lpstrFilter = L"JSX sources and JS bundles\0*.jsx;*.js\0All files\0*.*\0";
        dialog.lpstrFile = path.data();
        dialog.nMaxFile = static_cast<DWORD>(path.size());
        dialog.lpstrTitle = L"Open trusted JSX source or JS bundle";
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&dialog))
            return std::filesystem::path(path.data());
        if (CommDlgExtendedError())
            throw std::runtime_error("Windows could not open the file dialog");
#else
        // Fixed command: no application content or user-provided path enters the shell.
        constexpr auto command =
            "if command -v zenity >/dev/null 2>&1; then "
            "exec zenity --file-selection --title='Open trusted JSX source or JS bundle' --file-filter='React preview "
            "| *.jsx *.js'; "
            "elif command -v kdialog >/dev/null 2>&1; then "
            "exec kdialog --getopenfilename . '*.jsx *.js|React preview' --title 'Open trusted JSX source or JS "
            "bundle'; "
            "else exit 127; fi";
        auto *pipe = popen(command, "r");
        if (!pipe)
            throw std::runtime_error("Could not launch a desktop file chooser");
        std::array<char, 4096> chunk{};
        std::string path;
        while (std::fgets(chunk.data(), static_cast<int>(chunk.size()), pipe) && path.size() < 32768)
            path += chunk.data();
        const auto status = pclose(pipe);
        if (status == -1 || !WIFEXITED(status))
            throw std::runtime_error("Desktop file chooser failed");
        if (WEXITSTATUS(status) == 127)
            throw std::runtime_error(
                "Install zenity or kdialog, or pass the JSX source or JS bundle as a command-line argument");
        if (WEXITSTATUS(status) != 0)
            return std::nullopt;
        if (!path.empty() && path.back() == '\n')
            path.pop_back();
        if (!path.empty() && path.size() < 32768)
            return std::filesystem::path(path);
#endif
        return std::nullopt;
    }
}  // namespace elt::viewer
