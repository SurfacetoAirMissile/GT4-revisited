#include "test_framework.h"

#include "base/file.h"
#include "gt4r/app/live_publishers.h"
#include "gt4r/app/recent_race_data.h"
#include "gt4r/app/sale_car_publisher.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/net/car_choice.h"
#include "gt4r/sim/session.h"
#include "gt4r/sim/showroom.h"
#include "menu_run_flow.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>

using namespace gt4r;

namespace {

std::string read_text(const std::string& path) {
    const std::optional<gt3r::Bytes> bytes = gt3r::read_host_file(path);
    return bytes ? std::string(bytes->begin(), bytes->end()) : std::string();
}

db::SpecDb open_specdb(Disc& disc) {
    gt3r::Volume* volume = &disc.volume();
    return db::SpecDb(
        [volume](const std::string& path) -> std::optional<Bytes> {
            const gt3r::Volume::Entry* entry = volume->find(path);
            return entry ? std::optional<Bytes>(volume->read(*entry)) : std::nullopt;
        },
        [volume](const std::string& directory) { return volume->list_dir(directory); }, "american");
}

std::shared_ptr<const course::Runway> open_road(Disc& disc, const std::string& label) {
    const gt3r::Volume::Entry* entry = disc.volume().find("crs/" + label);
    if (!entry) return nullptr;
    const Bytes data = disc.volume().read(*entry);
    const course::CourseFile file = course::CourseFile::parse(data);
    return std::make_shared<const course::Runway>(course::Runway::parse(file.section(data, course::kSlotRunway)));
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
    car.performance = PublishedRacePerformance{250.5f, 31.25f, 6500, 4200, 1200, 1234.5f};
    race.cars.push_back(car);
    PublishedRaceCar unavailable;
    unavailable.index = 1;
    unavailable.label = "unknown_car";
    race.cars.push_back(unavailable);

    const std::string json = LivePublishers::serialize_race(race, 99);
    CHECK(json.find("\"schema\":\"gt4r.race.v1\"") != std::string::npos);
    CHECK(json.find("\"mode\":\"replay\"") != std::string::npos);
    CHECK(json.find("\"paused\":true") != std::string::npos);
    CHECK(json.find("\"elapsed_ms\":123456") != std::string::npos);
    CHECK(json.find("\"position_m\":[1,2,3]") != std::string::npos);
    CHECK(json.find("\"slip_ratio\":0.25") != std::string::npos);
    CHECK(json.find("\"fuel_l\":null") != std::string::npos);
    CHECK(json.find("\"performance\":{\"power_ps\":250.5,\"torque_kgfm\":31.25") != std::string::npos);
    CHECK(json.find("\"weight_kg\":1200,\"mass_kg\":1234.5") != std::string::npos);
    CHECK(json.find("\"label\":\"unknown_car\",\"name\":\"\",\"performance\":null") != std::string::npos);
    CHECK(LivePublishers::serialize_race(std::nullopt, 99).find("\"active\":false") != std::string::npos);
}

TEST(live_publishers_online_lobby_json) {
    PublishedRace race;
    race.mode = "online_lobby";
    race.sequence = "online_battle_lobby";
    PublishedOnlineLobby lobby;
    lobby.local_index = 1;
    lobby.local_host = false;
    lobby.round = 3;
    lobby.course_label = "tsukuba";
    lobby.laps = 2;
    lobby.boost = 1;
    lobby.heavy = 1;
    lobby.max_power_ps = 450;
    lobby.garage_cars = true;
    lobby.any_car = false;
    PublishedLobbyPlayer player;
    player.index = 0;
    player.player_id = 7;
    player.player_name = "Host";
    player.host = true;
    player.connected = true;
    player.ready = true;
    player.sequence = 8;
    PublishedLobbyCarChoice car;
    car.label = "ka_01";
    car.name = "Ford Ka '01";
    car.paint_index = 2;
    car.garage = true;
    car.tire_kind = -1;
    car.equipment_hex = "0102fe";
    car.condition_hex = "aabb";
    car.performance = PublishedRacePerformance{80.5f, 11.2f, 6200, 4000, 850, 862.5f};
    player.car = car;
    lobby.grid.push_back(player);
    race.lobby = lobby;

    const std::string json = LivePublishers::serialize_race(race, 123);
    CHECK(json.find("\"mode\":\"online_lobby\"") != std::string::npos);
    CHECK(json.find("\"lobby\":{\"local_index\":1") != std::string::npos);
    CHECK(json.find("\"player_name\":\"Host\"") != std::string::npos);
    CHECK(json.find("\"label\":\"ka_01\"") != std::string::npos);
    CHECK(json.find("\"equipment_hex\":\"0102fe\"") != std::string::npos);
    CHECK(json.find("\"power_ps\":80.5") != std::string::npos);
    CHECK(json.find("\"heavy\":1") != std::string::npos);
    CHECK(json.find("\"cars\":[]") != std::string::npos);
}

TEST(live_publishers_race_performance_uses_tuned_session_car) {
    Disc* disc = test::reference_discs().empty() ? nullptr : test::reference_discs().front();
    if (!disc) SKIP("set GT4R_DISC to the US Gran Turismo 4 disc");
    const sim::Program program = sim::Program::load(*disc);
    if (!program.known()) SKIP("needs a supported Gran Turismo 4 program");
    db::SpecDb db = open_specdb(*disc);
    const std::shared_ptr<const course::Runway> road = open_road(*disc, "tsukuba");
    CHECK(road != nullptr);
    if (!road) return;

    constexpr const char* kCar = "ka_01";
    sim::Showroom showroom(db, program);
    const std::optional<sim::ShowroomFigures> stock = showroom.stock(kCar);
    CHECK(stock.has_value());
    if (!stock) return;

    sim::Entry stock_entry;
    CHECK(sim::stock_car(db, program, kCar, stock_entry.equipment));
    sim::Entry tuned_entry = stock_entry;
    tuned_entry.equipment.set_b(sim::Equipment::PowerPct, 130);
    tuned_entry.equipment.set_b(sim::Equipment::WeightPct, 80);
    const std::optional<sim::ShowroomFigures> tuned = showroom.figures(tuned_entry.equipment);
    CHECK(tuned.has_value());
    if (!tuned) return;
    CHECK(tuned->power.host() > stock->power.host());
    CHECK(tuned->weight < stock->weight);

    const std::vector<sim::Entry> entries{stock_entry, tuned_entry};
    sim::Session session(db, program, road, entries);
    const std::optional<sim::ShowroomFigures> stock_raced = sim::race_figures(session, program, 0);
    const std::optional<sim::ShowroomFigures> tuned_raced = sim::race_figures(session, program, 1);
    CHECK(stock_raced.has_value() && tuned_raced.has_value());
    if (!stock_raced || !tuned_raced) return;
    CHECK(std::fabs(stock_raced->power.host() - stock->power.host()) < 0.1f);
    CHECK(std::fabs(tuned_raced->power.host() - tuned->power.host()) < 0.1f);
    CHECK(std::fabs(tuned_raced->torque.host() - tuned->torque.host()) < 0.1f);
    CHECK(stock_raced->weight == stock->weight);
    CHECK(tuned_raced->weight == tuned->weight);
    CHECK(tuned_raced->power.host() > stock_raced->power.host());
    CHECK(tuned_raced->weight < stock_raced->weight);

    gt3r::Volume* volume = &disc->volume();
    net::CarBuilder builder(db, program, [volume](const std::string& path) -> std::optional<Bytes> {
        const gt3r::Volume::Entry* entry = volume->find(path);
        return entry ? std::optional<Bytes>(volume->read(*entry)) : std::nullopt;
    });
    net::CarChoice choice;
    choice.label = kCar, choice.garage = true, choice.equipment = tuned_entry.equipment;
    choice.condition[0x14] = 1;
    const std::optional<net::CarPerformance> lobby_performance = builder.performance(choice, 0);
    CHECK(lobby_performance.has_value());
    if (lobby_performance) {
        CHECK(std::fabs(lobby_performance->power_ps - tuned->power.host()) < 0.1f);
        CHECK(std::fabs(lobby_performance->torque_kgfm - tuned->torque.host()) < 0.1f);
        CHECK(lobby_performance->weight_kg == tuned->weight);
    }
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
    race.event_label = "lobby choice changed";
    publishers.publish_race(race, true);
    CHECK(read_text(publishers.directory() + "race.json").find("\"event_label\":\"lobby choice changed\"") != std::string::npos);
    CHECK(publishers.race_update_due("live", "tsukuba", "arcade", true, false, false));
    publishers.shutdown();
    std::filesystem::remove_all(root);
}

TEST(live_publishers_recent_races_ring_and_reload) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-publishers-recent-" + std::to_string(unique));
    LivePublishers publishers;
    publishers.configure(root.string() + "/", true);

