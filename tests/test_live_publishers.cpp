#include "test_framework.h"

#include "base/file.h"
#include "gt4r/app/live_publishers.h"
#include "gt4r/app/sale_car_publisher.h"
#include "menu_run_flow.h"

#include <chrono>
#include <filesystem>
#include <string>

using namespace gt4r;

namespace {

std::string read_text(const std::string& path) {
    const std::optional<gt3r::Bytes> bytes = gt3r::read_host_file(path);
    return bytes ? std::string(bytes->begin(), bytes->end()) : std::string();
}

} // namespace

TEST(live_publishers_sale_json) {
    PublishedCar car;
    car.vendor = "used_car_lot";
    car.sale_type = "used";
    car.label = "test_car";
    car.name = "Car \"One\"\nSecond line";
    car.year = 2001;
    car.price_credits = 12345;
    car.odometer_m = 67890;
    car.specifications.push_back({"drivetrain", "4WD"});
    car.displayed_details.push_back({"Price", "Cr. 12,345"});

    const std::string json = LivePublishers::serialize_sale_car(car, 42);
    CHECK(json.find("\"schema\":\"gt4r.sale-car.v1\"") != std::string::npos);
    CHECK(json.find("\"updated_at_unix_ms\":42") != std::string::npos);
    CHECK(json.find("\"active\":true") != std::string::npos);
    CHECK(json.find("Car \\\"One\\\"\\nSecond line") != std::string::npos);
    CHECK(json.find("\"price_credits\":12345") != std::string::npos);
    CHECK(json.find("\"odometer_m\":67890") != std::string::npos);
    CHECK(LivePublishers::serialize_sale_car(std::nullopt, 42).find("\"active\":false") != std::string::npos);
}

TEST(live_publishers_race_json) {
    PublishedRace race;
    race.mode = "replay";
    race.course_label = "tsukuba";
    race.course_name = "Tsukuba Circuit";
    race.paused = true;
    race.elapsed_ms = 123456;
    race.player_place = 2;
    race.player_lap = 3;
    PublishedRaceCar car;
    car.index = 0;
    car.label = "test_car";
    car.name = "Test Car";
    car.place = 2;
    car.position_m = {1, 2, 3};
    car.speed_m_s = 42.5f;
    car.wheels[0].slip_ratio = 0.25f;
    race.cars.push_back(car);

    const std::string json = LivePublishers::serialize_race(race, 99);
    CHECK(json.find("\"schema\":\"gt4r.race.v1\"") != std::string::npos);
    CHECK(json.find("\"mode\":\"replay\"") != std::string::npos);
    CHECK(json.find("\"paused\":true") != std::string::npos);
    CHECK(json.find("\"elapsed_ms\":123456") != std::string::npos);
    CHECK(json.find("\"position_m\":[1,2,3]") != std::string::npos);
    CHECK(json.find("\"slip_ratio\":0.25") != std::string::npos);
    CHECK(json.find("\"fuel_l\":null") != std::string::npos);
    CHECK(LivePublishers::serialize_race(std::nullopt, 99).find("\"active\":false") != std::string::npos);
}

TEST(live_publishers_write_and_clear) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-publishers-test-" + std::to_string(unique));
    const std::string directory = root.string() + "/";
    LivePublishers publishers;
    publishers.configure(directory, true);

    std::string sale_path = publishers.directory() + "used-car.json";
    std::string race_path = publishers.directory() + "race.json";
    CHECK(read_text(sale_path).find("\"active\":false") != std::string::npos);
    CHECK(read_text(race_path).find("\"active\":false") != std::string::npos);

    PublishedCar car;
    car.label = "test_car";
    car.name = "Test Car";
    publishers.publish_sale_car(car);
    CHECK(read_text(sale_path).find("\"active\":true") != std::string::npos);
    publishers.clear_sale_car();
    CHECK(read_text(sale_path).find("\"active\":false") != std::string::npos);

    PublishedRace race;
    race.course_label = "tsukuba";
    race.mode = "live";
    publishers.publish_race(race);
    CHECK(read_text(race_path).find("\"active\":true") != std::string::npos);
    publishers.clear_race();
    CHECK(read_text(race_path).find("\"active\":false") != std::string::npos);

    publishers.shutdown();
    std::filesystem::remove_all(root);
}

