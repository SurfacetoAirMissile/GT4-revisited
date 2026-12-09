// Online battle credits use the cars' race-built power and mass, and change only an active GT4 save.

#include "test_framework.h"

#include "gt4r/menu/runtime.h"
#include "gt4r/net/online_payout.h"

#include <cmath>

using namespace gt4r;

TEST(online_payout_uses_field_performance_and_placing) {
    const net::VehiclePerformance field[] = {{100, 1000}, {200, 1000}};
    const auto first = net::online_payout(field, 0, 1);
    const auto second = net::online_payout(field, 0, 2);
    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK(first->credits == 7'000);
    CHECK(second->credits == 3'500);
    CHECK(std::abs(first->field_factor - 1.4) < 1e-9);

    const auto stronger_car = net::online_payout(field, 1, 1);
    CHECK(stronger_car.has_value());
    CHECK(stronger_car->credits == 4'000);

    const net::VehiclePerformance evenly_matched[] = {{100, 1000}, {100, 1000}, {100, 1000}};
    CHECK(net::online_payout(evenly_matched, 0, 1)->credits == 5'000);
    CHECK(net::online_payout(evenly_matched, 0, 2)->credits == 3'333);
    CHECK(net::online_payout(evenly_matched, 0, 3)->credits == 2'500);
}

TEST(online_payout_bounds_field_factor_and_rejects_bad_results) {
    const net::VehiclePerformance underdog[] = {{2'000, 1'000}, {100, 1'000}, {100, 1'000}};
    const auto hard_field = net::online_payout(underdog, 0, 1);
    CHECK(hard_field.has_value());
    CHECK(std::abs(hard_field->field_factor - 0.8) < 1e-9);
    CHECK(hard_field->credits == 4'000);

    const net::VehiclePerformance dominant[] = {{100, 1'000}, {2'000, 1'000}, {2'000, 1'000}};
    const auto weak_car = net::online_payout(dominant, 0, 1);
    CHECK(weak_car.has_value());
    CHECK(weak_car->field_factor == 1.4);
    CHECK(weak_car->credits == 7'000);

    const net::VehiclePerformance one_car[] = {{100, 1'000}};
    CHECK(!net::online_payout(one_car, 0, 1));
    CHECK(!net::online_payout(underdog, 0, 0));
    CHECK(!net::online_payout(underdog, 0, 4));
    const net::VehiclePerformance invalid[] = {{100, 1000}, {0, 1000}};
    CHECK(!net::online_payout(invalid, 0, 1));
}

TEST(online_payout_updates_only_an_active_gt4_save) {
    menu::Runtime runtime([](const std::string&) -> std::optional<Bytes> { return std::nullopt; });
    CHECK(!runtime.award_online_credits(1'000));
    CHECK(runtime.game().money == 0);

    runtime.game().valid_game_data = true;
    runtime.game().money = 12'000;
    runtime.game().total_prize_money = 45'000;
    const auto award = runtime.award_online_credits(1'500);
    CHECK(award.has_value());
    CHECK(!award->saved && !award->save_note.empty()); // this test runtime has no save directory or game natives
    CHECK(runtime.game().money == 13'500);
    CHECK(runtime.game().total_prize_money == 46'500);
    CHECK(runtime.game().need_save);
}
