#include "converter/convert/skeleton_extras.h"

#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr int kFormatVersion = 1;

}

std::string RootNodeExtras() {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("role", "root");
    json.IntField("formatVersion", kFormatVersion);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

std::string FloatKeysRootExtras() {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("role", "root");
    json.IntField("formatVersion", kFormatVersion);
    json.BoolField("floatKeys", true);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

std::string JointNodeExtras(int32_t boneId) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.IntField("boneId", boneId);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

std::string JointTransformNote(const std::string& jointName) {
    return "joint " + jointName + ": shear or mirroring of the frame matrix is dropped; a "
           "joint holds translation, rotation and scale, and the engine builds bone matrices "
           "from animation rotations and positions";
}

}
