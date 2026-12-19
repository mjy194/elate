#include <elt/runtime/desktop.hpp>
#include <elt/runtime/react_host.hpp>

#include "wnd_scene.hpp"

namespace elt::runtime {

    class react_window {
        public:
            explicit react_window(std::string_view bundle) {
                _host.evaluate(bundle);
            }

            react_host _host;
            std::optional<wnd_scene> _scene;
    };

}  // namespace elt::runtime

namespace elt::ui {

    wnd wnd::create(std::string_view bundle) {
        auto session = std::make_shared<runtime::react_window>(bundle);
        const auto decor = session->_host.take_window_decor();
        const auto client_sz = session->_host.window_client_sz();
        return wnd(std::move(session), decor, client_sz);
    }

    wnd::wnd(std::shared_ptr<runtime::react_window> session, wnd_decor decor, elt::szf client_sz)
        : wnd(decor,
              {{},
               [session](elt::ptf pos) {
                   return session->_scene ? session->_scene->hit(pos) : wnd_hit::client;
               }},
              client_sz) {
        if (title() != session->_host.window_title())
            set_title(session->_host.window_title());
        session->_host.on_window_title([this](std::string_view next_title) {
            set_title(next_title);
        });
        // The binding is owned by this window; callbacks into it run on the UI thread.
        session->_scene.emplace(*this, session->_host.controls(), decor);
        set_ui_scale(session->_host.window_ui_scale());
        session->_host.on_ui_scale([this](float next_scale) {
            set_ui_scale(next_scale);
        });
        bind_desktop({[session] {
                          return session->_host.next_task_delay();
                      },
                      [this, session] {
                          const auto before = session->_host.uitree().revision();
                          session->_host.drain_ready_tasks();
                          if (session->_host.uitree().revision() != before)
                              req_redraw();
                      },
                      [session](gfx::painter &painter, elt::rect area) {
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
