#include "TestFramework.h"
#include "livingcity/world/BodyTrace.h"
#include <limits>

namespace {
using lc::bodytrace::intersect;
using lc::bodytrace::miss;
using lc::bodytrace::Point;

LC_TEST(bodytrace_cylinder_and_both_rounded_tips) {
    constexpr Point a{2000, 0, -200}, b{2000, 0, 200};
    LC_CHECK_EQ(intersect(a,b,70,3000),1930);
    LC_CHECK_EQ(intersect(b,a,70,3000),1930);
    LC_CHECK_EQ(intersect({2000,0,30},{2000,0,300},50,3000),1960);
    LC_CHECK_EQ(intersect({2000,0,-300},{2000,0,-30},50,3000),1960);
    LC_CHECK_EQ(intersect({2000,0,51},{2000,0,300},50,3000),miss);
}

LC_TEST(bodytrace_partial_cover_and_gap_between_limbs) {
    LC_CHECK_EQ(intersect({300,0,-200},{300,0,200},60,239),miss);
    LC_CHECK_EQ(intersect({300,0,-200},{300,0,200},60,240),240);
    LC_CHECK_EQ(intersect({300,95,-200},{300,95,200},60,900),miss);
    LC_CHECK_EQ(intersect({300,-95,-200},{300,-95,200},60,900),miss);
    LC_CHECK_EQ(intersect({680,0,-200},{680,0,200},60,900),620);
}

LC_TEST(bodytrace_grazing_spheres_and_collinear_axes) {
    LC_CHECK_EQ(intersect({700,60,80},{700,60,80},100,1200),700);
    LC_CHECK_EQ(intersect({700,61,80},{700,61,80},100,1200),miss);
    LC_CHECK_EQ(intersect({900,0,0},{700,0,0},100,1200),600);
    LC_CHECK_EQ(intersect({-300,0,0},{300,0,0},10,1200),0);
    LC_CHECK_EQ(intersect({-300,0,0},{-12,0,0},10,1200),miss);
}

LC_TEST(bodytrace_oblique_crossing_is_orientation_independent) {
    for(int y=-130;y<=130;++y) {
        const Point a{3200,y,-230}, b{3350,y+90,370};
        LC_CHECK_EQ(intersect(a,b,80,5000),intersect(b,a,80,5000));
    }
    LC_CHECK_EQ(intersect({3000,0,-500},{4000,0,500},100,5000),3359);
}

LC_TEST(bodytrace_invalid_dimensions_and_coordinate_limits) {
    const Point p{200,0,0};
    LC_CHECK_EQ(intersect(p,p,0,200),miss);
    LC_CHECK_EQ(intersect(p,p,3,-10),miss);
    LC_CHECK_EQ(intersect({std::numeric_limits<lc::i32>::min(),0,0},p,60,4000),miss);
    LC_CHECK_EQ(intersect({9999999,0,-300},{9999999,0,300},100,10000000),9999899);
}
} // namespace
