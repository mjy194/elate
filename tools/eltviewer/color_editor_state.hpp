#pragma once

#include <cstdint>
#include <elt/core/color.hpp>
#include <elt/core/node_id.hpp>
#include <elt/runtime/react_host.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "sample_guard.hpp"

namespace elt::viewer {

    struct color_label {
            core::node_id _id;
            std::string _name;
            gfx::color _value;
            std::string _text;
    };

    struct color_session {
            core::node_id _id;
            std::string _name;
            gfx::color _original;
            bool _was_modified;
            std::unique_ptr<runtime::react_host> _tool;
            std::optional<gfx::color> _written;
            bool _sampling{}, _pressed{};
            std::string _label;
            sample_guard _sample{};
    };

    // State shared by the Viewer color editor's event, paint and model paths.
    // The controller remains responsible for applying edits to the preview host.
    struct color_editor_state {
            std::optional<color_session> _color;
            std::string _preferred_color_format{"HEX"};
            std::vector<color_label> _labels;
            std::vector<std::string> _tool_actions;
            std::uint64_t _sample_serial{};
    };

}  // namespace elt::viewer
