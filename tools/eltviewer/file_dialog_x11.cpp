#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "file_dialog.hpp"

namespace elt::viewer {
    namespace {
        namespace fs = std::filesystem;
        constexpr int margin = 16;
        constexpr int row_h = 25;
        constexpr int list_top = 101;
        constexpr std::size_t path_limit = 32768;

        bool preview_file(const fs::path &path) {
            auto ext = path.extension().native();
            for (auto &ch : ext)
                if (ch >= 'A' && ch <= 'Z')
                    ch += 'a' - 'A';
            return ext == ".jsx" || ext == ".js";
        }

        fs::path initial_dir(const fs::path &current) {
            std::error_code err;
            if (!current.empty()) {
                const auto parent = fs::absolute(current, err).parent_path();
                if (!err && fs::is_directory(parent, err))
                    return parent;
            }
            const auto cwd = fs::current_path(err);
            if (!err)
                return cwd;
            if (const auto *home = std::getenv("HOME"); home && fs::is_directory(home, err))
                return home;
            throw std::runtime_error("Cannot find the starting folder");
        }

        std::string label(std::string_view text) {
            std::string out(text);
            for (auto &ch : out)
                if (static_cast<unsigned char>(ch) < 32 || ch == 127)
                    ch = '?';
            return out;
        }

        bool continuation(char ch) {
            return (static_cast<unsigned char>(ch) & 0xc0) == 0x80;
        }

        struct item {
                fs::path _path;
                std::string _name;
                bool _dir{};
        };

        class dialog {
            public:
                explicit dialog(const fs::path &current) : _display(XOpenDisplay(nullptr), XCloseDisplay) {
                    if (!_display)
                        throw std::runtime_error("Cannot open an X11 display for the file picker");
                    auto *d = _display.get();
                    const auto screen = DefaultScreen(d);
                    const auto root = RootWindow(d, screen);
                    int revert{};
                    XGetInputFocus(d, &_owner, &revert);
                    if (_owner == None || _owner == PointerRoot || _owner == root)
                        _owner = None;

                    _w = std::clamp(DisplayWidth(d, screen) - 64, 520, 680);
                    _h = std::clamp(DisplayHeight(d, screen) - 64, 340, 520);
                    _win = XCreateSimpleWindow(d, root, (DisplayWidth(d, screen) - _w) / 2,
                                               (DisplayHeight(d, screen) - _h) / 2, _w, _h, 0, BlackPixel(d, screen),
                                               WhitePixel(d, screen));
                    XStoreName(d, _win, "Open React preview");
                    if (_owner != None)
                        XSetTransientForHint(d, _win, _owner);
                    XSizeHints hints{};
                    hints.flags = PMinSize;
                    hints.min_width = 520;
                    hints.min_height = 340;
                    XSetWMNormalHints(d, _win, &hints);
                    _close = XInternAtom(d, "WM_DELETE_WINDOW", False);
                    _protocols = XInternAtom(d, "WM_PROTOCOLS", False);
                    XSetWMProtocols(d, _win, &_close, 1);
                    set_atom("_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_DIALOG");
                    set_atom("_NET_WM_STATE", "_NET_WM_STATE_MODAL");
                    _clipboard = XInternAtom(d, "CLIPBOARD", False);
                    _utf8 = XInternAtom(d, "UTF8_STRING", False);
                    _paste = XInternAtom(d, "_ELATE_PICKER_PASTE", False);
                    XSelectInput(d, _win,
                                 ExposureMask | StructureNotifyMask | KeyPressMask | ButtonPressMask | FocusChangeMask);

                    _gc = XCreateGC(d, _win, 0, nullptr);
                    _back = color("#f4f6fb", WhitePixel(d, screen));
                    _white = WhitePixel(d, screen);
                    _ink = color("#212634", BlackPixel(d, screen));
                    _muted = color("#5c6374", _ink);
                    _edge = color("#cbd1df", _muted);
                    _blue = color("#244ea8", _ink);
                    _selection = color("#d9e6ff", _back);
                    _error = color("#a2192d", _ink);
                    char **missing{};
                    int missing_count{};
                    char *fallback{};
                    _font = XCreateFontSet(d, "-misc-fixed-medium-r-normal--14-*-*-*-*-*-*-*", &missing, &missing_count,
                                           &fallback);
                    if (missing)
                        XFreeStringList(missing);
                    _im = XOpenIM(d, nullptr, nullptr, nullptr);
                    if (_im)
                        _ic = XCreateIC(_im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, _win,
                                        XNFocusWindow, _win, nullptr);
                    enter(initial_dir(current));
                }

