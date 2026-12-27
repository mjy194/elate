#include <elt/runtime/react_host.hpp>
#include <elt/runtime/wnd_tasks.hpp>
#include <map>
#include <memory>
#include <set>
#include <span>

#include "wnd_scene.hpp"

namespace elt::runtime {

    class react_window {
        public:
            explicit react_window(std::string_view bundle) {
                _host.evaluate(bundle);
            }

            react_host _host;
            std::optional<wnd_scene> _scene;
            ui::wnd *_root{};

            struct child_window {
                    std::unique_ptr<ui::ctrl_scene> _scene;
                    std::unique_ptr<ui::input_router> _input;
                    std::unique_ptr<wnd_scene> _adapter;
                    std::unique_ptr<ui::wnd> _window;
                    core::subscription _close_request;
                    std::optional<core::node_id> _parent_window;
            };

            std::map<core::node_id, std::unique_ptr<child_window>> _children;
            bool _sync_pending{};
            std::uint64_t _revision{};

            void paint(wnd_scene &surface, gfx::painter &painter, elt::rect area) {
                surface.paint(painter, area);
                // Layout can change on resize. Only the root task may mutate the window registry.
                if (!_children.empty() || !_host.window_records().empty())
                    _sync_pending = true;
            }

            void route(wnd_scene &surface, const ui::wnd_event &event) {
                surface.route(event);
                // A synchronous handler may remove its own window or only change window metadata.
                if (std::holds_alternative<ui::event::wnd::ptr>(event) ||
                    std::holds_alternative<ui::event::wnd::key>(event))
                    _sync_pending = true;
            }

            child_window &create_child(const react_window_record &record, ui::wnd &container, elt::rect bounds) {
                auto child = std::make_unique<child_window>();
                child->_parent_window = record._parent_window;
                child->_scene = _host.create_window_scene(record._node);
                child->_input = _host.create_window_input(*child->_scene);
                child->_window = std::make_unique<ui::wnd>(container, bounds);
                child->_adapter =
                    std::make_unique<wnd_scene>(*child->_window, *child->_scene, *child->_input, ui::wnd_decor::none);
                auto *surface = child->_adapter.get();
                wnd_tasks tasks;
                tasks._paint = [this, surface](gfx::painter &painter, elt::rect area) {
                    paint(*surface, painter, area);
                };
                tasks._commit_pending = [this] {
                    return _host.committing();
                };
                child->_window->bind_tasks(std::move(tasks), [this, surface](const ui::wnd_event &event) {
                    route(*surface, event);
                });
                child->_close_request =
                    child->_window->on<ui::event::wnd::close_req>([this, id = record._node](const auto &) {
                        // The root task closes the presentation after native dispatch and React commit.
                        _host.close_window(id);
                        _sync_pending = true;
                    });
                return *_children.emplace(record._node, std::move(child)).first->second;
            }

            bool requires_reparent(std::optional<core::node_id> parent, wnd_scene &surface,
                                   std::span<const react_window_record> records) {
                surface.layout_current();
                for (const auto &record : records) {
                    if (record._parent_window != parent || record._closed)
                        continue;
                    const auto it = _children.find(record._node);
                    if (it == _children.end())
                        continue;
                    const auto bounds = surface.control_bounds(record._node);
                    if (bounds &&
                        (it->second->_parent_window != parent ||
                         (record._mode == "embedded" && it->second->_window->mode() != ui::wnd_mode::embedded) ||
                         (record._mode == "owned" && it->second->_window->mode() != ui::wnd_mode::owned)))
                        return true;
                    if (requires_reparent(record._node, *it->second->_adapter, records))
                        return true;
                }
                return false;
            }

            bool normalize_owned_descendants(std::optional<core::node_id> parent, ui::wnd &container,
                                             wnd_scene &surface, std::span<const react_window_record> records) {
                surface.layout_current();
                for (const auto &record : records) {
                    if (record._parent_window != parent || record._closed)
                        continue;
                    const auto it = _children.find(record._node);
                    if (it == _children.end())
                        continue;
                    auto &child = *it->second->_window;
                    if (!normalize_owned_descendants(record._node, child, *it->second->_adapter, records))
                        return false;
                    if (child.mode() != ui::wnd_mode::owned)
                        continue;
                    const auto bounds = surface.control_bounds(record._node);
                    if (!bounds)
                        return false;
                    child.attach(container, *bounds);
                    it->second->_parent_window = parent;
                }
                return true;
            }

            void retain_hidden_children(core::node_id parent, ui::wnd &container, wnd_scene &surface,
                                        std::span<const react_window_record> records,
                                        std::set<core::node_id> &retained) {
                for (const auto &record : records) {
                    if (record._parent_window != parent || record._closed)
                        continue;
                    const auto it = _children.find(record._node);
                    if (it == _children.end())
                        continue;
                    retained.insert(record._node);
                    auto &child = *it->second->_window;
                    if (child.mode() == ui::wnd_mode::embedded) {
                        child.hide();
                        retain_hidden_children(record._node, child, *it->second->_adapter, records, retained);
                    } else
                        sync_children(record._node, child, *it->second->_adapter, records, retained);
                }
            }

