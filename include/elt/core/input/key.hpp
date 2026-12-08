#pragma once

namespace elt::core::input {

    enum class key_code {
        tab,
        enter,
        space,
        escape,
        left,
        right,
        up,
        down,
        home,
        end,
        page_up,
        page_down,
        backspace,
        del,
        f5,
        f12,
        digit_0,
        digit_1,
        digit_2,
        digit_3,
        digit_4,
        digit_5,
        digit_6,
        digit_7,
        digit_8,
        digit_9,
        c,
    };
    enum class key_phase { down, up };

    struct key_mods {
            bool _shift{}, _ctrl{}, _alt{}, _super{};
    };

    // A normalized key, not text input or IME composition.
    struct key_event {
            key_code _code;
            key_phase _phase;
            key_mods _mods{};
            bool _repeat{};  // true only on repeated key-down
    };

}  // namespace elt::core::input
