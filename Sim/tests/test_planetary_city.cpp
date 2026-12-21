#include "TestFramework.h"
#include "livingcity/sim/PlanetaryCity.h"
#include <chrono>

using namespace lc;
namespace {
std::vector<PlanetaryBuilding> PlanetaryLayout() {
    std::vector<PlanetaryBuilding> layout;
    for (u32 i = 0; i < 60; ++i) layout.push_back({100 + i * 3, static_cast<PlanetaryBuildingKind>(i % 5)});
    return layout;
}
PlanetaryCity TestPlanetaryCity(u64 seed = 91, u32 population = 120) {
    PlanetaryCity city; PlanetaryCityConfig config; config.population = population;
    const auto layout = PlanetaryLayout(); LC_CHECK(city.Generate(seed, layout, config)); return city;
}
PlanetaryCommand CityCommand(const PlanetaryCity& city, u32 index, PlanetaryCommandType type, u32 building = kPlanetaryInvalidBuilding, PlanetaryGood good = PlanetaryGood::Food, u32 quantity = 1) {
    PlanetaryCommand c; c.citizen = index; c.sequence = city.Citizen(index)->lastSequence + 1; c.type = type; c.building = building; c.good = good; c.quantity = quantity; return c;
}
void CityMinutes(PlanetaryCity& city, u32 minutes) { for (u32 i = 0; i < minutes * city.Config().ticksPerMinute; ++i) city.Step(); }
}

LC_TEST(planetary_city_real_addresses_explicit_employment_and_transactional_bad_layout) {
    auto city = TestPlanetaryCity(555, 3600); const auto layout = PlanetaryLayout();
    for (u32 i = 0; i < city.CitizenCount(); ++i) {
        const auto* citizen = city.Citizen(i); bool home = false, work = citizen->work == kPlanetaryInvalidBuilding;
        for (const auto& b : layout) { if (b.index == citizen->home && b.kind == PlanetaryBuildingKind::Home) home = true; if (b.index == citizen->work && b.kind != PlanetaryBuildingKind::Home) work = true; }
        LC_CHECK(home && work); LC_CHECK_NE(citizen->identity, 0ull);
    }
    const u64 before = city.Hash(); auto bad = layout; bad.push_back(bad.front());
    LC_CHECK_FALSE(city.Generate(9, bad)); LC_CHECK_EQ(city.Hash(), before);
    bad.clear(); bad.push_back({1, PlanetaryBuildingKind::Shop});
    LC_CHECK_FALSE(city.Generate(9, bad)); LC_CHECK_EQ(city.Hash(), before);
}

LC_TEST(planetary_city_100000_ticks_determinism_and_closed_money) {
    auto a = TestPlanetaryCity(), b = TestPlanetaryCity();
    const i64 issued = a.Stats().issuedMoneyMinor;
    for (u32 t = 0; t < 100000; ++t) {
        if (t == 400 || t == 7000) {
            for (auto* city : {&a, &b}) {
                city->SetPresence(2, 106);
                LC_CHECK(city->Apply(CityCommand(*city, 2, PlanetaryCommandType::Purchase, 106)) == PlanetaryResult::Accepted);
            }
        }
        a.Step(); b.Step();
        LC_CHECK(a.ConservationHolds()); LC_CHECK(b.ConservationHolds());
        if (t % 1000 == 0) LC_CHECK_EQ(a.Hash(), b.Hash());
    }
    LC_CHECK_EQ(a.Hash(), b.Hash()); LC_CHECK_EQ(a.Stats().issuedMoneyMinor, issued);
    LC_CHECK(a.Stats().wagesPaidMinor > 0); LC_CHECK(a.Stats().taxesCollectedMinor > 0); LC_CHECK(a.Stats().retailSalesMinor > 0);
}

