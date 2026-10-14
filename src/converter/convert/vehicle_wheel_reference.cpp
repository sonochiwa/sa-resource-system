#include "converter/convert/vehicle_wheel_reference.h"

namespace convert {

bool VehicleWheelAsset(const ModelDefinition* model, int id, std::string& path,
                       std::string& error) {
    path.clear();
    if (!model || model->id != id) {
        error = "wheel model ID " + std::to_string(id) + " has no loaded IDE model";
        return false;
    }
    if (model->kind != ObjectKind::Object || model->area != "veh_mods" ||
        !model->vehicleUpgrade || model->lower.compare(0, 6, "wheel_") != 0) {
        error = "wheel model ID " + std::to_string(id) + " is not a converted wheel upgrade; "
                "use -1 or a veh_mods.ide wheel named by carmods.dat";
        return false;
    }
    path = "vehicles/upgrades/" + model->name;
    return true;
}

}  // namespace convert