                ~dialog() {
                    auto *d = _display.get();
                    if (_ic)
                        XDestroyIC(_ic);
                    if (_im)
                        XCloseIM(_im);
                    if (_font)
                        XFreeFontSet(d, _font);
                    if (_gc)
                        XFreeGC(d, _gc);
                    Window focused{};
                    int revert{};
                    XGetInputFocus(d, &focused, &revert);
                    if (_win != None) {
                        if (focused == _win && _owner != None)
                            XSetInputFocus(d, _owner, RevertToParent, CurrentTime);
                        XDestroyWindow(d, _win);
                    }
                }

                std::optional<fs::path> run() {
                    auto *d = _display.get();
                    XMapRaised(d, _win);
                    while (!_finished) {
                        XEvent event{};
                        XNextEvent(d, &event);
                        if (_ic && XFilterEvent(&event, None))
                            continue;
                        switch (event.type) {
                            case MapNotify:
                                XSetInputFocus(d, _win, RevertToParent, CurrentTime);
                                break;
                            case Expose:
                                if (!event.xexpose.count)
                                    draw();
                                break;
                            case ConfigureNotify:
                                _w = std::max(event.xconfigure.width, 520);
                                _h = std::max(event.xconfigure.height, 340);
                                reveal();
                                draw();
                                break;
                            case KeyPress:
                                key(event.xkey);
                                draw();
                                break;
                            case ButtonPress:
                                mouse(event.xbutton);
                                draw();
                                break;
                            case FocusIn:
                                if (_ic)
                                    XSetICFocus(_ic);
                                break;
                            case FocusOut:
                                if (_ic)
                                    XUnsetICFocus(_ic);
                                break;
                            case SelectionNotify:
                                paste(event.xselection);
                                draw();
                                break;
                            case DestroyNotify:
                                if (event.xdestroywindow.window == _win) {
                                    _win = None;
                                    _finished = true;
                                }
                                break;
                            case ClientMessage:
                                if (event.xclient.message_type == _protocols &&
                                    event.xclient.data.l[0] == static_cast<long>(_close))
                                    _finished = true;
                                break;
                        }
                    }
                    return std::move(_result);
                }

            private:
                void set_atom(const char *property, const char *value) {
                    auto *d = _display.get();
                    const auto prop = XInternAtom(d, property, False);
                    const auto atom = XInternAtom(d, value, False);
                    XChangeProperty(d, _win, prop, XA_ATOM, 32, PropModeReplace,
                                    reinterpret_cast<const unsigned char *>(&atom), 1);
                }

                unsigned long color(const char *value, unsigned long fallback) const {
                    auto *d = _display.get();
                    XColor actual{}, exact{};
                    if (XAllocNamedColor(d, DefaultColormap(d, DefaultScreen(d)), value, &actual, &exact))
                        return actual.pixel;
                    return fallback;
                }

                void rect(int x, int y, int w, int h, unsigned long color) const {
                    auto *d = _display.get();
                    XSetForeground(d, _gc, color);
                    XFillRectangle(d, _win, _gc, x, y, static_cast<unsigned>(w), static_cast<unsigned>(h));
                }

                int width(std::string_view text) const {
                    if (text.empty())
                        return 0;
                    if (_font)
                        return Xutf8TextEscapement(_font, text.data(), static_cast<int>(text.size()));
                    return static_cast<int>(text.size()) * 7;
                }

                void text(int x, int y, std::string_view raw, unsigned long color, int available) const {
                    auto *d = _display.get();
                    const auto printable = label(raw);
                    auto fitted = std::string_view(printable);
                    if (fitted.size() > 1024) {
                        std::size_t cut = 1024;
                        while (cut && continuation(printable[cut]))
                            --cut;
                        fitted = fitted.substr(0, cut);
                    }
                    while (!fitted.empty() && width(fitted) > available) {
                        do
                            fitted.remove_suffix(1);
                        while (!fitted.empty() && continuation(printable[fitted.size()]));
                    }
                    if (fitted.empty())
                        return;
                    XSetForeground(d, _gc, color);
                    if (_font)
                        Xutf8DrawString(d, _win, _font, _gc, x, y, fitted.data(), static_cast<int>(fitted.size()));
                    else
                        XDrawString(d, _win, _gc, x, y, fitted.data(), static_cast<int>(fitted.size()));
                }