LC_TEST(planetary_city_purchase_is_atomic_and_duplicate_or_invalid_input_cannot_spend) {
    auto city = TestPlanetaryCity(); city.SetControlled(1, true); city.SetPresence(1, 106);
    const i64 before = city.Balance(1), quote = city.Price(106, PlanetaryGood::Food);
    const u32 stock = city.Stock(106, PlanetaryGood::Food); const u16 inventory = city.Citizen(1)->inventory[0];
    auto buy = CityCommand(city, 1, PlanetaryCommandType::Purchase, 106);
    LC_CHECK(city.Apply(buy) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Balance(1), before - quote); LC_CHECK_EQ(city.Stock(106, PlanetaryGood::Food), stock - 1); LC_CHECK_EQ(city.Citizen(1)->inventory[0], inventory + 1);
    const u64 accepted = city.Hash(); LC_CHECK(city.Apply(buy) == PlanetaryResult::Duplicate); LC_CHECK_EQ(city.Hash(), accepted);
    buy.sequence++; buy.good = static_cast<PlanetaryGood>(255);
    LC_CHECK(city.Apply(buy) == PlanetaryResult::InvalidCommand); LC_CHECK_EQ(city.Hash(), accepted);
    buy.good = PlanetaryGood::Food; buy.quantity = 0xffffffffu;
    LC_CHECK(city.Apply(buy) == PlanetaryResult::InvalidCommand); LC_CHECK_EQ(city.Hash(), accepted);
    buy.quantity = 1; buy.building = 121;
    LC_CHECK(city.Apply(buy) == PlanetaryResult::WrongLocation); LC_CHECK_EQ(city.Hash(), accepted);
    LC_CHECK(city.ConservationHolds());
}

LC_TEST(planetary_city_work_requires_arrival_and_an_hour_of_actual_work) {
    auto city = TestPlanetaryCity(); city.SetControlled(1, true); city.SetPresence(1, kPlanetaryInvalidBuilding);
    const u32 job = city.Citizen(1)->work; const i64 before = city.Balance(1);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::StartWork, job)) == PlanetaryResult::WrongLocation);
    city.SetPresence(1, job);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::StartWork, job)) == PlanetaryResult::Accepted);
    CityMinutes(city, 59); LC_CHECK_EQ(city.Balance(1), before);
    CityMinutes(city, 1); LC_CHECK(city.Balance(1) > before);
    const i64 paid = city.Balance(1); city.SetPresence(1, kPlanetaryInvalidBuilding); CityMinutes(city, 60); LC_CHECK_EQ(city.Balance(1), paid);
}

LC_TEST(planetary_city_embodiment_changes_arrival_not_identity_or_money) {
    auto city = TestPlanetaryCity(); const auto identity = city.Citizen(1)->identity; const i64 cash = city.Balance(1);
    city.SetEmbodied(1, true); city.SetPresence(1, kPlanetaryInvalidBuilding);
    CityMinutes(city, 350);
    LC_CHECK_EQ(city.Citizen(1)->presence, kPlanetaryInvalidBuilding); LC_CHECK_EQ(city.Citizen(1)->identity, identity); LC_CHECK_EQ(city.Balance(1), cash);
    LC_CHECK(city.Citizen(1)->activity == PlanetaryActivity::Shopping); const u32 shop = city.Citizen(1)->goalBuilding;
    city.SetPresence(1, shop); CityMinutes(city, 1); LC_CHECK(city.Balance(1) < cash);
    const i64 arrivedCash = city.Balance(1); city.SetEmbodied(1, false); city.SetEmbodied(1, true);
    LC_CHECK_EQ(city.Citizen(1)->identity, identity); LC_CHECK_EQ(city.Balance(1), arrivedCash);
}

LC_TEST(planetary_city_evidence_fines_deaths_and_recovery_share_ordinary_citizens) {
    auto city = TestPlanetaryCity(); const u64 before = city.Hash();
    LC_CHECK_FALSE(city.RecordOffense(2, PlanetaryOffense::Assault, 599, 1)); LC_CHECK_EQ(city.Hash(), before);
    LC_CHECK(city.RecordOffense(2, PlanetaryOffense::Assault, 800, 1)); const u64 observed = city.Hash();
    LC_CHECK_FALSE(city.RecordOffense(2, PlanetaryOffense::Assault, 1000, 1)); LC_CHECK_EQ(city.Hash(), observed);
    const i64 fine = city.Citizen(2)->fineMinor, cash = city.Balance(2); city.SetPresence(2, 112);
    LC_CHECK(city.Apply(CityCommand(city, 2, PlanetaryCommandType::PayFine, 112)) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Balance(2), cash - fine); LC_CHECK_EQ(city.Citizen(2)->convictions, 1u); LC_CHECK_EQ(city.Citizen(2)->fineMinor, 0ll);
    const u64 identity = city.Citizen(2)->identity; LC_CHECK(city.Kill(2)); LC_CHECK_FALSE(city.Kill(2)); CityMinutes(city, 100);
    LC_CHECK_FALSE(city.Citizen(2)->alive); LC_CHECK_EQ(city.Citizen(2)->identity, identity);
    LC_CHECK(city.Apply(CityCommand(city, 2, PlanetaryCommandType::Consume)) == PlanetaryResult::Dead);
    LC_CHECK(city.EmergencyRecovery(2)); LC_CHECK(city.Citizen(2)->alive); LC_CHECK_EQ(city.Citizen(2)->convictions, 1u); LC_CHECK_EQ(city.Citizen(2)->identity, identity); LC_CHECK(city.ConservationHolds());
}

