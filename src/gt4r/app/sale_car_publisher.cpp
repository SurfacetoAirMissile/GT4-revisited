#include "gt4r/app/sale_car_publisher.h"

#include "gt4r/menu/game_internal.h"
#include "gt4r/menu/runtime.h"

#include <span>

namespace gt4r {

namespace {

void collect_sale_text(const menu::LiveWidget& widget, std::vector<PublishedField>& fields) {
    if (widget.is("TextFace")) {
        const std::string value = widget.data.text("text");
        if (!value.empty()) fields.push_back({widget.name, value});
    }
    for (const auto& child : widget.children)
        if (child) collect_sale_text(*child, fields);
}

void collect_car_faces(const std::shared_ptr<menu::LiveWidget>& widget, std::vector<std::shared_ptr<menu::LiveWidget>>& faces) {
    if (!widget) return;
    if (widget->is("CarFace") && !widget->data.text("car_code").empty()) faces.push_back(widget);
    for (const auto& child : widget->children) collect_car_faces(child, faces);
}

script::Value call_car_method(script::Vm& vm, const script::Value& car, const char* method) {
    try {
        const script::Value fn = vm.attribute(car, method);
        return fn.p && fn.p->callable() ? vm.call(fn, {}) : fn;
    } catch (const std::exception&) {
        return {};
    }
}

script::Value call_car_data(script::Vm& vm, const char* method, const std::string& label) {
    try {
        const script::Value car_data = vm.attribute(vm.lookup("menu"), "MCarData");
        const script::Value fn = vm.attribute(car_data, method);
        const script::Value arg = script::Value::string(label);
        return fn.p && fn.p->callable() ? vm.call(fn, std::span(&arg, 1)) : script::Value{};
    } catch (const std::exception&) {
        return {};
    }
}

std::string value_text(const script::Value& value) {
    return value.is_nil() ? std::string() : value.to_string();
}

std::optional<double> value_number(const script::Value& value) {
    return value.is_number() ? std::optional<double>(value.as_float()) : std::nullopt;
}

} // namespace

std::optional<PublishedCar> focused_sale_car(menu::Runtime& runtime) {
    menu::Project* project = runtime.project();
    menu::LiveWidget* page = runtime.current_page();
    menu::LiveWidget* focus = runtime.focused();
    if (!project || project->name() != "gtmode" || !page || !focus) return std::nullopt;
    const bool used = page->name == "UsedCarRoot";
    if (!used && page->name != "BuyCarRoot") return std::nullopt;
    // The used lot focuses one of its Item rows. On a new-car page, the selection remains
    // active while choosing a color; the Buy button itself is not a car selection.
    const menu::LiveWidget* focus_parent = focus->parent_widget();
    const bool used_item = focus_parent && focus_parent->is("SelectBox") && focus->name.rfind("Item", 0) == 0;
    if ((used && !used_item) || (!used && focus->name == "Buy")) return std::nullopt;

    const std::shared_ptr<menu::GameNatives> natives = menu::natives_of(runtime);
    if (!natives) return std::nullopt;
    script::Vm& vm = runtime.vm();
    script::Value car_value;
    menu::CarHandle* handle = nullptr;

    if (used) {
        // UsedCarRoot's focused Item owns the listing as gcar; its rows have no CarFace.
        car_value = vm.attribute(menu::widget_value(focus->self()), "gcar");
        handle = menu::car_handle(car_value);
    } else {
        std::vector<std::shared_ptr<menu::LiveWidget>> faces;
        collect_car_faces(focus->self(), faces);
        if (faces.empty()) collect_car_faces(page->self(), faces);
        for (const auto& candidate : faces) {
            const script::Value value = vm.attribute(menu::widget_value(candidate), "car_data");
            if (menu::CarHandle* found = menu::car_handle(value)) {
                car_value = value;
                handle = found;
                break;
            }
        }
    }
    if (!handle || handle->label.empty()) return std::nullopt;

    PublishedCar out;
    out.vendor = used ? "used_car_lot" : "new_car_dealer";
    out.sale_type = used ? "used" : "new";
    out.label = handle->label;
    out.name = value_text(vm.attribute(car_value, "name"));
    if (out.name.empty()) out.name = out.label;
    if (const db::CarEntry* entry = natives->db().car(out.label)) out.model = entry->model;
    out.maker = value_text(call_car_data(vm, "GetMaker", out.label));
    out.country = value_text(call_car_data(vm, "GetCountry", out.label));
    out.category = value_text(call_car_data(vm, "GetCategory", out.label));
    if (const script::Value year = call_car_data(vm, "GetModelYear", out.label); year.is_number()) out.year = int(year.as_float());

    const script::Value color_index = call_car_method(vm, car_value, "getColorIndex");
    if (color_index.is_number()) out.paint_index = int(color_index.as_float());
    out.paint_name = value_text(call_car_method(vm, car_value, "getColorName"));
    out.drivetrain = value_text(call_car_method(vm, car_value, "getDTrainType"));

    script::Value price;
    if (used) price = call_car_method(vm, car_value, "getUsedPrice");
    else price = call_car_data(vm, "GetPrice", out.label);
    if (price.is_number()) {
        out.price_credits = std::int64_t(price.as_float());
        out.price_display = "Cr. " + menu::money_text(*out.price_credits, menu::price_magnification(runtime.region()));
    }
    if (used) {
        const menu::CarRecord& record = handle->record();
        out.odometer_m = record.odometer();
        out.engine_condition = record.condition(1);
        out.oil_condition = record.condition(2);
        out.dirt = record.condition(3);
        out.body_condition = record.condition(4);
        out.no_wear = record.no_wear();
    }

    const auto add_text_spec = [&](const char* name, const char* method) {
        const std::string value = value_text(call_car_method(vm, car_value, method));
        if (!value.empty()) out.specifications.push_back({name, value});
    };
    add_text_spec("engine_type", "getCatEngineType");
    add_text_spec("valves", "getCatEngineCam");
    add_text_spec("displacement", "getCatDisplacement");
    add_text_spec("drivetrain", "getDTrainType");
    add_text_spec("length_mm", "getLength");
    add_text_spec("width_mm", "getWidth");
    add_text_spec("height_mm", "getHeight");
    add_text_spec("wheelbase_mm", "getWheelBase");
    const menu::Database::Spec& catalog = natives->db().spec(out.label);
    if (!catalog.aspiration.empty()) out.specifications.push_back({"aspiration", catalog.aspiration});
    if (!catalog.power_rpm.empty()) out.specifications.push_back({"power_rpm", catalog.power_rpm});
    if (!catalog.torque_rpm.empty()) out.specifications.push_back({"torque_rpm", catalog.torque_rpm});
    if (const auto power = value_number(call_car_method(vm, car_value, "getCatPs"))) {
        out.specifications.push_back({"catalog_power", std::to_string(*power) + " " + runtime.game().power_unit().name});
    }
    if (const auto torque = value_number(call_car_method(vm, car_value, "getCatTq"))) {
        out.specifications.push_back({"catalog_torque", std::to_string(*torque) + " " + runtime.game().torque_unit().name});
    }
    if (const auto weight = value_number(call_car_method(vm, car_value, "getCatMs"))) out.specifications.push_back({"weight_kg", std::to_string(int(*weight))});
    (void)call_car_method(vm, car_value, "updateCurrentStatus");
    if (const auto power = value_number(call_car_method(vm, car_value, "getCurrentPs"))) {
        out.specifications.push_back({"current_power", std::to_string(*power) + " " + runtime.game().power_unit().name});
    }
    if (const auto torque = value_number(call_car_method(vm, car_value, "getCurrentTq"))) {
        out.specifications.push_back({"current_torque", std::to_string(*torque) + " " + runtime.game().torque_unit().name});
    }
    if (const auto weight = value_number(call_car_method(vm, car_value, "getCurrentWeight"))) out.specifications.push_back({"current_weight_kg", std::to_string(int(*weight))});
    if (used)
        if (const auto odometer = value_number(call_car_method(vm, car_value, "getOdometer"))) out.specifications.push_back({"odometer_display", std::to_string(*odometer)});

    collect_sale_text(*focus, out.displayed_details);
    if (out.displayed_details.empty()) collect_sale_text(*page, out.displayed_details);
    for (const PublishedField& field : out.displayed_details)
        if (field.name == "Price" && !field.value.empty()) out.price_display = field.value;
    return out;
}

} // namespace gt4r
