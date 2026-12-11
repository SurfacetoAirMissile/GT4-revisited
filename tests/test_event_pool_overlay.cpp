#include "menu_run_flow.h"

#include "gt4r/app/event_pool_overlay.h"

TEST(disc_gt_mode_event_pool_overlay) {
    Disc* disc = gt4_disc();
    if (!disc) SKIP("set GT4R_DISC to a Gran Turismo 4 disc");

    Flow f(*disc, "US", {}, false);
    CHECK(f.gt_mode_with_a_car());
    if (f.page() != "TopRoot") return;
    f.map_focus("BeginnerHall");
    f.press({menu::Key::Accept});
    CHECK(f.page() == "EventHallRoot");
    if (f.page() != "EventHallRoot") return;

    EventPoolOverlay overlay;
    overlay.update(*f.rt, 0);
    for (int i = 0; i < 512 && overlay.building(); ++i) overlay.update(*f.rt, 0);

    CHECK(overlay.visible());
    CHECK(overlay.mode() == EventPoolOverlay::Mode::Hidden);
    const EventPoolSummary* summary = overlay.summary();
    CHECK(summary != nullptr);
    if (!summary) return;
    CHECK(summary->ready);
    CHECK(!summary->races.empty());
    CHECK(summary->races.size() > 1);
    CHECK(summary->candidate_count > 0);
    CHECK(!summary->entrants.empty());
    CHECK(summary->has_power);
    CHECK(summary->average_power_ps <= summary->highest_power_ps);
    CHECK(summary->has_specific_power && summary->average_kg_per_ps > 0);
    CHECK(summary->has_specific_power && summary->average_kg_per_ps > 0);
    CHECK(!summary->tire_kinds.empty());
    CHECK(summary->entrants.front().weight_kg > 0);
    CHECK(overlay.player().selected);
    CHECK(overlay.player().has_power && overlay.player().weight_kg > 0);
    CHECK(overlay.player().front_tire >= 0 && overlay.player().front_tire <= 12);

    overlay.toggle();
    CHECK(overlay.mode() == EventPoolOverlay::Mode::Compact);
    CHECK(!overlay.expanded());
    overlay.toggle();
    CHECK(overlay.expanded());
    CHECK(overlay.mode() == EventPoolOverlay::Mode::Expanded);

    f.press({menu::Key::Accept});
    CHECK(f.page() == "EventInfoDialog");
    if (f.page() == "EventInfoDialog") {
        overlay.update(*f.rt, 0);
        CHECK(overlay.visible());
        CHECK(overlay.mode() == EventPoolOverlay::Mode::Expanded);
        CHECK(overlay.summary() && overlay.summary()->ready && overlay.summary()->candidate_count > 0);
    }

    overlay.toggle();
    CHECK(overlay.mode() == EventPoolOverlay::Mode::Hidden);
}