TEST(live_publishers_race_update_cadence) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-publishers-cadence-" + std::to_string(unique));
    LivePublishers publishers;
    publishers.configure(root.string() + "/", true);

    CHECK(publishers.race_update_due("live", "tsukuba", "arcade", false, false, false));
    PublishedRace race;
    race.mode = "live", race.course_label = "tsukuba", race.sequence = "arcade";
    publishers.publish_race(race);
    CHECK(!publishers.race_update_due("live", "tsukuba", "arcade", false, false, false));
    CHECK(publishers.race_update_due("live", "tsukuba", "arcade", true, false, false));
    publishers.shutdown();
    std::filesystem::remove_all(root);
}

TEST(live_publishers_are_opt_in) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-publishers-opt-in-" + std::to_string(unique));
    LivePublishers publishers;
    publishers.configure(root.string() + "/", false);
    CHECK(!std::filesystem::exists(root / "publishers"));

    PublishedCar car;
    car.label = "test_car";
    publishers.publish_sale_car(car);
    CHECK(!std::filesystem::exists(root / "publishers"));

    publishers.set_enabled(true);
    publishers.publish_sale_car(car);
    CHECK(read_text(publishers.directory() + "used-car.json").find("\"active\":true") != std::string::npos);
    publishers.set_enabled(false);
    CHECK(read_text(publishers.directory() + "used-car.json").find("\"active\":false") != std::string::npos);
    publishers.publish_sale_car(car);
    CHECK(read_text(publishers.directory() + "used-car.json").find("\"active\":false") != std::string::npos);
    std::filesystem::remove_all(root);
}

TEST(live_publishers_capture_used_car_from_disc_menu) {
    Disc* disc = test::reference_discs().empty() ? nullptr : test::reference_discs().front();
    if (!disc) SKIP("set GT4R_DISC to the US Gran Turismo 4 disc");

    Flow flow(*disc);
    CHECK(flow.gt_mode_with_a_car());
    if (flow.page() != "TopRoot") return;
    flow.map_focus("UsedCarAsia");
    flow.press({menu::Key::Accept});
    CHECK(flow.page() == "UsedCarRoot" && flow.focus() == "Item");

    const std::optional<PublishedCar> car = focused_sale_car(*flow.rt);
    CHECK(car.has_value());
    if (!car) return;
    CHECK(car->vendor == "used_car_lot");
    CHECK(car->sale_type == "used");
    CHECK(!car->label.empty());
    CHECK(car->price_credits.has_value());
    CHECK(car->odometer_m.has_value());
    CHECK(!car->displayed_details.empty());

    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-publishers-used-car-" + std::to_string(unique));
    LivePublishers publishers;
    publishers.configure(root.string() + "/", true);
    publishers.publish_sale_car(car);
    const std::string snapshot = read_text(publishers.directory() + "used-car.json");
    CHECK(snapshot.find("\"active\":true") != std::string::npos);
    CHECK(snapshot.find("\"vendor\":\"used_car_lot\"") != std::string::npos);
    CHECK(snapshot.find("\"label\":\"" + car->label + "\"") != std::string::npos);

    flow.press({menu::Key::Down});
    CHECK(flow.focus() != "Item" && flow.focus().rfind("Item", 0) == 0);
    const std::optional<PublishedCar> next = focused_sale_car(*flow.rt);
    CHECK(next.has_value());
    if (next) {
        CHECK(!next->label.empty());
        publishers.publish_sale_car(next);
        const std::string next_snapshot = read_text(publishers.directory() + "used-car.json");
        CHECK(next_snapshot.find("\"active\":true") != std::string::npos);
        CHECK(next_snapshot.find("\"label\":\"" + next->label + "\"") != std::string::npos);
    }
    publishers.shutdown();
    std::filesystem::remove_all(root);
}
