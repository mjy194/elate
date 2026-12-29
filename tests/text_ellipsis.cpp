#include <cstddef>
#include <iostream>
#include <render/x11/text_ellipsis.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

#include "suite.hpp"

namespace {

    using elt::gfx::text_align;
    using elt::render::x11::align_text_x;
    using elt::render::x11::elide_utf8_end;
    using elt::render::x11::utf8_char_length;

    void expect(bool condition, const char *message) {
        if (!condition)
            throw std::logic_error(message);
    }

    // Deterministic width model:
    // - ASCII '.' = 4, other ASCII = 8
    // - 2-byte UTF-8 = 10
    // - 3-byte UTF-8 (e.g. CJK) = 16
    // - 4-byte UTF-8 (e.g. Emoji) = 20
    // - invalid single byte = 8
    int mock_width(std::string_view text) {
        int total = 0;
        for (std::size_t pos = 0; pos < text.size();) {
            const std::size_t len = utf8_char_length(text, pos);
            if (len == 1)
                total += text[pos] == '.' ? 4 : 8;
            else if (len == 2)
                total += 10;
            else if (len == 3)
                total += 16;
            else
                total += 20;
            pos += len;
        }
        return total;
    }

    bool is_valid_utf8(std::string_view text) {
        for (std::size_t pos = 0; pos < text.size();) {
            const auto lead = static_cast<unsigned char>(text[pos]);
            if (lead < 0x80u) {
                ++pos;
                continue;
            }
            const std::size_t len = utf8_char_length(text, pos);
            if (len < 2)
                return false;
            pos += len;
        }
        return true;
    }

}  // namespace

