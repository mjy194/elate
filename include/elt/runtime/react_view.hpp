#pragma once

#include <elt/runtime/react_host.hpp>

namespace elt::runtime {
    // An embedded React scene, without a window, message channel or independent loop.
    // Use on the UI thread. The caller drives tasks and supplies its own text metrics.
    class react_view final {
        public:
            // Prepare/evaluate the candidate separately. Reject incomplete commits before replacing the live host.
            void mount(std::unique_ptr<react_host> candidate);
            void clear() noexcept;

            react_host *host() const noexcept {
                return _host.get();
            }

            bool ready() const noexcept;
            std::optional<std::chrono::milliseconds> next_task_delay() const;
            bool drain_ready_tasks();  // True when the tree or inspection snapshot changed.

            // Local logical coordinates start at (0,0). A changed origin alone does not require layout.
            bool layout(elt::sz size, float scale, const gfx::text_measurer *measure = nullptr);
            void invalidate_layout() noexcept;
            void paint(gfx::painter &target, elt::pt origin_px = {}) const;
            std::span<const ui::arranged_ctrl> frame() const noexcept;

            // Positions are local logical coordinates. Forward captured releases even outside the viewport.
            bool pointer(ui::ptr_phase phase, elt::pt position = {});
            bool hover(std::optional<elt::pt> position);
            bool key(const core::input::key_event &event);
            bool focus(bool active);

        private:
            std::unique_ptr<react_host> _host;
            std::optional<elt::sz> _size;
            float _scale{1};
            std::uint64_t _layout_revision{};
    };
}  // namespace elt::runtime
