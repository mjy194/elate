#pragma once

#include <elt/core/event/scope.hpp>
#include <elt/core/node_id.hpp>
#include <elt/core/prop.hpp>
#include <utility>

namespace elt::core {

    // Common tree control protocol: node identity, dirty notification, typed events, and child attachment capability.
    // Visual styling, layout measurement, painting, and input live in elt::ui::ctrl.
    class ctrl {
        public:
            virtual ~ctrl() = default;

            event_target events() const noexcept {
                return _events.target();
            }

            template <class event_t, class handler_t>
            [[nodiscard]] subscription on(handler_t &&handler) const {
                return _events.on<event_t>(std::forward<handler_t>(handler));
            }

            template <class event_t>
            std::size_t emit(const event_t &event) const {
                return _events.emit(event);
            }

            virtual bool accepts_children() const noexcept {
                return false;
            }

            // A host scene lays out/paints this control but leaves its descendants to another scene.
            virtual bool scene_boundary() const noexcept {
                return false;
            }

        protected:
            void mark_dirty(dirty_flag impact = dirty_flag::layout | dirty_flag::paint) noexcept {
                if (!_revisions)
                    return;
                if (has_flag(impact, dirty_flag::layout)) {
                    ++_revisions->_layout;
                    ++_revisions->_paint;
                } else if (has_flag(impact, dirty_flag::paint))
                    ++_revisions->_paint;
            }

        private:
            friend class uitree;
            event_scope _events;
            node_id _id{};
            tree_revisions *_revisions{};
    };

}  // namespace elt::core
