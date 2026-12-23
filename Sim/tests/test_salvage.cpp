#include "TestFramework.h"
#include "livingcity/world/Salvage.h"

namespace {
using namespace lc::salvage;
constexpr Rules supply{18,220,95,16,100,120,900};
constexpr auto take(lc::i32 age,lc::i32 distance,bool loose=true,bool clear=true) {
    return claim(supply,age,distance,loose,clear,false,0,false,24);
}

LC_TEST(salvage_requires_a_visible_landed_nearby_rifle) {
    LC_CHECK(valid(supply));
    LC_CHECK(take(15,100).action==Transfer::none);
    LC_CHECK(take(16,220).action==Transfer::collect);
    LC_CHECK(take(400,221).action==Transfer::none);
    LC_CHECK(take(50,40,true,false).action==Transfer::none);
    LC_CHECK(take(120,-1).action==Transfer::none);
    LC_CHECK(take(900,10).action==Transfer::none);
    LC_CHECK(take(899,10).give_carbine);
    LC_CHECK_EQ(take(899,10).cells,18);
}

LC_TEST(salvage_one_weapon_no_free_refills_or_inventory_overflow) {
    const auto top=claim(supply,25,100,true,true,false,0,true,996);
    LC_CHECK(top.action==Transfer::collect);
    LC_CHECK_FALSE(top.give_carbine);
    LC_CHECK_EQ(top.cells,3);
    LC_CHECK(claim(supply,25,100,true,true,false,0,true,999).action==Transfer::none);
    const auto gun=claim(supply,25,100,true,true,false,0,false,999);
    LC_CHECK(gun.give_carbine);
    LC_CHECK_EQ(gun.cells,0);
    LC_CHECK(claim(supply,25,100,true,true,false,0,false,-1).action==Transfer::none);
    auto bad=supply;
    bad.cells=0;
    LC_CHECK(claim(bad,25,100,true,true,false,0,false,5).action==Transfer::none);
}

LC_TEST(salvage_recovery_needs_time_unblocked_path_and_reach) {
    for (lc::i32 t=0;t<300;++t) {
        const auto r=claim(supply,250+t,95,true,true,true,t,false,0);
        LC_CHECK_EQ(r.action==Transfer::recover,t>=100&&t<220);
        LC_CHECK_FALSE(r.give_carbine);
        LC_CHECK_EQ(r.cells,0);
    }
    LC_CHECK(claim(supply,201,96,true,true,true,101,false,0).action==Transfer::none);
    LC_CHECK(claim(supply,201,50,true,false,true,101,false,0).action==Transfer::none);
}

LC_TEST(salvage_same_tick_contention_has_one_winner_in_either_order) {
    for(int first=0;first<3;++first) {
        bool available=true;
        int winners=0;
        for(int i=0;i<3;++i) {
            const bool npc=(first+i)%3==0;
            const auto r=claim(supply,300,60,available,true,npc,102,false,30);
            if(r.action==Transfer::none)continue;
            LC_CHECK_EQ(i,0);
            LC_CHECK_EQ(npc,r.action==Transfer::recover);
            LC_CHECK_EQ(r.give_carbine,!npc);
            available=false;
            ++winners;
        }
        LC_CHECK_EQ(winners,1);
    }
}
}
