#pragma once

#include "formats/json.h"
#include "gt4r/formats/db/car_parts.h"
#include "gt4r/sim/equipment.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace gt4r::recent_race_data {

using Json = gt3r::json::Value;

inline Json boolean(bool value) { return Json::parse(value ? "true" : "false"); }
inline Json number(double value) { return std::isfinite(value) ? Json::of_number(value) : Json{}; }
template <class T>
    requires std::is_integral_v<T>
inline Json number(T value) { return Json::of_number(static_cast<double>(value)); }
inline Json string(std::string value) { return Json::of_string(std::move(value)); }

inline std::optional<double> average_lap_ms(std::int64_t total_ms, int laps_completed) {
    if (total_ms < 0 || laps_completed <= 0) return std::nullopt;
    return double(total_ms) / double(laps_completed);
}

template <class Range>
inline Json numbers(const Range& values) {
    Json out;
    for (const auto value : values) out.push(number(double(value)));
    return out;
}

template <size_t N>
inline std::string bytes_hex(const std::array<u8, N>& bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(N * 2);
    for (u8 byte : bytes) out.push_back(kHex[byte >> 4]), out.push_back(kHex[byte & 15]);
    return out;
}

struct EquipmentPartSlot {
    const char* name;
    u32 table_id;
    sim::Equipment::Slot slot;
};

inline constexpr std::array kEquipmentParts{
    EquipmentPartSlot{"brake", 1, sim::Equipment::Brake}, EquipmentPartSlot{"brake_controller", 2, sim::Equipment::BrakeController},
    EquipmentPartSlot{"chassis", 6, sim::Equipment::Chassis}, EquipmentPartSlot{"engine", 12, sim::Equipment::Engine},
    EquipmentPartSlot{"drivetrain", 10, sim::Equipment::Drivetrain}, EquipmentPartSlot{"gearbox", 11, sim::Equipment::Gear},
    EquipmentPartSlot{"suspension", 3, sim::Equipment::Suspension}, EquipmentPartSlot{"lsd", 24, sim::Equipment::Lsd},
    EquipmentPartSlot{"front_tire", 25, sim::Equipment::FrontTire}, EquipmentPartSlot{"rear_tire", 26, sim::Equipment::RearTire},
    EquipmentPartSlot{"steering", 9, sim::Equipment::Steer}, EquipmentPartSlot{"lightweight", 8, sim::Equipment::Lightweight},
    EquipmentPartSlot{"racing_modify", 7, sim::Equipment::RacingModify}, EquipmentPartSlot{"port_polish", 15, sim::Equipment::PortPolish},
    EquipmentPartSlot{"engine_balance", 16, sim::Equipment::EngineBalance}, EquipmentPartSlot{"displacement", 17, sim::Equipment::Displacement},
    EquipmentPartSlot{"computer", 18, sim::Equipment::Computer}, EquipmentPartSlot{"na_tune", 13, sim::Equipment::NaTune},
    EquipmentPartSlot{"turbine_kit", 14, sim::Equipment::TurbineKit}, EquipmentPartSlot{"flywheel", 22, sim::Equipment::Flywheel},
    EquipmentPartSlot{"clutch", 21, sim::Equipment::Clutch}, EquipmentPartSlot{"propeller_shaft", 23, sim::Equipment::PropellerShaft},
    EquipmentPartSlot{"muffler", 20, sim::Equipment::Muffler}, EquipmentPartSlot{"intercooler", 19, sim::Equipment::Intercooler},
    EquipmentPartSlot{"asm", 4, sim::Equipment::Ascc}, EquipmentPartSlot{"tcs", 5, sim::Equipment::Tcsc},
    EquipmentPartSlot{"wheel", 29, sim::Equipment::Wheel}, EquipmentPartSlot{"nitrous", 27, sim::Equipment::Nos},
    EquipmentPartSlot{"wing", 30, sim::Equipment::Wing}, EquipmentPartSlot{"supercharger", 28, sim::Equipment::Supercharger}};

inline Json part(db::SpecDb* database, db::PartId id) {
    if (id == db::kNoPart) return {};
    Json out = Json::empty_object();
    const u32 table_id = db::part_table(id), row_id = db::part_row_id(id);
    out.set("table_id", number(table_id));
    out.set("row_id", number(row_id));
    Json label;
    if (database)
        if (const char* table_name = db::part_table_name(table_id))
            if (const db::Labels* labels = database->labels(table_name))
                if (const std::string* name = labels->label(row_id)) label = string(*name);
    out.set("label", std::move(label));
    return out;
}

