#include "TestFramework.h"
#include "livingcity/world/Arsenal.h"

namespace {
using namespace lc::arsenal;
constexpr Profile kits[]={
    {40,3,1,1,0,120000,50,4,46,18,9,8000,13,29,380},
    {16,15,3,7,3600,4200,65,3,51,12,3,2200,10,24,340},
    {96,22,4,1,0,180000,23,3,60,16,22,14000,26,35,460},
    {30,4,1,1,0,7200,54,7,31,14,6,5000,7,15,290}
};
LC_TEST(arsenal_validate_ranges_pattern_and_live_rounds) {
    for (auto p:kits) LC_CHECK(valid(p));
    auto p=kits[1];
    p.spread_mdeg=0;
    LC_CHECK_FALSE(valid(p));
    p=kits[0]; p.magazine=0;
    LC_CHECK_FALSE(valid(p));
    p=kits[2]; p.drop_cells=p.cell_cost-1;
    LC_CHECK_FALSE(valid(p));
    p=kits[3]; p.npc_range_cm=p.range_cm+1;
    LC_CHECK_FALSE(valid(p));
    p=kits[1]; p.pellets=1000;
    Magazine m{};
    LC_CHECK_FALSE(m.fire(p,0));
    LC_CHECK_EQ(m.shots,0);
}

LC_TEST(arsenal_reload_deadline_includes_last_shot_and_survives_lost_sight) {
    for (auto p:kits) {
        Magazine m{};
        lc::i32 t=100;
        for (lc::i32 i=0;i<p.magazine;++i) {
            LC_CHECK(m.fire(p,t));
            LC_CHECK_FALSE(m.fire(p,t));
            LC_CHECK_FALSE(m.fire(p,t+p.cooldown_ticks-1));
            LC_CHECK_EQ(m.shots,i+1);
            if (i+1<p.magazine) {
                LC_CHECK_FALSE(m.reloading(t));
                LC_CHECK_EQ(m.used,i+1);
                // No firing attempts during an interruption.
                t+=p.cooldown_ticks+160;
            }
        }
        LC_CHECK(m.reloading(t));
        LC_CHECK_FALSE(m.fire(p,t+p.reload_ticks-1));
        LC_CHECK(m.fire(p,t+p.reload_ticks));
        LC_CHECK_EQ(m.shots,p.magazine+1);
        LC_CHECK_EQ(m.used,1);
    }
}

LC_TEST(arsenal_stays_behind_cover_then_retraces_the_route) {
    LC_CHECK(select(false,true,true)==Move::flank);
    LC_CHECK(select(false,true,false)==Move::idle);
    LC_CHECK(select(true,true,true)==Move::hide);
    LC_CHECK(select(true,false,true)==Move::flank);
    LC_CHECK(select(true,false,false)==Move::idle);
    LC_CHECK(advance(Move::hide,true,true,false)==Move::hide);
    LC_CHECK(advance(Move::hide,false,true,false)==Move::return_to_fire);
    LC_CHECK(advance(Move::return_to_fire,false,true,false)==Move::idle);
    LC_CHECK(advance(Move::flank,false,false,true)==Move::idle);
    LC_CHECK(advance(Move::hide,true,false,true)==Move::idle);
    LC_CHECK_EQ(side(3,1),-side(4,1));
    LC_CHECK_EQ(side(3,4),-side(3,1));
}

LC_TEST(arsenal_deterministic_bounded_trigger_requests) {
    for (auto p:kits) {
        Magazine rapid{}, sparse{};
        for (lc::i32 t=0;t<20000;++t) {
            if (sparse.can_fire(t)) LC_CHECK(sparse.fire(p,t));
            rapid.fire(p,t);
            LC_CHECK_EQ(rapid.shots,sparse.shots);
            LC_CHECK_EQ(rapid.used,sparse.used);
            LC_CHECK_EQ(rapid.reload_until,sparse.reload_until);
            LC_CHECK(rapid.used>=0 && rapid.used<p.magazine);
        }
    }
}
}