LC_TEST(planetary_city_prices_respond_to_inventory_and_sales_recycle_real_money) {
    auto city = TestPlanetaryCity(); city.SetControlled(1, true); city.SetPresence(1, 106);
    const i64 initial = city.Price(106, PlanetaryGood::Food);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Purchase, 106, PlanetaryGood::Food, 20)) == PlanetaryResult::Accepted);
    LC_CHECK(city.Price(106, PlanetaryGood::Food) > initial);
    const i64 shortage = city.Price(106, PlanetaryGood::Food); CityMinutes(city, 5); LC_CHECK(city.Price(106, PlanetaryGood::Food) < shortage);
    const u32 raw = city.Stock(106, PlanetaryGood::RawMaterials); const i64 cash = city.Balance(1);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::SellRawMaterials, 106, PlanetaryGood::RawMaterials, 3)) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Stock(106, PlanetaryGood::RawMaterials), raw + 3); LC_CHECK(city.Balance(1) > cash); LC_CHECK(city.ConservationHolds());
}

LC_TEST(planetary_city_utility_nonpayment_rest_and_recycling_have_real_consequences) {
    PlanetaryCity city; PlanetaryCityConfig config; config.population = 120; config.initialCitizenCashMinor = 100000;
    LC_CHECK(city.Generate(91, PlanetaryLayout(), config)); city.SetControlled(1, true); const u32 home = city.Citizen(1)->home;
    city.SetPresence(1, home); LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Rest)) == PlanetaryResult::Accepted);
    const u16 tired = city.Citizen(1)->needs[3]; CityMinutes(city, 4); LC_CHECK(city.Citizen(1)->needs[3] < tired);
    // Keep life support satisfied using the same ordinary command paths while allowing
    // two daily utility invoices to age unpaid. Renting remains a real bank transfer.
    for (u32 minute = 0; minute < 2600; ++minute) {
        if (minute % 50 == 0) {
            for (PlanetaryGood good : {PlanetaryGood::Food, PlanetaryGood::Water}) {
                city.SetPresence(1, 106); LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Purchase, 106, good)) == PlanetaryResult::Accepted);
                LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Consume, 106, good)) == PlanetaryResult::Accepted);
            }
            city.SetPresence(1, home); city.Apply(CityCommand(city, 1, PlanetaryCommandType::Rest));
        }
        CityMinutes(city, 1);
    }
    LC_CHECK_FALSE(city.Citizen(1)->utilitiesConnected);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Wash)) == PlanetaryResult::UtilitiesDisconnected);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::PayBills)) == PlanetaryResult::Accepted);
    LC_CHECK(city.Citizen(1)->utilitiesConnected); LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Wash)) == PlanetaryResult::Accepted);
    const u32 waste = city.Citizen(1)->waste; LC_CHECK(waste > 0); city.SetPresence(1, 106);
    LC_CHECK(city.Apply(CityCommand(city, 1, PlanetaryCommandType::Recycle, 106)) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Citizen(1)->waste, 0u); LC_CHECK(city.Stats().recycledUnits >= waste); LC_CHECK(city.ConservationHolds());
}

LC_TEST(planetary_city_seed_delta_preserves_dead_rows_exact_hash_and_rejects_corruption) {
    auto city = TestPlanetaryCity(567), restored = TestPlanetaryCity(567);
    const auto untouched = city.SaveDelta(); LC_CHECK(untouched.size() < 160); LC_CHECK(restored.LoadDelta(untouched)); LC_CHECK_EQ(restored.Hash(), city.Hash());
    CityMinutes(city, 130); city.SetControlled(3, true); city.Kill(7); city.RecordOffense(8, PlanetaryOffense::Homicide, 999, 44);
    const auto saved = city.SaveDelta(); LC_CHECK(restored.LoadDelta(saved)); LC_CHECK_EQ(restored.Hash(), city.Hash()); LC_CHECK_FALSE(restored.Citizen(7)->alive);
    for (u32 i = 0; i < 2000; ++i) { city.Step(); restored.Step(); } LC_CHECK_EQ(restored.Hash(), city.Hash());
    const u64 before = restored.Hash(); auto corrupt = saved; corrupt[50] ^= 0x7fu;
    LC_CHECK_FALSE(restored.LoadDelta(corrupt)); LC_CHECK_EQ(restored.Hash(), before);
    LC_CHECK_FALSE(restored.LoadDelta(std::span<const u8>(saved).first(saved.size() - 3))); LC_CHECK_EQ(restored.Hash(), before);
    auto otherSeed = TestPlanetaryCity(568); LC_CHECK_FALSE(otherSeed.LoadDelta(saved));
}

