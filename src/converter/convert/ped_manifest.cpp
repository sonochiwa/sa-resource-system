#include "converter/convert/ped_manifest.h"

#include "converter/ascii_text.h"
#include "converter/convert/loose_textures.h"
#include "converter/json_writer.h"

#include <iterator>

namespace convert {

namespace {

// peds.ide column 7 bit names, bit 0 first (asset schema pedCarGroup).
constexpr const char* kCarGroups[] = {
    "normal", "poorFamily", "richFamily", "executive", "worker",     "big",     "taxi",
    "moped",  "motorbike",  "leisureBoat", "workerBoat", "bicycle", "onFoot",
};

// peds.ide radio values 0-12 (asset schema radio).
constexpr const char* kRadioStations[] = {
    "playbackFm", "kRose", "kDst",         "bounceFm",     "sfUr", "radioLosSantos", "radioX",
    "csr",        "kJahWest", "masterSounds", "wctr", "userTracks", "off",
};

constexpr uint32_t kBuysDrugs = 0x1;

bool WriteCarGroups(JsonWriter& json, uint32_t mask, std::string& error) {
    if ((mask >> std::size(kCarGroups)) != 0) {
        error = "cars mask " + FormatHex(mask, 4) + " has bits without a name";
        return false;
    }
    json.BeginArrayField("carsCanDrive");
    for (size_t bit = 0; bit < std::size(kCarGroups); ++bit) {
        if ((mask & (1u << bit)) != 0) {
            json.String(kCarGroups[bit]);
        }
    }
    json.EndArray();
    return true;
}

bool WriteRadio(JsonWriter& json, int first, int second, std::string& error) {
    const int stations = static_cast<int>(std::size(kRadioStations));
    if (first < 0 || first >= stations || second < 0 || second >= stations) {
        error = "radio " + std::to_string(first) + "," + std::to_string(second) +
                " is outside 0-12";
        return false;
    }
    json.BeginArrayField("radio");
    json.String(kRadioStations[first]);
    json.String(kRadioStations[second]);
    json.EndArray();
    return true;
}

// Voices are engine table names; the schema requires the VOICE_ prefix.
bool IsVoiceName(const std::string& name) {
    return name.compare(0, 6, "VOICE_") == 0;
}

}

bool BuildPedManifest(const PedDefinition& definition,
                      const std::vector<const TextureImage*>& looseTextures, std::string& manifest,
                      std::string& error) {
    if ((definition.flags & ~kBuysDrugs) != 0) {
        error = "flags " + FormatHex(definition.flags, 4) + " have bits without a name";
        return false;
    }
    if (!IsVoiceName(definition.voiceMin) || !IsVoiceName(definition.voiceMax)) {
        error = "voice " + definition.voiceMin + ".." + definition.voiceMax +
                " is not a voice table name";
        return false;
    }
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", 1);
    json.StringField("type", "ped");
    json.IntField("legacyId", definition.id);
    json.StringField("pedType", definition.pedType);
    json.StringField("statType", definition.statType);
    json.StringField("animGroup", definition.animGroup);
    if (!WriteCarGroups(json, definition.carsMask, error)) {
        return false;
    }
    json.BeginArrayField("flags");
    if ((definition.flags & kBuysDrugs) != 0) {
        json.String("buysDrugs");
    }
    json.EndArray();
    if (ToLowerAscii(definition.animFile) == "null") {
        json.NullField("animationBlock");
    } else {
        json.StringField("animationBlock", definition.animFile);
    }
    if (!WriteRadio(json, definition.radio1, definition.radio2, error)) {
        return false;
    }
    json.BeginObjectField("voice");
    json.StringField("type", definition.voiceType);
    json.StringField("min", definition.voiceMin);
    json.StringField("max", definition.voiceMax);
    json.EndObject();
    WriteLooseTextureSettings(json, looseTextures);
    json.EndObject();
    manifest = json.Text();
    return true;
}

std::string BuildLoadedByNameManifest(const std::vector<const TextureImage*>& looseTextures) {
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", 1);
    json.StringField("type", "ped");
    json.BoolField("loadedByName", true);
    WriteLooseTextureSettings(json, looseTextures);
    json.EndObject();
    return json.Text();
}

}