            void sync_children(std::optional<core::node_id> parent, ui::wnd &container, wnd_scene &surface,
                               std::span<const react_window_record> records, std::set<core::node_id> &retained) {
                surface.layout_current();
                for (const auto &record : records) {
                    if (record._parent_window != parent || record._closed)
                        continue;
                    const auto bounds = surface.control_bounds(record._node);
                    auto it = _children.find(record._node);
                    if (!bounds && it == _children.end())
                        continue;
                    auto &entry = it == _children.end() ? create_child(record, container, *bounds) : *it->second;
                    auto &child = *entry._window;
                    if (!bounds) {
                        retained.insert(record._node);
                        if (child.mode() == ui::wnd_mode::embedded)
                            retain_hidden_children(record._node, child, *entry._adapter, records, retained);
                        else
                            sync_children(record._node, child, *entry._adapter, records, retained);
                        continue;
                    }
                    retained.insert(record._node);
                    if (child.title() != record._title)
                        child.set_title(record._title);
                    child.set_ui_scale(container.ui_scale());
                    if (bounds) {
                        const bool moved = entry._parent_window != parent;
                        if (child.mode() == ui::wnd_mode::owned && (moved || record._mode == "embedded"))
                            child.attach(container, *bounds);
                        if (child.mode() == ui::wnd_mode::embedded) {
                            child.set_bounds(*bounds);
                            child.show();
                            if (record._mode == "owned")
                                child.detach(container);
                            else if (moved) {
                                child.detach(container);
                                child.attach(container, *bounds);
                            }
                        }
                        entry._parent_window = parent;
                    }
                    sync_children(record._node, child, *entry._adapter, records, retained);
                }
            }

            void run_tasks() {
                _host.drain_ready_tasks();
                if (_host.committing())
                    return;
                _sync_pending = false;
                const auto revision = _host.uitree().revision();
                const auto records = _host.window_records();
                std::set<core::node_id> retained;
                bool synchronized = true;
                if (!records.empty()) {
                    const bool restructure = requires_reparent(std::nullopt, *_scene, records);
                    if (!restructure || normalize_owned_descendants(std::nullopt, *_root, *_scene, records))
                        sync_children(std::nullopt, *_root, *_scene, records, retained);
                    else
                        synchronized = false;
                }
                if (synchronized) {
                    for (auto it = _children.begin(); it != _children.end();) {
                        if (retained.contains(it->first)) {
                            ++it;
                            continue;
                        }
                        it->second->_window->close();
                        it = _children.erase(it);
                    }
                }
                if (_revision != revision) {
                    _revision = revision;
                    _root->req_redraw();
                    for (const auto &item : _children)
                        item.second->_window->req_redraw();
                }
            }
    };

}  // namespace elt::runtime

namespace elt::ui {

    wnd wnd::create(std::string_view bundle) {
        return create_react(nullptr, bundle);
    }

    wnd wnd::create(elt::app &owner, std::string_view bundle) {
        return create_react(&owner, bundle);
    }

    wnd wnd::create(wnd &parent, elt::rect bounds, std::string_view bundle) {
        return wnd(std::make_shared<runtime::react_window>(bundle), parent, bounds);
    }

    wnd::wnd(std::shared_ptr<runtime::react_window> session, wnd &parent, elt::rect bounds) : wnd(parent, bounds) {
        // The parent supplies the slot and chrome; seal the guest's standalone creation options.
        static_cast<void>(session->_host.take_window_decor());
        bind_react(std::move(session), wnd_decor::none);
    }

    wnd wnd::create_react(elt::app *owner, std::string_view bundle) {
        auto session = std::make_shared<runtime::react_window>(bundle);
        const auto decor = session->_host.take_window_decor();
        const auto client_sz = session->_host.window_client_sz();
        return wnd(owner, std::move(session), decor, client_sz);
    }

    wnd::wnd(elt::app *owner, std::shared_ptr<runtime::react_window> session, wnd_decor decor, elt::szf client_sz)
        : wnd(decor,
              {{},
               [session](elt::ptf pos) {
                   return session->_scene ? session->_scene->hit(pos) : wnd_hit::client;
               }},
              client_sz) {
        bind_react(std::move(session), decor);
        if (owner)
            attach(*owner);
    }

    void wnd::bind_react(std::shared_ptr<runtime::react_window> session, wnd_decor decor) {
        session->_root = this;
        if (title() != session->_host.window_title())
            set_title(session->_host.window_title());
        session->_host.on_window_title([this](std::string_view next_title) {
            set_title(next_title);
        });
        // The binding is owned by this window; callbacks into it run on the UI thread.
        session->_scene.emplace(*this, session->_host.controls(), session->_host.input(), decor);
        set_ui_scale(session->_host.window_ui_scale());
        const std::weak_ptr<runtime::react_window> weak_session = session;
        session->_host.on_ui_scale([weak_session](float next_scale) {
            if (const auto live = weak_session.lock()) {
                live->_root->set_ui_scale(next_scale);
                live->_sync_pending = true;
            }
        });
        session->_revision = session->_host.uitree().revision();
        bind_tasks({[session]() -> std::optional<std::chrono::milliseconds> {
                        if (session->_sync_pending && !session->_host.committing())
                            return std::chrono::milliseconds::zero();
                        return session->_host.next_task_delay();
                    },
                    [session] {
                        session->run_tasks();
                    },
                    [session](gfx::painter &painter, elt::rect area) {
                        session->paint(*session->_scene, painter, area);
                    },
                    nullptr,
                    [session] {
                        return session->_host.committing();
                    }},
                   [session](const wnd_event &event) {
                       session->route(*session->_scene, event);
                   });
    }

}  // namespace elt::ui
