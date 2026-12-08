#include <elt/core/geom.hpp>

#include "suite.hpp"

using namespace elt;

static_assert(pt{} == pt{0, 0} && ptf{1.25f, 2.5f} == ptf{1.25f, 2.5f});
static_assert(sz{10, 20} == sz{10, 20} && szf{10.5f, 20.5f} != szf{10.f, 20.f});
constexpr rect bounds{-2, 3, 8, 13};
static_assert(bounds.width() == 10 && bounds.height() == 10);
static_assert(bounds.contains({-2, 3}) && bounds.contains({7, 12}));
static_assert(!bounds.contains({8, 12}) && !bounds.contains({7, 13}));
static_assert(bounds.intersect({3, -2, 10, 9}) == rect{3, 3, 8, 9});
static_assert(bounds.intersect({8, 3, 12, 13}).empty());
static_assert(bounds.intersect({9, 3, 12, 13}).empty());
static_assert(rect{}.empty());

int elt::test::run_geom() {
    return 0;
}
