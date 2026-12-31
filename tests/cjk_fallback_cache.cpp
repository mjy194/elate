#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <render/x11/cjk_fallback_cache.hpp>
#include <render/x11/text_ellipsis.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

#include "suite.hpp"

namespace {

    using elt::gfx::font_desc;
    using elt::gfx::font_family;
    using elt::gfx::font_weight;
    using elt::render::x11::cjk_fallback_cache;
    using elt::render::x11::elide_utf8_end;

    void expect(bool condition, const char *message) {
        if (!condition)
            throw std::logic_error(message);
    }

    struct mock_font {
            int _id{};
            int _advance{};
            int _ascent{};
    };

    struct mock_environment {
            std::array<mock_font, 4> _fonts{{
                {0, 16, 14},  // Candidate A: common CJK only
                {1, 22, 18},  // Candidate B: common + rare CJK
                {2, 0, 0},    // Candidate C: unavailable (fails to open)
                {3, 18, 15},  // Candidate D: extra ideograph
            }};
            std::array<int, 4> _open_counts{};
            std::array<int, 4> _close_counts{};
            int _has_char_calls = 0;

            mock_font *open(std::size_t index) {
                ++_open_counts[index];
                if (index == 2)
                    return nullptr;
                return &_fonts[index];
            }

            bool has_char(const mock_font *font, std::uint32_t codepoint) {
                ++_has_char_calls;
                if (!font)
                    return false;
                if (font->_id == 0)
                    return codepoint == 0x4e2du || codepoint == 0x6587u;  // 中, 文
                if (font->_id == 1)
                    return codepoint == 0x4e2du || codepoint == 0x6587u || codepoint == 0x3401u;  // 中, 文, 㐁
                if (font->_id == 3)
                    return codepoint == 0x9fa0u;
                return false;
            }

            void close(mock_font *font) {
                if (font)
                    ++_close_counts[static_cast<std::size_t>(font->_id)];
            }
    };

    struct measured_text {
            int _advance{};
            int _ascent{};
    };

    measured_text measure_with_cache(std::string_view utf8, font_desc desc, cjk_fallback_cache<mock_font *, 4> &cache,
                                     mock_environment &env) {
        measured_text total{};
        for (std::size_t i = 0; i < utf8.size();) {
            const auto lead = static_cast<unsigned char>(utf8[i]);
            if ((lead & 0xf0u) == 0xe0u && i + 2 < utf8.size()) {
                const auto b1 = static_cast<unsigned char>(utf8[i + 1]);
                const auto b2 = static_cast<unsigned char>(utf8[i + 2]);
                const std::uint32_t cp = ((lead & 15u) << 12) | ((b1 & 63u) << 6) | (b2 & 63u);
                auto *font = cache.resolve(
                    desc, cp,
                    [&](std::size_t index) {
                        return env.open(index);
                    },
                    [&](mock_font *f, std::uint32_t codepoint) {
                        return env.has_char(f, codepoint);
                    });
                total._advance += font ? font->_advance : 10;
                total._ascent = std::max(total._ascent, font ? font->_ascent : 12);
                i += 3;
            } else {
                total._advance += utf8[i] == '.' ? 4 : 8;
                total._ascent = std::max(total._ascent, 12);
                ++i;
            }
        }
        return total;
    }

}  // namespace

