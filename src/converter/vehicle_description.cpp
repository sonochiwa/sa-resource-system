#include "converter/vehicle_description.h"

#include "converter/json_writer.h"
#include "vehicle/vehicle_classes.h"
#include "version.h"

#include <cstdio>

namespace {

void BeginEntry(JsonWriter& json, const char* frame, const char* kind,
                const char* role) {
    json.BeginObject();
    json.StringField("key", frame);
    json.StringField("kind", kind);
    json.BeginObjectField("data");
    json.StringField("role", role);
}

void WritePivot(JsonWriter& json, const vehicle::PivotEntry& pivot) {
    BeginEntry(json, pivot.frame, "part", pivot.role);
    if (*pivot.side) {
        json.StringField("side", pivot.side);
    }
    if (pivot.index) {
        json.IntField("index", pivot.index);
    }
    if (*pivot.motion) {
        json.StringField("motion", pivot.motion);
    }
    json.EndObject();
    json.IntField("componentId", pivot.id);
    json.BoolField("damageable", pivot.damageable);
    json.BoolField("mainWheel", pivot.mainWheel);
    json.EndObject();
}

}  // namespace

int RunDescribeVehicle(const std::wstring& vehicleType) {
    std::string type;
    for (wchar_t character : vehicleType) {
        if (character > 0x7f) {
            std::fprintf(stderr, "error: unknown vehicleType\n");
            return 2;
        }
        type.push_back(static_cast<char>(character));
    }
    vehicle::VehicleClass vehicleClass;
    if (!vehicle::ClassFromVehicleType(type, vehicleClass)) {
        std::fprintf(stderr, "error: unknown vehicleType: %s\n", type.c_str());
        return 2;
    }
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", 1);
    json.StringField("resourceSystemVersion", PLUGIN_VERSION);
    json.StringField("vehicleType", type);
    json.BeginArrayField("entries");
    for (const auto& pivot : vehicle::Pivots(vehicleClass)) {
        WritePivot(json, pivot);
    }
    for (const auto& dummy : vehicle::Dummies(vehicleClass)) {
        BeginEntry(json, dummy.frame, "dummy", "dummy");
        json.StringField("dummy", dummy.dummy);
        json.EndObject();
        json.EndObject();
    }
    for (const auto& mount : vehicle::UpgradeMounts(vehicleClass)) {
        BeginEntry(json, mount.frame, "mount", "upgradeMount");
        json.StringField("upgradeSlot", mount.slot);
        if (mount.damaged) {
            json.StringField("state", "damaged");
        }
        json.EndObject();
        json.EndObject();
    }
    json.EndArray();
    json.BoolField("hasExtras", vehicle::HasExtras(vehicleClass));
    json.BoolField("extrasUnderRoot", vehicle::ExtrasUnderRoot(vehicleClass));
    json.EndObject();
    std::puts(json.Text().c_str());
    return 0;
}
