#pragma once

#include <elt/gfx/outline.hpp>
#include <elt/gfx/painter.hpp>

// Workbench glyphs (except select_arrow and brand_badge/brand_mark) derived from Material Symbols Outlined 24pt v2.987;
// Copyright 2026 Google LLC. Apache-2.0: see 3rdparty/material-symbols/LICENSE and NOTICE.
namespace elt::viewer {
    enum class symbol {
        folder_open,
        refresh,
        remove,
        crop_square,
        close,
        filter_none,
        account_tree,
        search,
        select_arrow,
        brand_badge,
        brand_mark
    };

    inline void symbol_icon(gfx::painter &p, symbol name, elt::rect box, gfx::color foreground, gfx::color background) {
        static constexpr gfx::outline_point folder_open[] = {
            {160, 800, true},  {139, 797, false}, {120, 790, false}, {104, 776, false}, {90, 760, false},
            {83, 741, false},  {80, 720, false},  {80, 240, false},  {83, 219, false},  {90, 200, false},
            {104, 184, false}, {120, 170, false}, {139, 163, false}, {160, 160, false}, {400, 160, false},
            {480, 240, false}, {800, 240, false}, {821, 243, false}, {840, 250, false}, {856, 264, false},
            {870, 280, false}, {877, 299, false}, {880, 320, false}, {447, 320, false}, {367, 240, false},
            {160, 240, false}, {160, 720, false}, {256, 400, false}, {940, 400, false}, {837, 743, false},
            {830, 759, false}, {820, 773, false}, {808, 784, false}, {793, 793, false}, {777, 798, false},
            {760, 800, false}, {244, 720, true},  {760, 720, false}, {832, 480, false}, {316, 480, false},
        };
        static constexpr gfx::outline_point refresh[] = {
            {480, 800, true},  {436, 797, false}, {395, 790, false}, {356, 777, false}, {320, 759, false},
            {285, 735, false}, {253, 707, false}, {225, 675, false}, {201, 640, false}, {183, 604, false},
            {170, 565, false}, {163, 524, false}, {160, 480, false}, {163, 436, false}, {170, 395, false},
            {183, 356, false}, {201, 320, false}, {225, 285, false}, {253, 253, false}, {285, 225, false},
            {320, 201, false}, {356, 183, false}, {395, 170, false}, {436, 163, false}, {480, 160, false},
            {525, 163, false}, {569, 173, false}, {612, 188, false}, {652, 210, false}, {688, 237, false},
            {720, 270, false}, {720, 160, false}, {800, 160, false}, {800, 440, false}, {520, 440, false},
            {520, 360, false}, {688, 360, false}, {664, 325, false}, {635, 296, false}, {600, 272, false},
            {562, 254, false}, {522, 244, false}, {480, 240, false}, {441, 243, false}, {405, 251, false},
            {371, 265, false}, {339, 285, false}, {310, 310, false}, {285, 339, false}, {265, 371, false},
            {251, 405, false}, {243, 441, false}, {240, 480, false}, {243, 519, false}, {251, 555, false},
            {265, 589, false}, {285, 621, false}, {310, 650, false}, {339, 675, false}, {371, 695, false},
            {405, 709, false}, {441, 717, false}, {480, 720, false}, {518, 717, false}, {553, 709, false},
            {587, 695, false}, {619, 676, false}, {648, 652, false}, {672, 625, false}, {691, 594, false},
            {706, 560, false}, {790, 560, false}, {776, 601, false}, {758, 639, false}, {736, 673, false},
            {708, 705, false}, {676, 733, false}, {641, 757, false}, {603, 776, false}, {564, 789, false},
            {523, 797, false},
        };
        static constexpr gfx::outline_point remove[] = {
            {200, 520, true},
            {200, 440, false},
            {760, 440, false},
            {760, 520, false},
        };
        static constexpr gfx::outline_point crop_square[] = {
            {200, 840, true},  {179, 837, false}, {160, 830, false}, {144, 816, false}, {130, 800, false},
            {123, 781, false}, {120, 760, false}, {120, 200, false}, {123, 179, false}, {130, 160, false},
            {144, 144, false}, {160, 130, false}, {179, 123, false}, {200, 120, false}, {760, 120, false},
            {781, 123, false}, {800, 130, false}, {816, 144, false}, {830, 160, false}, {837, 179, false},
            {840, 200, false}, {840, 760, false}, {837, 781, false}, {830, 800, false}, {816, 816, false},
            {800, 830, false}, {781, 837, false}, {760, 840, false}, {200, 760, true},  {760, 760, false},
            {760, 200, false}, {200, 200, false},
        };
        static constexpr gfx::outline_point close[] = {
            {256, 760, true},  {200, 704, false}, {424, 480, false}, {200, 256, false},
            {256, 200, false}, {480, 424, false}, {704, 200, false}, {760, 256, false},
            {536, 480, false}, {760, 704, false}, {704, 760, false}, {480, 536, false},
        };
        static constexpr gfx::outline_point filter_none[] = {
            {320, 720, true},  {299, 717, false}, {280, 710, false}, {264, 696, false}, {250, 680, false},
            {243, 661, false}, {240, 640, false}, {240, 160, false}, {243, 139, false}, {250, 120, false},
            {264, 104, false}, {280, 90, false},  {299, 83, false},  {320, 80, false},  {800, 80, false},
            {821, 83, false},  {840, 90, false},  {856, 104, false}, {870, 120, false}, {877, 139, false},
            {880, 160, false}, {880, 640, false}, {877, 661, false}, {870, 680, false}, {856, 696, false},
            {840, 710, false}, {821, 717, false}, {800, 720, false}, {320, 640, true},  {800, 640, false},
            {800, 160, false}, {320, 160, false}, {160, 880, true},  {139, 877, false}, {120, 870, false},
            {104, 856, false}, {90, 840, false},  {83, 821, false},  {80, 800, false},  {80, 240, false},
            {160, 240, false}, {160, 800, false}, {720, 800, false}, {720, 880, false},
        };
        static constexpr gfx::outline_point account_tree[] = {
            {600, 840, true},  {600, 720, false}, {440, 720, false}, {440, 320, false}, {360, 320, false},
            {360, 440, false}, {80, 440, false},  {80, 120, false},  {360, 120, false}, {360, 240, false},
            {600, 240, false}, {600, 120, false}, {880, 120, false}, {880, 440, false}, {600, 440, false},
            {600, 320, false}, {520, 320, false}, {520, 640, false}, {600, 640, false}, {600, 520, false},
            {880, 520, false}, {880, 840, false}, {680, 360, true},  {800, 360, false}, {800, 200, false},
            {680, 200, false}, {680, 760, true},  {800, 760, false}, {800, 600, false}, {680, 600, false},
            {160, 360, true},  {280, 360, false}, {280, 200, false}, {160, 200, false},
        };
        static constexpr gfx::outline_point search[] = {
            {784, 840, true},  {532, 588, false}, {500, 610, false}, {463, 626, false}, {423, 636, false},
            {380, 640, false}, {338, 637, false}, {298, 628, false}, {261, 613, false}, {227, 592, false},
            {196, 564, false}, {168, 533, false}, {147, 499, false}, {132, 462, false}, {123, 422, false},
            {120, 380, false}, {123, 338, false}, {132, 298, false}, {147, 261, false}, {168, 227, false},
            {196, 196, false}, {227, 168, false}, {261, 147, false}, {298, 132, false}, {338, 123, false},
            {380, 120, false}, {422, 123, false}, {462, 132, false}, {499, 147, false}, {533, 168, false},
            {564, 196, false}, {592, 227, false}, {613, 261, false}, {628, 298, false}, {637, 338, false},
            {640, 380, false}, {636, 423, false}, {626, 463, false}, {610, 500, false}, {588, 532, false},
            {840, 784, false}, {380, 560, true},  {416, 557, false}, {449, 547, false}, {480, 530, false},
            {508, 508, false}, {530, 480, false}, {547, 449, false}, {557, 416, false}, {560, 380, false},
            {557, 344, false}, {547, 311, false}, {530, 280, false}, {508, 252, false}, {480, 230, false},
            {449, 213, false}, {416, 203, false}, {380, 200, false}, {344, 203, false}, {311, 213, false},
            {280, 230, false}, {252, 252, false}, {230, 280, false}, {213, 311, false}, {203, 344, false},
            {200, 380, false}, {203, 416, false}, {213, 449, false}, {230, 480, false}, {252, 508, false},
            {280, 530, false}, {311, 547, false}, {344, 557, false},
        };
        static constexpr gfx::outline_point select_arrow[] = {
            {263, 409, true},  {255, 398, false}, {252, 384, false}, {255, 370, false}, {263, 359, false},
            {274, 351, false}, {288, 348, false}, {302, 351, false}, {313, 359, false}, {480, 525, false},
            {647, 359, false}, {658, 351, false}, {672, 348, false}, {686, 351, false}, {697, 359, false},
            {705, 370, false}, {708, 384, false}, {705, 398, false}, {697, 409, false}, {505, 601, false},
            {494, 609, false}, {480, 612, false}, {466, 609, false}, {455, 601, false},
        };
        static constexpr gfx::outline_point brand_badge[] = {
            {0, 192, true},    {4, 155, false},   {15, 119, false},  {32, 85, false},   {56, 56, false},
            {85, 32, false},   {119, 15, false},  {155, 4, false},   {192, 0, false},   {768, 0, false},
            {805, 4, false},   {841, 15, false},  {875, 32, false},  {904, 56, false},  {928, 85, false},
            {945, 119, false}, {956, 155, false}, {960, 192, false}, {960, 768, false}, {956, 805, false},
            {945, 841, false}, {928, 875, false}, {904, 904, false}, {875, 928, false}, {841, 945, false},
            {805, 956, false}, {768, 960, false}, {192, 960, false}, {155, 956, false}, {119, 945, false},
            {85, 928, false},  {56, 904, false},  {32, 875, false},  {15, 841, false},  {4, 805, false},
            {0, 768, false},
        };
        // E mark: Space Grotesk Medium, 11dp on the 20dp design badge.
        // Copyright 2020 The Space Grotesk Project Authors; see 3rdparty/space-grotesk/OFL.txt.
        static constexpr gfx::outline_point brand_mark[] = {
            {366, 672, true},  {366, 302, false}, {599, 302, false}, {599, 354, false},
            {423, 354, false}, {423, 460, false}, {584, 460, false}, {584, 512, false},
            {423, 512, false}, {423, 620, false}, {602, 620, false}, {602, 672, false},
        };
        switch (name) {
            case symbol::folder_open:
                gfx::draw_outline(p, box, folder_open, foreground, background);
                break;
            case symbol::refresh:
                gfx::draw_outline(p, box, refresh, foreground, background);
                break;
            case symbol::remove:
                gfx::draw_outline(p, box, remove, foreground, background);
                break;
            case symbol::crop_square:
                gfx::draw_outline(p, box, crop_square, foreground, background);
                break;
            case symbol::close:
                gfx::draw_outline(p, box, close, foreground, background);
                break;
            case symbol::filter_none:
                gfx::draw_outline(p, box, filter_none, foreground, background);
                break;
            case symbol::account_tree:
                gfx::draw_outline(p, box, account_tree, foreground, background);
                break;
            case symbol::search:
                gfx::draw_outline(p, box, search, foreground, background);
                break;
            case symbol::select_arrow:
                gfx::draw_outline(p, box, select_arrow, foreground, background);
                break;
            case symbol::brand_mark:
                gfx::draw_outline(p, box, brand_mark, foreground, background);
                break;
            case symbol::brand_badge:
                gfx::draw_outline(p, box, brand_badge, foreground, background);
                break;
        }
    }
}  // namespace elt::viewer