int elt::test::run_cjk_fallback_cache() {
    const font_desc desc{16, font_weight::normal, font_family::ui};
    constexpr std::uint32_t cp_common_a = 0x4e2du;  // 中 (covered by A and B)
    constexpr std::uint32_t cp_common_b = 0x6587u;  // 文 (covered by A and B)
    constexpr std::uint32_t cp_rare = 0x3401u;      // 㐁 (covered by B only)
    constexpr std::uint32_t cp_extra = 0x9fa0u;     // 龠 (covered by D only, after unavailable C)
    constexpr std::uint32_t cp_missing = 0x9fffu;   // uncovered by all candidates

    // 1. Access-order independence: common-first vs rare-first must select identical fonts,
    //    produce identical measurements, and produce identical ellipsis results.
    mock_environment env_common_first;
    cjk_fallback_cache<mock_font *, 4> cache_common_first;
    auto *const cf_common_a = cache_common_first.resolve(
        desc, cp_common_a,
        [&](std::size_t i) {
            return env_common_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_common_first.has_char(f, cp);
        });
    auto *const cf_rare = cache_common_first.resolve(
        desc, cp_rare,
        [&](std::size_t i) {
            return env_common_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_common_first.has_char(f, cp);
        });
    auto *const cf_common_b = cache_common_first.resolve(
        desc, cp_common_b,
        [&](std::size_t i) {
            return env_common_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_common_first.has_char(f, cp);
        });

    mock_environment env_rare_first;
    cjk_fallback_cache<mock_font *, 4> cache_rare_first;
    auto *const rf_rare = cache_rare_first.resolve(
        desc, cp_rare,
        [&](std::size_t i) {
            return env_rare_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_rare_first.has_char(f, cp);
        });
    auto *const rf_common_a = cache_rare_first.resolve(
        desc, cp_common_a,
        [&](std::size_t i) {
            return env_rare_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_rare_first.has_char(f, cp);
        });
    auto *const rf_common_b = cache_rare_first.resolve(
        desc, cp_common_b,
        [&](std::size_t i) {
            return env_rare_first.open(i);
        },
        [&](mock_font *f, std::uint32_t cp) {
            return env_rare_first.has_char(f, cp);
        });

    expect(cf_common_a && cf_common_a->_id == 0, "common-first should pick priority candidate A for common char");
    expect(cf_rare && cf_rare->_id == 1, "common-first should pick candidate B for rare char");
    expect(cf_common_b && cf_common_b->_id == 0, "common-first should pick candidate A for second common char");

    expect(rf_rare && rf_rare->_id == 1, "rare-first should pick candidate B for rare char");
    expect(rf_common_a && rf_common_a->_id == 0,
           "rare-first must still pick priority candidate A for common char, not cached B");
    expect(rf_common_b && rf_common_b->_id == 0,
           "rare-first must still pick priority candidate A for second common char");

    // Sample text: "中文㐁中文" (A=16, A=16, B=22, A=16, A=16 => total 86, ascent 18).
    const std::string_view sample = "\xe4\xb8\xad\xe6\x96\x87\xe3\x90\x81\xe4\xb8\xad\xe6\x96\x87";
    const auto m_cf = measure_with_cache(sample, desc, cache_common_first, env_common_first);
    const auto m_rf = measure_with_cache(sample, desc, cache_rare_first, env_rare_first);
    expect(m_cf._advance == 86 && m_cf._ascent == 18, "common-first measurement should match A/B font metrics");
    expect(m_rf._advance == m_cf._advance && m_rf._ascent == m_cf._ascent,
           "measurements must be identical regardless of cache fill history");

    // Ellipsis with max_width = 44: "中文" (32) + "..." (12) = 44; if B (22) had been picked for 中/文,
    // "中文..." would be 56 > 44 and elide to "中...".
    const auto elided_cf = elide_utf8_end(sample, 44, [&](std::string_view candidate) {
        return measure_with_cache(candidate, desc, cache_common_first, env_common_first)._advance;
    });
    const auto elided_rf = elide_utf8_end(sample, 44, [&](std::string_view candidate) {
        return measure_with_cache(candidate, desc, cache_rare_first, env_rare_first)._advance;
    });
    expect(elided_cf == "\xe4\xb8\xad\xe6\x96\x87...", "common-first ellipsis should keep two common ideographs");
    expect(elided_rf == elided_cf, "ellipsis result must be identical regardless of cache fill history");

    // 2. Candidate state persistence & negative coverage caching (no repeated open/close).
    mock_environment env_state;
    cjk_fallback_cache<mock_font *, 4> cache_state;
    const auto resolve_state = [&](std::uint32_t cp) {
        return cache_state.resolve(
            desc, cp,
            [&](std::size_t i) {
                return env_state.open(i);
            },
            [&](mock_font *f, std::uint32_t codepoint) {
                return env_state.has_char(f, codepoint);
            });
    };

    expect(resolve_state(cp_missing) == nullptr, "uncovered codepoint should return nullptr");
    expect(env_state._open_counts == std::array<int, 4>{1, 1, 1, 1},
           "each candidate should be opened at most once on uncovered codepoint");
    expect(env_state._close_counts == std::array<int, 4>{0, 0, 0, 0},
           "opened candidates must remain cached rather than closed on single-char miss");

    const int checks_after_first_miss = env_state._has_char_calls;
    for (int repeat = 0; repeat < 5; ++repeat)
        expect(resolve_state(cp_missing) == nullptr, "repeated uncovered lookup should return nullptr");
    expect(env_state._open_counts == std::array<int, 4>{1, 1, 1, 1},
           "repeated uncovered lookups must not reopen any candidate");
    expect(env_state._has_char_calls == checks_after_first_miss,
           "repeated uncovered lookups should hit negative codepoint cache");

    // Subsequent queries for covered characters must reuse already-opened candidates and skip unavailable C.
    auto *const state_common = resolve_state(cp_common_a);
    auto *const state_extra = resolve_state(cp_extra);
    expect(state_common && state_common->_id == 0, "opened candidate A must remain usable after missing-char lookup");
    expect(state_extra && state_extra->_id == 3, "candidate D should be resolved while skipping unavailable C");
    expect(env_state._open_counts == std::array<int, 4>{1, 1, 1, 1},
           "unavailable candidate C and opened candidates must not be reopened");

    const int checks_after_hits = env_state._has_char_calls;
    expect(resolve_state(cp_common_a) == state_common, "cached common codepoint should return candidate A");
    expect(resolve_state(cp_extra) == state_extra, "cached extra codepoint should return candidate D");
    expect(env_state._has_char_calls == checks_after_hits, "cached positive lookups must skip has_char checks");

    // 3. Different font_desc entries stay isolated.
    const font_desc bold_desc{16, font_weight::bold, font_family::ui};
    auto *const bold_common = cache_state.resolve(
        bold_desc, cp_common_a,
        [&](std::size_t i) {
            return env_state.open(i);
        },
        [&](mock_font *f, std::uint32_t codepoint) {
            return env_state.has_char(f, codepoint);
        });
    expect(bold_common && bold_common->_id == 0, "distinct font_desc should resolve independently");
    expect(env_state._open_counts[0] == 2, "distinct font_desc should open its own candidate slot");

    // 4. clear() closes every opened font exactly once and never closes unavailable slots.
    cache_state.clear([&](mock_font *font) {
        env_state.close(font);
    });
    expect(env_state._close_counts == std::array<int, 4>{2, 1, 0, 1},
           "clear must close every opened candidate exactly once and skip unavailable candidates");

    cache_common_first.clear([&](mock_font *font) {
        env_common_first.close(font);
    });
    cache_rare_first.clear([&](mock_font *font) {
        env_rare_first.close(font);
    });
    expect(env_common_first._close_counts == std::array<int, 4>{1, 1, 0, 0},
           "common-first clear should close only opened candidates A and B");
    expect(env_rare_first._close_counts == std::array<int, 4>{1, 1, 0, 0},
           "rare-first clear should close only opened candidates A and B");

    return 0;
}