                int rows() const {
                    return std::max(1, (_h - list_top - 82) / row_h);
                }

                int first_max() const {
                    return std::max(0, static_cast<int>(_items.size()) - rows());
                }

                void reveal() {
                    if (_selected >= 0) {
                        if (_selected < _first)
                            _first = _selected;
                        else if (_selected >= _first + rows())
                            _first = _selected - rows() + 1;
                    }
                    _first = std::clamp(_first, 0, first_max());
                }

                void draw() const {
                    rect(0, 0, _w, _h, _back);
                    text(margin, 26, "Open React preview", _ink, _w - margin * 2);
                    rect(margin, 41, _w - margin * 2, 33, _path_focus ? _blue : _edge);
                    rect(margin + 1, 42, _w - margin * 2 - 2, 31, _white);
                    auto visible = std::string_view(_typed);
                    auto caret = _cursor;
                    if (caret > 1024) {
                        auto start = caret - 1024;
                        while (start < caret && continuation(visible[start]))
                            ++start;
                        visible.remove_prefix(start);
                        caret -= start;
                    }
                    while (!visible.empty() && width(visible.substr(0, caret)) > _w - margin * 2 - 24) {
                        do {
                            visible.remove_prefix(1);
                            --caret;
                        } while (!visible.empty() && caret && continuation(visible.front()));
                    }
                    if (_path_focus && _select_all)
                        rect(margin + 5, 46, _w - margin * 2 - 10, 23, _selection);
                    text(margin + 9, 62, visible, _ink, _w - margin * 2 - 20);
                    if (_path_focus && !_select_all)
                        rect(margin + 9 + width(visible.substr(0, caret)), 49, 1, 16, _blue);
                    text(margin, 90, "Name", _muted, 200);
                    text(_w - 108, 90, "Kind", _muted, 86);
                    rect(margin, list_top, _w - margin * 2, row_h * rows() + 1, _edge);
                    rect(margin + 1, list_top + 1, _w - margin * 2 - 2, row_h * rows() - 1, _white);
                    for (int i = 0; i < rows(); ++i) {
                        const auto index = _first + i;
                        if (index >= static_cast<int>(_items.size()))
                            break;
                        const auto &entry = _items[static_cast<std::size_t>(index)];
                        const auto y = list_top + i * row_h;
                        if (index == _selected)
                            rect(margin + 1, y + 1, _w - margin * 2 - 2, row_h - 1, _selection);
                        text(margin + 9, y + 17, entry._name, _ink, _w - margin - 124);
                        const auto kind = entry._dir                                     ? "Folder"
                                          : entry._path.extension().native().size() == 4 ? "JSX"
                                                                                         : "JS";
                        text(_w - 108, y + 17, kind, _muted, 86);
                    }
                    if (first_max() > 0) {
                        const auto thumb_h = std::max(8, row_h * rows() * rows() / static_cast<int>(_items.size()));
                        const auto thumb_y = (row_h * rows() - thumb_h) * _first / first_max();
                        rect(_w - margin - 5, list_top + thumb_y, 4, thumb_h, _edge);
                    }
                    text(margin, _h - 57,
                         _status.empty() ? "JSX and JS only. Ctrl+L: enter path. Esc: cancel." : _status,
                         _status.empty() ? _muted : _error, _w - margin * 2);
                    rect(_w - 194, _h - 44, 80, 28, _edge);
                    rect(_w - 193, _h - 43, 78, 26, _white);
                    text(_w - 177, _h - 25, "Cancel", _ink, 70);
                    rect(_w - 102, _h - 44, 86, 28, _blue);
                    text(_w - 75, _h - 25, "Open", _white, 72);
                    XFlush(_display.get());
                }