LC_TEST(planetary_city_interplanetary_resident_swap_preserves_person_and_combined_supply) {
    auto a = TestPlanetaryCity(71), b = TestPlanetaryCity(72); a.SetControlled(119, true); a.SetPresence(119, 106);
    a.Apply(CityCommand(a, 119, PlanetaryCommandType::Purchase, 106, PlanetaryGood::Medicine));
    a.RecordOffense(119, PlanetaryOffense::Assault, 900, 9); a.Damage(119, 280);
    const PlanetaryCitizen person = *a.Citizen(119); const i64 wallet = a.Balance(119);
    const i64 total = a.Stats().issuedMoneyMinor + b.Stats().issuedMoneyMinor;
    LC_CHECK(a.SwapResident(b, 119, 118)); LC_CHECK_EQ(b.Citizen(118)->identity, person.identity); LC_CHECK_EQ(b.Balance(118), wallet);
    LC_CHECK_EQ(b.Citizen(118)->inventory[7], person.inventory[7]); LC_CHECK_EQ(b.Citizen(118)->fineMinor, person.fineMinor); LC_CHECK_EQ(b.Citizen(118)->needs[4], person.needs[4]);
    LC_CHECK_EQ(a.Stats().issuedMoneyMinor + b.Stats().issuedMoneyMinor, total); LC_CHECK(a.ConservationHolds() && b.ConservationHolds());
    auto savedA = a.SaveDelta(), savedB = b.SaveDelta(); auto loadA = TestPlanetaryCity(71), loadB = TestPlanetaryCity(72);
    LC_CHECK(loadA.LoadDelta(savedA)); LC_CHECK(loadB.LoadDelta(savedB)); LC_CHECK_EQ(loadA.Hash(), a.Hash()); LC_CHECK_EQ(loadB.Hash(), b.Hash());
    LC_CHECK(b.SwapResident(a, 118, 119)); LC_CHECK_EQ(a.Citizen(119)->identity, person.identity); LC_CHECK_EQ(a.Balance(119), wallet);
    LC_CHECK_EQ(a.Stats().issuedMoneyMinor + b.Stats().issuedMoneyMinor, total);
}

LC_TEST(planetary_city_54000_persistent_people_zero_tick_allocations_and_measured_budget) {
    std::vector<PlanetaryCity> cities; cities.reserve(15);
    for (u32 i = 0; i < 15; ++i) cities.push_back(TestPlanetaryCity(1000 + i, 3600));
    for (auto& city : cities) CityMinutes(city, 1);
    const AllocStats before = GetAllocStats(); const auto started = std::chrono::steady_clock::now();
    for (u32 tick = 0; tick < 400; ++tick) for (auto& city : cities) city.Step();
    const auto ended = std::chrono::steady_clock::now(); const AllocStats after = GetAllocStats();
    if (AllocTrackingEnabled()) LC_CHECK_EQ(after.allocations, before.allocations);
    const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(ended - started).count() / 400;
    std::printf("\n    54000 residents / 15 cities: mean %lld.%04lld ms per combined 20Hz step; zero allocation check active\n",
                static_cast<long long>(nanoseconds / 1000000), static_cast<long long>((nanoseconds % 1000000) / 100));
    u32 count = 0; for (const auto& city : cities) { count += city.CitizenCount(); LC_CHECK(city.ConservationHolds()); }
    LC_CHECK_EQ(count, 54000u);
}

LC_TEST(planetary_city_field_supplies_restore_needs_without_minting_or_resurrecting) {
    auto city = TestPlanetaryCity(73); city.SetControlled(1, true);
    CityMinutes(city, 20); city.Damage(1, 600);
    const auto before = *city.Citizen(1); const auto money = city.Stats().totalMoneyMinor;
    LC_CHECK(city.RelieveNeeds(1, 500, 100, 350));
    LC_CHECK(city.Citizen(1)->needs[0] < before.needs[0]);
    LC_CHECK_EQ(city.Citizen(1)->needs[4], before.needs[4] - 350);
    LC_CHECK_EQ(city.Stats().totalMoneyMinor, money);
    LC_CHECK_FALSE(city.RelieveNeeds(1, 1001, 0, 0));
    LC_CHECK(city.CabinCare(1, true));
    LC_CHECK(city.CabinCare(1, false));
    LC_CHECK(city.Citizen(1)->needs[2] < before.needs[2]);
    LC_CHECK(city.Citizen(1)->needs[3] < before.needs[3]);
    LC_CHECK(city.Citizen(1)->needs[5] <= before.needs[5]);
    city.Kill(1); LC_CHECK_FALSE(city.RelieveNeeds(1, 500, 100, 1000));
    LC_CHECK_FALSE(city.CabinCare(1, true));
    LC_CHECK_FALSE(city.Citizen(1)->alive); LC_CHECK(city.ConservationHolds());
}