inline Json equipment(const sim::Equipment& equipment, db::SpecDb* database, const std::string& car_label) {
    Json out = Json::empty_object();
    out.set("equipment_hex", string(bytes_hex(equipment.bytes)));
    out.set("grip_front", part(database, equipment.grip_front));
    out.set("grip_rear", part(database, equipment.grip_rear));

    Json parts;
    for (const EquipmentPartSlot& slot : kEquipmentParts) {
        const db::PartId id = equipment.part(u32(slot.slot));
        Json item = Json::empty_object();
        item.set("slot", string(slot.name));
        item.set("installed", boolean(id != db::kNoPart));
        item.set("part", part(database, id));
        Json changed;
        if (database && slot.table_id <= 26)
            if (const std::optional<u32> stock = database->default_part(car_label, slot.table_id))
                changed = boolean(id == db::kNoPart || db::part_row_id(id) != *stock);
        item.set("changed_from_stock", std::move(changed));
        parts.push(std::move(item));
    }
    out.set("parts", std::move(parts));

    Json settings = Json::empty_object();
    Json gears;
    for (u32 i = 0; i < 12; ++i) gears.push(number(equipment.h(sim::Equipment::GearRatios + i * 2)));
    settings.set("gear_ratios_x1000_reverse_then_forward", std::move(gears));
    settings.set("final_drive_x1000", number(equipment.h(sim::Equipment::FinalDrive)));
    settings.set("gear_slider_10_km_h", number(equipment.b(sim::Equipment::GearSlider)));
    settings.set("final_drive_2_x1000", number(equipment.h(sim::Equipment::FinalDrive2)));
    settings.set("torque_split_raw", number(equipment.b(sim::Equipment::TorqueSplit)));
    settings.set("brake_controller_front_raw", number(equipment.b(sim::Equipment::BrakeFront)));
    settings.set("brake_controller_rear_raw", number(equipment.b(sim::Equipment::BrakeRear)));
    settings.set("downforce_front_raw", number(equipment.b(sim::Equipment::DownforceFront)));
    settings.set("downforce_rear_raw", number(equipment.b(sim::Equipment::DownforceRear)));
    settings.set("turbo_raw", numbers(std::span(equipment.bytes).subspan(sim::Equipment::Turbo, 6)));
    settings.set("camber_front_raw", number(equipment.b(sim::Equipment::CamberFront)));
    settings.set("camber_rear_raw", number(equipment.b(sim::Equipment::CamberRear)));
    settings.set("ride_height_front_mm", number(equipment.h(sim::Equipment::RideFront)));
    settings.set("ride_height_rear_mm", number(equipment.h(sim::Equipment::RideRear)));
    settings.set("toe_front_raw", number(equipment.b(sim::Equipment::ToeFront)));
    settings.set("toe_rear_raw", number(equipment.b(sim::Equipment::ToeRear)));
    settings.set("spring_front_raw", number(equipment.b(sim::Equipment::SpringFront)));
    settings.set("spring_rear_raw", number(equipment.b(sim::Equipment::SpringRear)));
    settings.set("motion_front_raw", number(equipment.b(sim::Equipment::MotionFront)));
    settings.set("motion_rear_raw", number(equipment.b(sim::Equipment::MotionRear)));
    settings.set("dampers_raw", numbers(std::span(equipment.bytes).subspan(sim::Equipment::Dampers, 8)));
    settings.set("anti_roll_front_raw", number(equipment.b(sim::Equipment::AntiRollFront)));
    settings.set("anti_roll_rear_raw", number(equipment.b(sim::Equipment::AntiRollRear)));
    settings.set("lsd_settings_raw", numbers(std::span(equipment.bytes).subspan(sim::Equipment::LsdSettings, 6)));
    settings.set("tcs_index_raw", number(equipment.b(sim::Equipment::TcscIndex)));
    settings.set("asm_indices_raw", numbers(std::span(equipment.bytes).subspan(sim::Equipment::AsccIndices, 4)));
    settings.set("ballast_raw", number(equipment.b(sim::Equipment::Ballast)));
    settings.set("ballast_place_raw", number(equipment.b(sim::Equipment::BallastPlace)));
    settings.set("output_factor_per_mille", number(equipment.h(sim::Equipment::OutputFactor)));
    settings.set("weight_percent", number(equipment.b(sim::Equipment::WeightPct)));
    settings.set("power_percent", number(equipment.b(sim::Equipment::PowerPct)));
    settings.set("nitrous_setting_raw", number(equipment.b(sim::Equipment::NosSetting)));
    settings.set("grip_add_raw", number(equipment.b(sim::Equipment::GripAdd)));
    out.set("settings", std::move(settings));
    return out;
}

} // namespace gt4r::recent_race_data