                void enter(const fs::path &path) {
                    std::error_code err;
                    const auto dir = fs::absolute(path, err).lexically_normal();
                    if (err || !fs::is_directory(dir, err)) {
                        _status = "Cannot open that folder";
                        return;
                    }
                    std::vector<item> items;
                    auto scan = fs::directory_iterator(dir, err);
                    if (err) {
                        _status = "Cannot read that folder";
                        return;
                    }
                    const auto parent = dir.parent_path();
                    if (!parent.empty() && parent != dir)
                        items.push_back({parent, "..", true});
                    const auto sort_start = items.size();
                    for (; scan != fs::directory_iterator{}; scan.increment(err)) {
                        if (err)
                            break;
                        const auto child = scan->path();
                        std::error_code probe;
                        const auto folder = scan->is_directory(probe);
                        if (folder || (preview_file(child) && scan->is_regular_file(probe)))
                            items.push_back({child, child.filename().native(), folder});
                    }
                    if (err) {
                        _status = "Cannot finish reading that folder";
                        return;
                    }
                    std::sort(items.begin() + static_cast<std::ptrdiff_t>(sort_start), items.end(),
                              [](const item &a, const item &b) {
                                  if (a._dir != b._dir)
                                      return a._dir > b._dir;
                                  return a._name < b._name;
                              });
                    _dir = dir;
                    _typed = dir.native();
                    _cursor = _typed.size();
                    _items = std::move(items);
                    _selected = _items.empty() ? -1 : 0;
                    _first = 0;
                    _last_index = -1;
                    _path_focus = _select_all = false;
                    _status.clear();
                }

                void open(const fs::path &path) {
                    std::error_code err;
                    if (fs::is_directory(path, err)) {
                        enter(path);
                    } else if (!preview_file(path) || !fs::is_regular_file(path, err)) {
                        _status = "Choose an existing .jsx source or .js bundle";
                    } else {
                        _result = path;
                        _finished = true;
                    }
                }

                void activate() {
                    if (_path_focus) {
                        auto path = fs::path(_typed);
                        if (_typed.starts_with("~/")) {
                            if (const auto *home = std::getenv("HOME"))
                                path = fs::path(home) / _typed.substr(2);
                        }
                        open(path.is_absolute() ? path : _dir / path);
                    } else if (_selected >= 0) {
                        // Copy before opening: a folder changes the items vector.
                        const auto path = _items[static_cast<std::size_t>(_selected)]._path;
                        open(path);
                    }
                }

                void move_caret(bool forward) {
                    if (forward && _cursor < _typed.size()) {
                        do
                            ++_cursor;
                        while (_cursor < _typed.size() && continuation(_typed[_cursor]));
                    } else if (!forward && _cursor) {
                        do
                            --_cursor;
                        while (_cursor && continuation(_typed[_cursor]));
                    }
                }

                void insert(std::string_view value) {
                    if (std::ranges::any_of(value, [](unsigned char ch) {
                            return ch < 32 || ch == 127;
                        }))
                        return;
                    if (_select_all) {
                        _typed.clear();
                        _cursor = 0;
                        _select_all = false;
                    }
                    if (_typed.size() + value.size() <= path_limit) {
                        _typed.insert(_cursor, value);
                        _cursor += value.size();
                    }
                }

                void path_key(KeySym sym, std::string_view value) {
                    if (sym == XK_BackSpace || sym == XK_Delete) {
                        if (_select_all) {
                            _typed.clear();
                            _cursor = 0;
                            _select_all = false;
                        } else {
                            const auto was = _cursor;
                            move_caret(sym == XK_Delete);
                            _typed.erase(std::min(was, _cursor), std::max(was, _cursor) - std::min(was, _cursor));
                            _cursor = std::min(was, _cursor);
                        }
                    } else if (sym == XK_Left || sym == XK_Right || sym == XK_Home || sym == XK_End) {
                        _select_all = false;
                        if (sym == XK_Home || sym == XK_End)
                            _cursor = sym == XK_Home ? 0 : _typed.size();
                        else
                            move_caret(sym == XK_Right);
                    } else if (!value.empty()) {
                        insert(value);
                    }
                }