    for (int i = 1; i <= 51; ++i) {
        gt3r::json::Value record = gt3r::json::Value::empty_object();
        record.set("event_kind", gt3r::json::Value::of_string("single_race"));
        record.set("test_marker", gt3r::json::Value::of_number(i));
        CHECK(publishers.publish_recent_race(std::move(record)) == std::optional<std::uint64_t>(std::uint64_t(i)));
    }
    CHECK(publishers.recent_race_count() == 51);

    const std::string path = publishers.directory() + "recent-races.json";
    gt3r::json::Value root_json = gt3r::json::Value::parse(read_text(path));
    CHECK(root_json["schema"].string() == "gt4r.recent-races.v1");
    CHECK(root_json["capacity"].integer() == 50);
    CHECK(root_json["total_races"].number() == 51);
    CHECK(root_json["next_slot"].integer() == 1);
    CHECK(root_json["races"].size() == 50);
    CHECK(root_json["races"][0]["race_number"].number() == 51);
    CHECK(root_json["races"][0]["test_marker"].number() == 51);
    CHECK(root_json["races"][1]["race_number"].number() == 2);

    LivePublishers reloaded;
    reloaded.configure(root.string() + "/", false);
    CHECK(reloaded.recent_race_count() == 0);
    reloaded.set_enabled(true);
    CHECK(reloaded.recent_race_count() == 51);
    gt3r::json::Value next = gt3r::json::Value::empty_object();
    next.set("event_kind", gt3r::json::Value::of_string("online_battle"));
    CHECK(reloaded.publish_recent_race(std::move(next)) == std::optional<std::uint64_t>(52));
    gt3r::json::Value final_update = gt3r::json::Value::empty_object();
    final_update.set("event_kind", gt3r::json::Value::of_string("single_race"));
    final_update.set("results_complete", gt3r::json::Value::parse("true"));
    CHECK(reloaded.update_recent_race(51, std::move(final_update)));
    root_json = gt3r::json::Value::parse(read_text(path));
    CHECK(root_json["races"][0]["race_number"].number() == 51);
    CHECK(root_json["races"][0]["results_complete"].boolean());
    CHECK(root_json["races"][1]["race_number"].number() == 52);

