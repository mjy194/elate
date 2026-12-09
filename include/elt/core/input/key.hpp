#pragma once

#include <array>
#include <optional>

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
        a,
        b,
        d,
        e,
        f,
        g,
        h,
        i,
        j,
        k,
        l,
        m,
        n,
        o,
        p,
        q,
        r,
        s,
        t,
        u,
        v,
        w,
        x,
        y,
        z,
        period,
        minus,
        hash,
        comma,
        slash,
        percent,
        paren_left,
        paren_right,
    };
    inline constexpr std::array<key_code, 26> ascii_letters{
        key_code::a, key_code::b, key_code::c, key_code::d, key_code::e, key_code::f, key_code::g,
        key_code::h, key_code::i, key_code::j, key_code::k, key_code::l, key_code::m, key_code::n,
        key_code::o, key_code::p, key_code::q, key_code::r, key_code::s, key_code::t, key_code::u,
        key_code::v, key_code::w, key_code::x, key_code::y, key_code::z,
    };

    constexpr std::optional<char> ascii_key(key_code key) {
        if (key >= key_code::digit_0 && key <= key_code::digit_9)
            return static_cast<char>('0' + static_cast<int>(key) - static_cast<int>(key_code::digit_0));
        if (key == key_code::space)
            return ' ';
        if (key == key_code::period)
            return '.';
        if (key == key_code::minus)
            return '-';
        if (key == key_code::comma)
            return ',';
        if (key == key_code::slash)
            return '/';
        if (key == key_code::percent)
            return '%';
        if (key == key_code::paren_left)
            return '(';
        if (key == key_code::paren_right)
            return ')';
        if (key == key_code::hash)
            return '#';
        for (std::size_t i = 0; i < ascii_letters.size(); ++i)
            if (key == ascii_letters[i])
                return static_cast<char>('a' + i);
        return std::nullopt;
    }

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
