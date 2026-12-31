#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <elt/gfx/font.hpp>
#include <unordered_map>
#include <vector>

namespace elt::render::x11 {

    enum class fallback_state {
        unopened,
        opened,
        unavailable,
    };

    template <class font_ptr, std::size_t candidate_count>
    class cjk_fallback_cache {
        public:
            struct candidate_slot {
                    fallback_state _state = fallback_state::unopened;
                    font_ptr _font{};
            };

            struct desc_entry {
                    gfx::font_desc _desc;
                    std::array<candidate_slot, candidate_count> _candidates{};
                    std::unordered_map<std::uint32_t, int> _char_fallback;
            };

            template <class open_fn, class has_char_fn>
            font_ptr resolve(gfx::font_desc desc, std::uint32_t codepoint, open_fn &&open_candidate,
                             has_char_fn &&has_char) {
                auto &entry = entry_for(desc);
                if (const auto it = entry._char_fallback.find(codepoint); it != entry._char_fallback.end()) {
                    if (it->second < 0)
                        return font_ptr{};
                    return entry._candidates[static_cast<std::size_t>(it->second)]._font;
                }
                for (std::size_t index = 0; index < candidate_count; ++index) {
                    auto &slot = entry._candidates[index];
                    if (slot._state == fallback_state::unopened) {
                        slot._font = open_candidate(index);
                        slot._state = slot._font ? fallback_state::opened : fallback_state::unavailable;
                    }
                    if (slot._state == fallback_state::opened && has_char(slot._font, codepoint)) {
                        entry._char_fallback.emplace(codepoint, static_cast<int>(index));
                        return slot._font;
                    }
                }
                entry._char_fallback.emplace(codepoint, -1);
                return font_ptr{};
            }

            template <class close_fn>
            void clear(close_fn &&close_font) {
                for (auto &entry : _entries) {
                    for (auto &slot : entry._candidates) {
                        if (slot._state == fallback_state::opened && slot._font)
                            close_font(slot._font);
                        slot._font = font_ptr{};
                        slot._state = fallback_state::unopened;
                    }
                    entry._char_fallback.clear();
                }
                _entries.clear();
            }

        private:
            desc_entry &entry_for(gfx::font_desc desc) {
                for (auto &entry : _entries)
                    if (entry._desc == desc)
                        return entry;
                _entries.push_back(desc_entry{desc, {}, {}});
                return _entries.back();
            }

            std::vector<desc_entry> _entries;
    };

}  // namespace elt::render::x11