    reloaded.set_enabled(false);
    const std::string before = read_text(path);
    gt3r::json::Value disabled = gt3r::json::Value::empty_object();
    CHECK(!reloaded.publish_recent_race(std::move(disabled)));
    CHECK(read_text(path) == before);
    std::filesystem::remove_all(root);
}

TEST(recent_race_equipment_and_lap_average) {
    sim::Equipment equipment;
    equipment.set_part(sim::Equipment::Engine, db::part_id(12, 123));
    equipment.set_h(sim::Equipment::FinalDrive, 3220);
    equipment.set_b(sim::Equipment::PowerPct, 104);
    const gt3r::json::Value data = recent_race_data::equipment(equipment, nullptr, "test_car");
    CHECK(data["equipment_hex"].string().size() == sim::Equipment::kSize * 2);
    CHECK(data["settings"]["final_drive_x1000"].number() == 3220);
    CHECK(data["settings"]["power_percent"].number() == 104);
    CHECK(data["parts"].size() == recent_race_data::kEquipmentParts.size());
    bool found_engine = false;
    for (const gt3r::json::Value& part : data["parts"].items())
        if (part["slot"].string() == "engine") {
            found_engine = true;
            CHECK(part["installed"].boolean());
            CHECK(part["part"]["table_id"].number() == 12);
            CHECK(part["part"]["row_id"].number() == 123);
            CHECK(part["changed_from_stock"].is_null());
        }
    CHECK(found_engine);
    CHECK(recent_race_data::average_lap_ms(180000, 3) == std::optional<double>(60000.0));
    CHECK(!recent_race_data::average_lap_ms(180000, 0));
}

TEST(live_publishers_upload_history_is_independent_of_snapshots) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-upload-history-" + std::to_string(unique));
    LivePublishers publishers;
    publishers.configure(root.string() + "/", false, true);
    CHECK(!publishers.enabled());
    CHECK(publishers.recent_history_enabled());

    gt3r::json::Value record = gt3r::json::Value::empty_object();
    record.set("event_kind", gt3r::json::Value::of_string("single_race"));
    const auto number = publishers.publish_recent_race(std::move(record), false);
    CHECK(number == std::optional<std::uint64_t>(1));
    CHECK(publishers.recent_race_count_after(0) == 0);

    std::uint64_t highest = 0;
    CHECK(publishers.recent_races_after(0, highest).empty());
    gt3r::json::Value finished = gt3r::json::Value::empty_object();
    finished.set("event_kind", gt3r::json::Value::of_string("single_race"));
    CHECK(publishers.update_recent_race(*number, std::move(finished), true));
    std::vector<gt3r::json::Value> pending = publishers.recent_races_after(0, highest);
    CHECK(pending.size() == 1);
    CHECK(highest == 1);
    CHECK(pending[0]["finalized"].boolean());
    CHECK(!std::filesystem::exists(root / "publishers" / "race.json"));

    publishers.set_recent_history_enabled(false);
    gt3r::json::Value disabled = gt3r::json::Value::empty_object();
    CHECK(!publishers.publish_recent_race(std::move(disabled)));
    CHECK(std::filesystem::exists(root / "publishers" / "recent-races.json"));
    std::filesystem::remove_all(root);
}

TEST(live_publishers_recover_open_upload_entry_after_restart) {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("gt4r-upload-recovery-" + std::to_string(unique));
    {
        LivePublishers publishers;
        publishers.configure(root.string() + "/", false, true);
        gt3r::json::Value record = gt3r::json::Value::empty_object();
        record.set("event_kind", gt3r::json::Value::of_string("online_battle"));
        CHECK(publishers.publish_recent_race(std::move(record), false) == std::optional<std::uint64_t>(1));
    }
    LivePublishers restarted;
    restarted.configure(root.string() + "/", false, true);
    std::uint64_t highest = 0;
    const std::vector<gt3r::json::Value> pending = restarted.recent_races_after(0, highest);
    CHECK(pending.size() == 1);
    CHECK(highest == 1);
    CHECK(pending[0]["finalized"].boolean());
    CHECK(read_text(restarted.directory() + "recent-races.json").find("\"finalized\":true") != std::string::npos);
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