                void key(XKeyEvent &event) {
                    KeySym sym{};
                    std::array<char, 256> buffer{};
                    int count{};
                    if (_ic) {
                        Status status{};
                        count = Xutf8LookupString(_ic, &event, buffer.data(), static_cast<int>(buffer.size()), &sym,
                                                  &status);
                        if (status == XBufferOverflow)
                            return;
                    } else {
                        count = XLookupString(&event, buffer.data(), static_cast<int>(buffer.size()), &sym, nullptr);
                    }
                    if (sym == XK_Escape) {
                        _finished = true;
                    } else if (sym == XK_Return || sym == XK_KP_Enter) {
                        activate();
                    } else if (sym == XK_Tab || sym == XK_ISO_Left_Tab) {
                        _path_focus = !_path_focus;
                        _select_all = _path_focus;
                    } else if ((event.state & ControlMask) &&
                               (sym == XK_l || sym == XK_L || sym == XK_a || sym == XK_A)) {
                        _path_focus = _select_all = true;
                    } else if (_path_focus && (event.state & ControlMask) && (sym == XK_v || sym == XK_V)) {
                        XConvertSelection(_display.get(), _clipboard, _utf8, _paste, _win, event.time);
                    } else if (_path_focus && !(event.state & ControlMask)) {
                        path_key(sym, {buffer.data(), static_cast<std::size_t>(std::max(0, count))});
                    } else if (!_path_focus && sym == XK_BackSpace) {
                        const auto parent = _dir.parent_path();
                        if (parent != _dir && !parent.empty())
                            enter(parent);
                    } else if (!_path_focus && !_items.empty()) {
                        if (sym == XK_Up || sym == XK_Down || sym == XK_Page_Up || sym == XK_Page_Down) {
                            int delta = sym == XK_Up ? -1 : sym == XK_Down ? 1 : sym == XK_Page_Up ? -rows() : rows();
                            _selected = std::clamp(_selected + delta, 0, static_cast<int>(_items.size()) - 1);
                        } else if (sym == XK_Home || sym == XK_End) {
                            _selected = sym == XK_Home ? 0 : static_cast<int>(_items.size()) - 1;
                        }
                        reveal();
                    }
                }

                void paste(const XSelectionEvent &event) {
                    if (event.property != _paste || !_path_focus)
                        return;
                    Atom type{};
                    int format{};
                    unsigned long count{}, remaining{};
                    unsigned char *data{};
                    auto *d = _display.get();
                    if (XGetWindowProperty(d, _win, _paste, 0, path_limit / 4, True, _utf8, &type, &format, &count,
                                           &remaining, &data) != Success)
                        return;
                    const std::unique_ptr<unsigned char, decltype(&XFree)> storage(data, XFree);
                    if (type == _utf8 && format == 8 && data && !remaining)
                        insert({reinterpret_cast<const char *>(data), count});
                }

                void mouse(const XButtonEvent &event) {
                    if (event.button == Button4 || event.button == Button5) {
                        _first = std::clamp(_first + (event.button == Button4 ? -3 : 3), 0, first_max());
                        return;
                    }
                    if (event.button != Button1)
                        return;
                    if (event.y >= 41 && event.y < 74 && event.x >= margin && event.x < _w - margin) {
                        _path_focus = true;
                        _select_all = false;
                        _cursor = _typed.size();
                    } else if (event.y >= _h - 44 && event.y < _h - 16) {
                        if (event.x >= _w - 194 && event.x < _w - 114)
                            _finished = true;
                        else if (event.x >= _w - 102 && event.x < _w - 16)
                            activate();
                    } else if (event.y >= list_top && event.y < list_top + rows() * row_h && event.x >= margin &&
                               event.x < _w - margin) {
                        const auto index = _first + (event.y - list_top) / row_h;
                        if (index >= static_cast<int>(_items.size()))
                            return;
                        _path_focus = _select_all = false;
                        _selected = index;
                        if (_last_index == index && event.time - _last_click <= 380) {
                            _last_index = -1;
                            activate();
                        } else {
                            _last_click = event.time;
                            _last_index = index;
                        }
                    }
                }

                std::unique_ptr<Display, decltype(&XCloseDisplay)> _display;
                Window _win{}, _owner{};
                Atom _close{}, _protocols{}, _clipboard{}, _utf8{}, _paste{};
                GC _gc{};
                XFontSet _font{};
                XIM _im{};
                XIC _ic{};
                unsigned long _back{}, _white{}, _ink{}, _muted{}, _edge{}, _blue{}, _selection{}, _error{};
                int _w{}, _h{}, _selected = -1, _first{}, _last_index = -1;
                Time _last_click{};
                fs::path _dir;
                std::vector<item> _items;
                std::string _typed, _status;
                std::size_t _cursor{};
                bool _path_focus{}, _select_all{}, _finished{};
                std::optional<fs::path> _result;
        };
    }  // namespace

    std::optional<fs::path> pick_bundle(const fs::path &current) {
        return dialog(current).run();
    }
}  // namespace elt::viewer
