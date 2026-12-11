#include "file_dialog.hpp"

#include <array>
#include <stdexcept>

#ifdef _WIN32
// clang-format off: the common dialog header uses Windows types.
#include <windows.h>
#include <commdlg.h>
// clang-format on

namespace elt::viewer {
    std::optional<std::filesystem::path> pick_bundle(const std::filesystem::path &) {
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
        return std::nullopt;
    }
}  // namespace elt::viewer
#endif
