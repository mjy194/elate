#include <elt/runtime/desktop.hpp>
#include <elt/runtime/quickjs_host.hpp>

#include "wnd_scene.hpp"

namespace elt::runtime {

    class react_window {
        public:
            explicit react_window(std::string_view bundle) {
                _host.evaluate(bundle);
            }

            quickjs_host _host;
            std::optional<wnd_scene> _scene;
    };

}  // namespace elt::runtime

namespace elt::ui {

    wnd wnd::create(std::string_view bundle) {
        auto session = std::make_shared<runtime::react_window>(bundle);
        auto config = session->_host.take_window_options();
        wnd_opts opts;
        opts._title = std::move(config._title);
        opts._decor = config._decorations;
        return wnd(std::move(session), std::move(opts));
    }

    wnd::wnd(std::shared_ptr<runtime::react_window> session, wnd_opts opts)
        : wnd(opts, {{}, [session](fund::ptf pos) {
                         return session->_scene ? session->_scene->hit(pos) : wnd_hit::client;
                     }}) {
        // The binding is owned by this window; callbacks into it run on the UI thread.
        session->_scene.emplace(*this, session->_host.controls(), opts._decor);
        bind_desktop({[session] {
                          return session->_host.next_task_delay();
                      },
                      [this, session] {
                          session->_host.drain_ready_tasks();
                          req_redraw();
                      },
                      [session](gfx::painter &painter, fund::rect area) {
                          session->_scene->paint(painter, area);
                      },
                      nullptr,
                      [session] {
                          return session->_host.committing();
                      }},
                     [session](const wnd_event &event) {
                         session->_scene->route(event);
                     });
    }

}  // namespace elt::ui