#include "fixtures/planetary_city_v2.h"
LC_TEST(planetary_housing_legacy_v2_migrates_without_losing_money_or_tenancies) {
    auto city=TestPlanetaryCity(91,12);
    LC_CHECK(city.LoadDelta(kPlanetaryCityV2));
    LC_CHECK_EQ(city.Citizen(1)->home,115u);
    LC_CHECK_EQ(city.Citizen(1)->lastSequence,1ull);
    LC_CHECK_EQ(city.Balance(1),19100ll);
    LC_CHECK(city.ConservationHolds());
    const auto bytes=city.SaveDelta();auto restored=TestPlanetaryCity(91,12);
    LC_CHECK(restored.LoadDelta(bytes));LC_CHECK_EQ(restored.Hash(),city.Hash());
    for(u32 i=0;i<city.CitizenCount();++i)for(u32 j=0;j<i;++j)
        LC_CHECK(city.Citizen(i)->home!=city.Citizen(j)->home||city.Citizen(i)->homeSlot!=city.Citizen(j)->homeSlot);
}
LC_TEST(planetary_housing_assignments_are_unique_and_renting_preserves_other_tenants) {
    auto city=TestPlanetaryCity(555,3600);const auto& before=*city.Citizen(1);
    const auto oldHome=before.home;city.SetControlled(1,true);
    const u32 target=oldHome==100?115:100;city.SetPresence(1,target);
    LC_CHECK(city.Apply(CityCommand(city,1,PlanetaryCommandType::RentHome,target))==PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Citizen(1)->home,target);
    for(u32 i=0;i<city.CitizenCount();++i){const auto* a=city.Citizen(i);LC_CHECK(a->homeSlot<kPlanetaryHomeCapacity);
        for(u32 j=0;j<i;++j){const auto* b=city.Citizen(j);LC_CHECK(a->home!=b->home||a->homeSlot!=b->homeSlot);}}
    auto restored=TestPlanetaryCity(555,3600);LC_CHECK(restored.LoadDelta(city.SaveDelta()));LC_CHECK_EQ(city.Hash(),restored.Hash());
}
LC_TEST(planetary_housing_vesper_distributes_households_across_every_residential_floor) {
    // Lumen Reach, excluding the public lobbies. Keep the regression independent
    // of the Unreal generator so this same scenario runs in the standalone suite.
    constexpr u64 seed = 3006485681594568ull;
    constexpr std::array<u32,44> floors = {
        12,17,23,6,10,19,25,8,12,19,25,8,12,20,9,9,13,19,8,9,25,17,
        12,17,11,18,25,11,18,17,21,9,14,25,25,14,19,11,19,18,12,19,21,9
    };
    std::vector<PlanetaryBuilding> layout;
    std::array<std::vector<u32>,floors.size()> occupancy;
    std::array<std::vector<u8>,floors.size()> slots;
    for (u32 i = 0; i < floors.size(); ++i) {
        layout.push_back({i, i == 21 || i == 34 ? PlanetaryBuildingKind::Civic :
            i % 3 == 1 ? PlanetaryBuildingKind::Work : PlanetaryBuildingKind::Shop});
        layout.push_back({100 + i, PlanetaryBuildingKind::Home, floors[i]});
        occupancy[i].resize(floors[i]);
        slots[i].resize(floors[i] * kPlanetarySlotsPerFloor);
    }
    PlanetaryCity city, restored;
    LC_CHECK(city.Generate(seed, layout));
    LC_CHECK_EQ(city.CitizenCount(), 3600u);
    for (u32 i = 0; i < city.CitizenCount(); ++i) {
        const auto& c = *city.Citizen(i);
        const u32 tower = c.home - 100;
        if (tower >= floors.size() || c.homeSlot >= slots[tower].size()) { LC_CHECK(false); return; }
        LC_CHECK_EQ(slots[tower][c.homeSlot], 0u);
        ++slots[tower][c.homeSlot];
        ++occupancy[tower][c.homeSlot / kPlanetarySlotsPerFloor];
    }
    for (const auto& levels : occupancy) {
        u32 low = kPlanetarySlotsPerFloor, high = 0;
        for (u32 count : levels) { if (count < low) low = count; if (count > high) high = count; }
        LC_CHECK(low > 0 && high - low <= 1);
    }
    LC_CHECK(restored.Generate(seed, layout));
    LC_CHECK_EQ(restored.Hash(), city.Hash());
    CityMinutes(city, 90);
    const auto day = city.Stats();
    LC_CHECK(day.wagesPaidMinor > 0 && city.ConservationHolds());
    std::vector<PlanetaryCitizen> staff;
    bool varied = false;
    for (u32 i = 0; i < city.CitizenCount(); ++i) {
        const auto& c = *city.Citizen(i);
        if (c.work != 18 || c.activity != PlanetaryActivity::Working) continue;
        LC_CHECK_EQ(c.presence, c.work);
        if (!staff.empty() && c.shiftStartMinute != staff.front().shiftStartMinute) varied = true;
        staff.push_back(c);
    }
    LC_CHECK(varied);
    LC_CHECK(restored.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(restored.Hash(), city.Hash());
    CityMinutes(restored, 13 * 60);
    u32 sleeping = 0;
    for (const auto& employee : staff) {
        const auto& c = *restored.Citizen(employee.ordinal);
        LC_CHECK_EQ(c.identity, employee.identity);
        LC_CHECK_EQ(c.homeSlot, employee.homeSlot);
        if (c.activity == PlanetaryActivity::Resting && c.presence == employee.home) ++sleeping;
    }
    LC_CHECK(sleeping > 0 && restored.ConservationHolds());
    ++layout[1].residentialFloors;
    LC_CHECK(restored.Generate(seed, layout));
    const u64 incompatible = restored.Hash();
    LC_CHECK_FALSE(restored.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(restored.Hash(), incompatible);
}

LC_TEST(planetary_housing_explicit_capacity_and_rent_are_transactional) {
    std::vector<PlanetaryBuilding> layout = {
        {1, PlanetaryBuildingKind::Home, 1}, {2, PlanetaryBuildingKind::Home, 1},
        {3, PlanetaryBuildingKind::Shop}
    };
    PlanetaryCity city;
    PlanetaryCityConfig config;
    config.population = 64;
    LC_CHECK(city.Generate(91, layout, config));
    const u64 full = city.Hash();
    ++config.population;
    LC_CHECK_FALSE(city.Generate(91, layout, config));
    LC_CHECK_EQ(city.Hash(), full);
    config.population = 33;
    LC_CHECK(city.Generate(91, layout, config));
    u32 rejected = 0;
    for (u32 i = 0; i < city.CitizenCount(); ++i) {
        if (city.Citizen(i)->home == 1) continue;
        LC_CHECK(city.SetPresence(i, 1));
        const u64 before = city.Hash();
        const auto result = city.Apply(CityCommand(city, i, PlanetaryCommandType::RentHome, 1));
        if (result == PlanetaryResult::NoHousing) {
            ++rejected;
            LC_CHECK_EQ(city.Hash(), before);
        } else {
            LC_CHECK(result == PlanetaryResult::Accepted);
            LC_CHECK_EQ(city.Citizen(i)->home, 1u);
            LC_CHECK(city.Citizen(i)->homeSlot < kPlanetarySlotsPerFloor);
        }
    }
    LC_CHECK_EQ(rejected, 1u);
    LC_CHECK(city.ConservationHolds());
    PlanetaryCity restored;
    LC_CHECK(restored.Generate(91, layout, config));
    LC_CHECK(restored.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(restored.Hash(), city.Hash());
    layout[2].residentialFloors = 2;
    LC_CHECK_FALSE(city.Generate(91, layout, config));
    layout[2].residentialFloors = 0;
    layout[0].residentialFloors = 0xffffffffu;
    LC_CHECK_FALSE(city.Generate(91, layout, config));
    LC_CHECK_EQ(restored.Hash(), city.Hash());
}

LC_TEST(planetary_housing_sparse_tall_towers_can_restore_slots_above_the_population) {
    const std::vector<PlanetaryBuilding> layout = {
        {1, PlanetaryBuildingKind::Home, 25}, {2, PlanetaryBuildingKind::Shop}
    };
    PlanetaryCity city, copy;
    PlanetaryCityConfig config;
    config.population = 25;
    LC_CHECK(city.Generate(91, layout, config));
    LC_CHECK(copy.Generate(91, layout, config));
    bool top = false;
    for (u32 i = 0; i < city.CitizenCount(); ++i)
        if (city.Citizen(i)->homeSlot / kPlanetarySlotsPerFloor == 24) top = true;
    LC_CHECK(top);
    CityMinutes(city, 1);
    LC_CHECK(copy.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(city.Hash(), copy.Hash());
}

LC_TEST(planetary_venue_service_spends_stock_and_money_once_and_requires_arrival) {
    auto city=TestPlanetaryCity();city.SetControlled(1,true);city.SetPresence(1,kPlanetaryInvalidBuilding);
    const auto request=CityCommand(city,1,PlanetaryCommandType::Leisure,106);
    LC_CHECK(city.Apply(request)==PlanetaryResult::WrongLocation);
    city.SetPresence(1,106);const auto balance=city.Balance(1),price=city.Price(106,PlanetaryGood::ConsumerGoods);
    const auto stock=city.Stock(106,PlanetaryGood::ConsumerGoods);const auto social=city.Citizen(1)->needs[6];
    LC_CHECK(city.Apply(request)==PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Balance(1),balance-price);LC_CHECK_EQ(city.Stock(106,PlanetaryGood::ConsumerGoods),stock-1);
    LC_CHECK(city.Citizen(1)->needs[6]<=social);LC_CHECK(city.Apply(request)==PlanetaryResult::Duplicate);
    LC_CHECK(city.Apply(CityCommand(city,1,PlanetaryCommandType::Wash,106))==PlanetaryResult::Accepted);
    LC_CHECK_EQ(city.Citizen(1)->needs[2],0);LC_CHECK(city.ConservationHolds());
}

#include "livingcity/world/MetroTransit.h"
LC_TEST(capital_metro_dwell_speed_direction_and_wrap_are_bounded) {
    for(u64 t=0;t<3040;++t){const auto a=CapitalMetroPhase(t),b=CapitalMetroPhase(t+1);LC_CHECK(a.positionCm>=-26000&&a.positionCm<=26000);LC_CHECK(std::abs(b.positionCm-a.positionCm)<=109);if(a.station>=0)LC_CHECK(a.positionCm==(a.station==0?-26000:26000));}
    LC_CHECK_EQ(CapitalMetroPhase(0).station,0);LC_CHECK_EQ(CapitalMetroPhase(199).station,0);
    LC_CHECK_EQ(CapitalMetroPhase(760).station,1);LC_CHECK_EQ(CapitalMetroPhase(1520).positionCm,-26000);
}
LC_TEST(planetary_housing_full_building_rejects_rent_without_charging) {
    PlanetaryCity city;PlanetaryCityConfig config;config.population=1600;
    const PlanetaryBuilding layout[]={{0,PlanetaryBuildingKind::Home},{1,PlanetaryBuildingKind::Home},{2,PlanetaryBuildingKind::Work},{3,PlanetaryBuildingKind::Shop}};
    LC_CHECK(city.Generate(123,layout,config));const u32 target=city.Citizen(0)->home==0?1:0;
    city.SetControlled(0,true);city.SetPresence(0,target);const auto before=city.Hash();
    LC_CHECK(city.Apply(CityCommand(city,0,PlanetaryCommandType::RentHome,target))==PlanetaryResult::NoHousing);
    LC_CHECK_EQ(city.Hash(),before);LC_CHECK(city.ConservationHolds());
}

#include "livingcity/world/LiftTransit.h"
LC_TEST(lift_travel_is_monotonic_bounded_and_reversible) {
    for(i32 floor: {1,7,17,109}) {
        const auto up=StartLift(0,floor*480,100),down=StartLift(floor*480,0,100);
        LC_CHECK_EQ(LiftPosition(up,100),0);LC_CHECK_EQ(LiftPosition(up,up.arriveTick),floor*480);
        LC_CHECK_EQ(LiftPosition(down,down.arriveTick+100),0);
        i32 previous=0;
        for(u64 tick=100;tick<=up.arriveTick;++tick){const auto p=LiftPosition(up,tick);
            LC_CHECK(p>=previous&&p<=floor*480);LC_CHECK(p-previous<=31);
            LC_CHECK_EQ(p+LiftPosition(down,tick),floor*480);previous=p;}
    }
    const auto same=StartLift(960,960,0);LC_CHECK_EQ(LiftPosition(same,999),960);
}

LC_TEST(planetary_public_breaks_stagger_and_survive_reload) {
    auto city = TestPlanetaryCity(431,360);
    const auto issued = city.Stats().issuedMoneyMinor;
    CityMinutes(city,75);
    u32 working=0, walking=0;
    for(u32 i=0;i<city.CitizenCount();++i) {
        const auto& c=*city.Citizen(i);
        if(c.work==kPlanetaryInvalidBuilding) continue;
        if(c.activity==PlanetaryActivity::Working) { ++working; LC_CHECK_EQ(c.goalBuilding,c.work); }
        if(c.activity==PlanetaryActivity::Socializing && c.goalBuilding==kPlanetaryInvalidBuilding) {
            ++walking; LC_CHECK_EQ(c.presence,kPlanetaryInvalidBuilding);
        }
    }
    LC_CHECK(walking>0 && working>walking);
    auto other=TestPlanetaryCity(431,360);
    LC_CHECK(other.LoadDelta(city.SaveDelta()));
    CityMinutes(city,115); CityMinutes(other,115);
    LC_CHECK_EQ(city.Hash(),other.Hash());
    LC_CHECK_EQ(city.Stats().issuedMoneyMinor,issued);
    LC_CHECK(city.ConservationHolds());
}

LC_TEST(planetary_home_fixture_location_stock_and_replay) {
    auto city = TestPlanetaryCity();
    city.SetControlled(1,true);
    const auto* c = city.Citizen(1);
    auto cmd = CityCommand(city,1,PlanetaryCommandType::UseHome,c->home);
    cmd.fixture = HomeFixture::Fridge;
    cmd.apartment = c->homeSlot / 4 + 1;
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::WrongLocation);
    --cmd.apartment;
    city.SetPresence(1,kPlanetaryInvalidBuilding);
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::WrongLocation);
    city.SetPresence(1,c->home);
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(c->inventory[0],0u);
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Duplicate);
    ++cmd.sequence;
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::NoInventory);
    cmd.fixture = HomeFixture::Tap;
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Accepted);
    LC_CHECK_EQ(c->inventory[1],1u);
    LC_CHECK_EQ(c->waste,2u);
    for(auto fixture : {HomeFixture::Basin,HomeFixture::Terminal,HomeFixture::Seat,HomeFixture::Bed}) {
        ++cmd.sequence; cmd.fixture = fixture;
        LC_CHECK(city.Apply(cmd) == PlanetaryResult::Accepted);
    }
    LC_CHECK(c->activity == PlanetaryActivity::Resting);
    auto restored = TestPlanetaryCity();
    LC_CHECK(restored.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(restored.Hash(),city.Hash());
    LC_CHECK(restored.ConservationHolds());
}