int elt::test::run_text_ellipsis() {
    // Empty input.
    expect(elide_utf8_end("", 100, mock_width).empty(), "empty string should stay empty");
    expect(elide_utf8_end("", 0, mock_width).empty(), "empty string with zero width should stay empty");

    // No overflow fast path (< and ==).
    int measure_calls = 0;
    const auto counting_measure = [&](std::string_view text) {
        ++measure_calls;
        return mock_width(text);
    };
    expect(elide_utf8_end("Elate", 100, counting_measure) == "Elate", "fitting text should remain unchanged");
    expect(measure_calls == 1, "no-overflow fast path should measure only once");

    measure_calls = 0;
    expect(elide_utf8_end("Elate", 40, counting_measure) == "Elate", "exact-fit text should remain unchanged");
    expect(measure_calls == 1, "exact-fit fast path should measure only once");

    // ASCII overflow: "..." has width 12, each letter has width 8.
    // max_width = 44 => 4 letters (32) + "..." (12) = 44.
    expect(elide_utf8_end("Hello World", 44, mock_width) == "Hell...", "ASCII overflow should fit longest prefix");
    // max_width = 43 => 3 letters (24) + "..." (12) = 36.
    expect(elide_utf8_end("Hello World", 43, mock_width) == "Hel...", "ASCII overflow should step down by 1 char");
    // Single character overflow: "A" (width 8) in max_width 6 => "...".
    expect(elide_utf8_end("A", 6, mock_width) == "...", "single overflowing char should elide to ellipsis");

    // 2-byte UTF-8 ("café" = 8+8+8+10 = 34).
    const std::string_view latin2 = "caf\xc3\xa9!";
    // max_width = 40: "caf\xc3\xa9" (34) + "..." (12) = 46 > 40, "caf" (24) + "..." (12) = 36 <= 40.
    const auto elided_latin2 = elide_utf8_end(latin2, 40, mock_width);
    expect(elided_latin2 == "caf...", "2-byte UTF-8 should cut on code point boundary");
    expect(is_valid_utf8(elided_latin2), "elided 2-byte UTF-8 must remain valid");

    // 3-byte UTF-8 CJK ("你好世界" = 4 * 16 = 64).
    const std::string_view cjk = "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c";
    // max_width = 44 => 2 chars (32) + "..." (12) = 44.
    const auto elided_cjk = elide_utf8_end(cjk, 44, mock_width);
    expect(elided_cjk == "\xe4\xbd\xa0\xe5\xa5\xbd...", "CJK overflow should keep 2 ideographs");
    expect(is_valid_utf8(elided_cjk), "elided CJK must be valid UTF-8");

    // max_width = 43 => 1 char (16) + "..." (12) = 28.
    const auto elided_cjk_one = elide_utf8_end(cjk, 43, mock_width);
    expect(elided_cjk_one == "\xe4\xbd\xa0...", "CJK overflow should never split a 3-byte char");
    expect(is_valid_utf8(elided_cjk_one), "elided 1-char CJK must be valid UTF-8");

    // 4-byte UTF-8 Emoji ("🚀🔥🎉" = 3 * 20 = 60).
    const std::string_view emoji = "\xf0\x9f\x9a\x80\xf0\x9f\x94\xa5\xf0\x9f\x8e\x89";
    // max_width = 52 => 2 emoji (40) + "..." (12) = 52.
    const auto elided_emoji = elide_utf8_end(emoji, 52, mock_width);
    expect(elided_emoji == "\xf0\x9f\x9a\x80\xf0\x9f\x94\xa5...", "Emoji overflow should keep 2 emoji");
    expect(is_valid_utf8(elided_emoji), "elided emoji must be valid UTF-8");

    // max_width = 51 => 1 emoji (20) + "..." (12) = 32.
    const auto elided_emoji_one = elide_utf8_end(emoji, 51, mock_width);
    expect(elided_emoji_one == "\xf0\x9f\x9a\x80...", "Emoji overflow should never split a 4-byte char");
    expect(is_valid_utf8(elided_emoji_one), "elided 1-emoji must be valid UTF-8");

    // Mixed ASCII + CJK + Emoji ("A你🚀B" = 8 + 16 + 20 + 8 = 52).
    const std::string_view mixed =
        "A\xe4\xbd\xa0\xf0\x9f\x9a\x80"
        "B";
    // max_width = 36 => "A你" (24) + "..." (12) = 36.
    const auto elided_mixed = elide_utf8_end(mixed, 36, mock_width);
    expect(elided_mixed == "A\xe4\xbd\xa0...", "mixed UTF-8 should elide cleanly at boundary");
    expect(is_valid_utf8(elided_mixed), "elided mixed string must be valid UTF-8");

    // Invalid UTF-8 bytes: stray continuation, truncated 3-byte lead, invalid 0xff.
    const std::string invalid_seq = std::string("AB") + '\x80' + "\xe4\xb8" + '\xff' + "CD";
    const auto elided_invalid = elide_utf8_end(invalid_seq, 36, mock_width);
    // "AB\x80" = 24 + "..." (12) = 36.
    expect(elided_invalid == std::string("AB") + '\x80' + "...", "invalid UTF-8 bytes should advance safely by 1 byte");

    // Ultra-narrow, zero, and negative max_width (< width of "...").
    expect(elide_utf8_end("Hello", 11, mock_width) == "...", "width narrower than ellipsis should return ellipsis");
    expect(elide_utf8_end("Hello", 12, mock_width) == "...", "width equal to ellipsis should return ellipsis");
    expect(elide_utf8_end("Hello", 1, mock_width) == "...", "1px width should return ellipsis");
    expect(elide_utf8_end("Hello", 0, mock_width) == "...", "zero width should return ellipsis");
    expect(elide_utf8_end("Hello", -10, mock_width) == "...", "negative width should return ellipsis");

    // align_text_x: normal fit, exact fit, and overflow clamping.
    const elt::rect box{40, 10, 140, 40};  // width = 100
    expect(align_text_x(box, 40, text_align::left) == 40, "left fit should start at _left");
    expect(align_text_x(box, 40, text_align::center) == 70, "center fit should center in box");
    expect(align_text_x(box, 40, text_align::right) == 100, "right fit should align to _right");

    expect(align_text_x(box, 100, text_align::left) == 40, "left exact fit should start at _left");
    expect(align_text_x(box, 100, text_align::center) == 40, "center exact fit should start at _left");
    expect(align_text_x(box, 100, text_align::right) == 40, "right exact fit should start at _left");

    expect(align_text_x(box, 180, text_align::left) == 40, "left overflow should clamp to _left");
    expect(align_text_x(box, 180, text_align::center) == 40, "center overflow should clamp to _left");
    expect(align_text_x(box, 180, text_align::right) == 40, "right overflow should clamp to _left");

    const elt::rect empty_box{40, 10, 40, 40};
    expect(align_text_x(empty_box, 12, text_align::center) == 40, "empty box center should clamp to _left");
    expect(align_text_x(empty_box, 12, text_align::right) == 40, "empty box right should clamp to _left");

    return 0;
}