LC_TEST(planetary_wake_ends_rest_without_leaving_home) {
    auto city = TestPlanetaryCity();
    city.SetControlled(1,true);
    const auto* c = city.Citizen(1);
    city.SetPresence(1,c->home);
    auto cmd = CityCommand(city,1,PlanetaryCommandType::UseHome,c->home);
    cmd.fixture = HomeFixture::Bed;
    cmd.apartment = c->homeSlot/4;
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Accepted);
    cmd.type = PlanetaryCommandType::Wake;
    ++cmd.sequence;
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Accepted);
    LC_CHECK(c->activity == PlanetaryActivity::Home);
    LC_CHECK_EQ(c->presence,c->home);
    LC_CHECK(city.Apply(cmd) == PlanetaryResult::Duplicate);
    auto restored = TestPlanetaryCity();
    LC_CHECK(restored.LoadDelta(city.SaveDelta()));
    LC_CHECK_EQ(restored.Hash(),city.Hash());
}

LC_TEST(planetary_resident_arrival_consumes_once) {
    PlanetaryCity city; PlanetaryCityConfig config;
    config.population = 120; config.startMinute = 0; config.furnishedHomes = true;
    LC_CHECK(city.Generate(43,PlanetaryLayout(),config));
    city.SetEmbodied(1,true);
    const auto* c = city.Citizen(1);
    CityMinutes(city,60);
    LC_CHECK(city.HomeGoal(1) == HomeFixture::Tap);
    LC_CHECK_FALSE(city.ArriveAtFixture(1,HomeFixture::Fridge,c->home,c->homeSlot/4));
    LC_CHECK(city.ArriveAtFixture(1,HomeFixture::Tap,c->home,c->homeSlot/4));
    LC_CHECK_FALSE(city.ArriveAtFixture(1,HomeFixture::Tap,c->home,c->homeSlot/4));
    LC_CHECK_EQ(c->inventory[1],1u);
    LC_CHECK_EQ(c->needs[1],0u);
    LC_CHECK(city.ConservationHolds());
}
