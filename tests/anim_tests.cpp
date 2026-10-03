#include "anim_tests.h"

#include "anim/anp3_writer.h"
#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "test_support.h"

#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace tests {
namespace {

std::string Base64(const std::vector<float>& values) {
    static const char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const auto* bytes = reinterpret_cast<const uint8_t*>(values.data());
    const size_t size = values.size() * sizeof(float);
    std::string text;
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t chunk = (bytes[i] << 16) | (i + 1 < size ? bytes[i + 1] << 8 : 0) |
                               (i + 2 < size ? bytes[i + 2] : 0);
        text += kAlphabet[(chunk >> 18) & 63];
        text += kAlphabet[(chunk >> 12) & 63];
        text += i + 1 < size ? kAlphabet[(chunk >> 6) & 63] : '=';
        text += i + 2 < size ? kAlphabet[chunk & 63] : '=';
    }
    return text;
}

// Times 0, 0.5, 1 (floats 0-2), a rotation track of three keys whose last one
// is stored negated, as Blender may write it (3-14), a translation track
// (15-23) and one key for the second clip (24-28).
std::string LibraryGlb() {
    const std::vector<float> data = {0.0f, 0.5f, 1.0f,
                                     0.0f, 0.0f, 0.0f, 1.0f,
                                     0.5f, 0.5f, 0.5f, 0.5f,
                                     0.0f, 0.0f, 0.0f, -1.0f,
                                     1.0f, 2.0f, 3.0f,
                                     1.0f, 2.0f, 3.0f,
                                     1.0f, 2.0f, 3.0f,
                                     0.0f,
                                     0.0f, 0.6f, 0.0f, 0.8f};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"name":"lib","children":[1,2]},)"
        R"({"name":" Spine","extras":{"gtasa":{"boneId":3}}},{"name":"Prop.001"}],)"
        R"("buffers":[{"byteLength":116,"uri":"data:application/octet-stream;base64,)" +
        Base64(data) +
        R"("}],"bufferViews":[{"buffer":0,"byteLength":116}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":3,"type":"SCALAR","min":[0],"max":[1]},)"
        R"({"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC4"},)"
        R"({"bufferView":0,"byteOffset":60,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":96,"componentType":5126,"count":1,"type":"SCALAR",)"
        R"("min":[0],"max":[0]},)"
        R"({"bufferView":0,"byteOffset":100,"componentType":5126,"count":1,"type":"VEC4"}],)"
        R"("animations":[{"name":"walk","samplers":[)"
        R"({"input":0,"output":1,"extras":{"gtasa":{"start":0.25}}},{"input":0,"output":2}],)"
        R"("channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}},)"
        R"({"sampler":1,"target":{"node":2,"path":"translation"}}]},)"
        R"({"name":"idle","extras":{"gtasa":{"compressed":false}},)"
        R"("samplers":[{"input":3,"output":4}],)"
        R"("channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}}]}]})";
    return MakeGlb(json);
}

template <typename T>
T At(const std::vector<uint8_t>& bytes, size_t offset) {
    T value{};
    if (offset + sizeof(T) <= bytes.size()) {
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    }
    return value;
}

std::string NameAt(const std::vector<uint8_t>& bytes, size_t offset) {
    return offset < bytes.size() ? std::string(reinterpret_cast<const char*>(&bytes[offset]))
                                 : std::string();
}

void TestLibrary(anim::Library& library) {
    const std::string glb = LibraryGlb();
    std::string error;
    const bool read = anim::ReadLibrary(reinterpret_cast<const uint8_t*>(glb.data()), glb.size(),
                                        library, error);
    Check(read, "the library glb reads: " + error);
    if (!read) {
        return;
    }
    Check(library.clips.size() == 2, "two clips");
    const anim::Clip& walk = library.clips[0];
    Check(walk.name == "walk" && !walk.uncompressed && walk.sequences.size() == 2,
          "the first clip binds two nodes");
    const anim::Sequence& spine = walk.sequences[0];
    Check(spine.boneTag == 3 && spine.name == " Spine" && !spine.translation,
          "a node with boneId binds by tag");
    Check(spine.keys.size() == 3 && spine.keys[0].time == 0.25f && spine.keys[2].time == 1.25f,
          "sampler start shifts the stored times");
    const float* q = spine.keys[1].rotation;
    Check(q[0] == 0.5f && q[1] == -0.5f && q[2] == 0.5f && q[3] == 0.5f,
          "rotations return to GTA axes");
    Check(spine.keys[2].rotation[3] == 1.0f,
          "a negated key returns to the hemisphere of the one before");
    const anim::Sequence& prop = walk.sequences[1];
    Check(prop.name == "Prop" && prop.boneTag == -1 && prop.translation,
          "the Blender suffix is removed and a node without boneId binds by name");
    Check(prop.keys[0].translation[0] == 1.0f && prop.keys[0].translation[1] == -3.0f &&
              prop.keys[0].translation[2] == 2.0f,
          "translations return to GTA axes");
    Check(library.clips[1].uncompressed, "compressed false keeps floats");
}

void TestAnp3(const anim::Library& library) {
    std::vector<uint8_t> bytes;
    std::string error;
    Check(anim::WriteAnp3(library, bytes, error), "ANP3 written: " + error);
    Check(NameAt(bytes, 0).rfind("ANP3", 0) == 0 && At<uint32_t>(bytes, 4) == bytes.size() - 8,
          "ANP3 header and size");
    Check(NameAt(bytes, 8) == "block" && At<uint32_t>(bytes, 32) == 2, "block name and clips");
    // Clip "walk": name, sequence count, frame bytes, flags.
    Check(NameAt(bytes, 36) == "walk" && At<uint32_t>(bytes, 60) == 2 &&
              At<uint32_t>(bytes, 64) == 3 * 10 + 3 * 16 && At<uint32_t>(bytes, 68) == 1,
          "the first clip is compressed");
    // Sequence " Spine": frame type 3, three keys, tag 3, then its keys.
    Check(NameAt(bytes, 72) == " Spine" && At<uint32_t>(bytes, 96) == 3 &&
              At<uint32_t>(bytes, 100) == 3 && At<int32_t>(bytes, 104) == 3,
          "the tagged sequence header");
    const size_t key1 = 108 + 10;
    Check(At<int16_t>(bytes, key1) == 2048 && At<int16_t>(bytes, key1 + 2) == -2048 &&
              At<int16_t>(bytes, key1 + 8) == 45,
          "rotations in 1/4096 and times in 1/60 s from the start");
    // Sequence "Prop": frame type 4, rest rotation, translation in 1/1024.
    const size_t prop = 108 + 30;
    Check(NameAt(bytes, prop) == "Prop" && At<uint32_t>(bytes, prop + 24) == 4 &&
              At<int32_t>(bytes, prop + 32) == -1,
          "the named sequence header");
    const size_t propKey = prop + 36;
    Check(At<int16_t>(bytes, propKey + 6) == 4096 && At<int16_t>(bytes, propKey + 10) == 1024 &&
              At<int16_t>(bytes, propKey + 12) == -3072 &&
              At<int16_t>(bytes, propKey + 14) == 2048,
          "translation keys");
    // Clip "idle": one float sequence.
    const size_t idle = propKey + 3 * 16;
    Check(NameAt(bytes, idle) == "idle" && At<uint32_t>(bytes, idle + 32) == 0 &&
              At<uint32_t>(bytes, idle + 36 + 24) == 1,
          "the float clip keeps frame type 1");
}

void TestAnpk(const anim::Library& library) {
    std::vector<uint8_t> bytes;
    std::string error;
    Check(anim::WriteAnpk(library, bytes, error), "ANPK written: " + error);
    Check(NameAt(bytes, 0).rfind("ANPK", 0) == 0 && At<uint32_t>(bytes, 4) == bytes.size() - 8,
          "ANPK header and size");
    Check(NameAt(bytes, 8).rfind("INFO", 0) == 0 && At<uint32_t>(bytes, 16) == 2 &&
              NameAt(bytes, 20) == "block",
          "ANPK INFO with the clip count and block name");
    const std::string text(bytes.begin(), bytes.end());
    const size_t object = text.find("ANIM");
    Check(object != std::string::npos && At<uint32_t>(bytes, object + 4) == 44 &&
              NameAt(bytes, object + 8) == " Spine" && At<int32_t>(bytes, object + 48) == 3,
          "the ANIM section carries name and tag");
    const size_t frames = text.find("KR00");
    // Second key: the conjugate of (0.5, -0.5, 0.5, 0.5), then its time.
    const size_t key1 = frames + 8 + 20;
    Check(frames != std::string::npos && At<float>(bytes, key1) == -0.5f &&
              At<float>(bytes, key1 + 4) == 0.5f && At<float>(bytes, key1 + 16) == 0.75f,
          "ANPK stores conjugated rotations and float times");
}

// One bone keyed at inputs 0, 0.001 and 0.002 (floats 0-2) with rotations
// (0, 0, 0, 1), (0, 0, 0, -1), (0, 0, 0, 1) (3-14), translations (0, 0, 0)
// and twice (1, 2, 3) (15-23) and the given scales (24-32). The sampler
// extras.gtasa objects are passed in.
std::string StoredKeysGlb(const std::string& rotation, const std::string& translation,
                          float scale) {
    const std::vector<float> data = {0.0f, 0.001f, 0.002f,
                                     0.0f, 0.0f, 0.0f, 1.0f,
                                     0.0f, 0.0f, 0.0f, -1.0f,
                                     0.0f, 0.0f, 0.0f, 1.0f,
                                     0.0f, 0.0f, 0.0f,
                                     1.0f, 2.0f, 3.0f,
                                     1.0f, 2.0f, 3.0f,
                                     1.0f, 1.0f, 1.0f,
                                     1.0f, 1.0f, 1.0f,
                                     1.0f, 1.0f, scale};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"name":"lib","children":[1],)"
        R"("extras":{"gtasa":{"role":"root","formatVersion":1,"floatKeys":true}}},)"
        R"({"name":"Bone","extras":{"gtasa":{"boneId":3}}}],)"
        R"("buffers":[{"byteLength":132,"uri":"data:application/octet-stream;base64,)" +
        Base64(data) +
        R"("}],"bufferViews":[{"buffer":0,"byteLength":132}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":3,"type":"SCALAR","min":[0],)"
        R"("max":[0.002]},)"
        R"({"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC4"},)"
        R"({"bufferView":0,"byteOffset":60,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":96,"componentType":5126,"count":3,"type":"VEC3"}],)"
        R"("animations":[{"name":"clip","samplers":[)"
        R"({"input":0,"output":1,"extras":{"gtasa":)" + rotation + R"(}},)"
        R"({"input":0,"output":2,"extras":{"gtasa":)" + translation + R"(}},)"
        R"({"input":0,"output":3}],)"
        R"("channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}},)"
        R"({"sampler":1,"target":{"node":1,"path":"translation"}},)"
        R"({"sampler":2,"target":{"node":1,"path":"scale"}}]}]})";
    return MakeGlb(json);
}

// Stored times 1, 1 and 0.99 s; key 1 rotation in the other hemisphere, key 2
// rotation with a NaN and a subnormal component; key 0 translation infinite.
std::string RotationExtras() {
    return R"({"start":1,"storedTimes":[[1,1],[2,0.99]],)"
           R"("storedValues":[[1,0,0,0,-1],[2,"0x7FC00000","0x00000001",0,1]]})";
}

std::string TranslationExtras() {
    return R"({"start":1,"storedTimes":[[1,1],[2,0.99]],"storedValues":[[0,"0x7F800000",0,0]]})";
}

bool ReadGlb(const std::string& glb, anim::Library& library, std::string& error) {
    return anim::ReadLibrary(reinterpret_cast<const uint8_t*>(glb.data()), glb.size(), library,
                             error);
}

uint32_t Bits(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

void TestStoredKeys() {
    anim::Library library;
    std::string error;
    const bool read =
        ReadGlb(StoredKeysGlb(RotationExtras(), TranslationExtras(), 1.0f), library, error);
    Check(read, "a library with stored keys reads: " + error);
    if (!read || library.clips.size() != 1 || library.clips[0].sequences.size() != 1 ||
        library.clips[0].sequences[0].keys.size() != 3) {
        Check(false, "one sequence of three keys");
        return;
    }
    const std::vector<anim::Key>& keys = library.clips[0].sequences[0].keys;
    Check(library.floatKeys && library.ignoredChannels == 1,
          "floatKeys is read from the root and a scale channel of one is ignored");
    Check(keys[0].time == 1.0f && keys[1].time == 1.0f && keys[2].time == 0.99f,
          "stored times that repeat and step back come back exactly");
    Check(keys[1].rotation[3] == -1.0f,
          "a stored rotation in the other hemisphere is not aligned");
    Check(Bits(keys[2].rotation[0]) == 0x7FC00000u && Bits(keys[2].rotation[2]) == 1u &&
              keys[2].rotation[3] == 1.0f,
          "stored NaN and subnormal components come back bit for bit, in GTA axes");
    Check(Bits(keys[0].translation[0]) == 0x7F800000u && keys[1].translation[1] == -3.0f,
          "a stored translation replaces the output value");
    Check(anim::ClipsBeyondCompressedRange(library) == std::vector<std::string>{"clip"},
          "a NaN rotation is beyond the compressed range");
    library.name = "block";
    std::vector<uint8_t> bytes;
    Check(anim::WritePackage(library, false, bytes, error) &&
              NameAt(bytes, 0).rfind("ANPK", 0) == 0,
          "a library with floatKeys is handed over as ANPK");
    const size_t frames = std::string(bytes.begin(), bytes.end()).find("KRT0");
    // Third key: the conjugate rotation, the translation, then the time.
    const size_t key2 = frames + 8 + 2 * 32;
    Check(frames != std::string::npos && At<uint32_t>(bytes, key2) == 0xFFC00000u &&
              At<float>(bytes, key2 + 28) == 0.99f,
          "ANPK keys carry the stored bits");
}

void TestRejectedLibraries() {
    const std::pair<std::string, const char*> cases[] = {
        {R"({"storedTimes":[[3,1]]})", "a stored key past the last key"},
        {R"({"storedTimes":[[2,1],[1,1]]})", "stored keys out of order"},
        {R"({"storedValues":[[1,0,0,0]]})", "a stored rotation of three components"},
        {R"({"storedValues":[[1,"0x7FC0000",0,0,1]]})", "a bit pattern of seven digits"},
    };
    for (const auto& [extras, what] : cases) {
        anim::Library library;
        std::string error;
        Check(!ReadGlb(StoredKeysGlb(extras, "{}", 1.0f), library, error), what);
    }
    anim::Library library;
    std::string error;
    Check(!ReadGlb(StoredKeysGlb("{}", "{}", 2.0f), library, error) &&
              error.find("scale") != std::string::npos,
          "a scale channel other than one is rejected: " + error);
}

// One bone keyed at inputs 0 and 0.001 with rotation (0, 0, 0, 1) and a
// CUBICSPLINE scale of one whose in- and out-tangents are the given value.
std::string CubicScaleGlb(float tangent) {
    const float t = tangent;
    const std::vector<float> data = {0.0f, 0.001f,
                                     0.0f, 0.0f, 0.0f, 1.0f,
                                     0.0f, 0.0f, 0.0f, 1.0f,
                                     t, t, t, 1.0f, 1.0f, 1.0f, t, t, t,
                                     t, t, t, 1.0f, 1.0f, 1.0f, t, t, t};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"name":"lib","children":[1],)"
        R"("extras":{"gtasa":{"role":"root","formatVersion":1}}},)"
        R"({"name":"Bone","extras":{"gtasa":{"boneId":3}}}],)"
        R"("buffers":[{"byteLength":112,"uri":"data:application/octet-stream;base64,)" +
        Base64(data) +
        R"("}],"bufferViews":[{"buffer":0,"byteLength":112}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR","min":[0],)"
        R"("max":[0.001]},)"
        R"({"bufferView":0,"byteOffset":8,"componentType":5126,"count":2,"type":"VEC4"},)"
        R"({"bufferView":0,"byteOffset":40,"componentType":5126,"count":6,"type":"VEC3"}],)"
        R"("animations":[{"name":"clip","samplers":[{"input":0,"output":1},)"
        R"({"input":0,"output":2,"interpolation":"CUBICSPLINE"}],)"
        R"("channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}},)"
        R"({"sampler":1,"target":{"node":1,"path":"scale"}}]}]})";
    return MakeGlb(json);
}

// A CUBICSPLINE scale holds one only with flat tangents; its tangents are
// no scale values.
void TestCubicScale() {
    anim::Library flat;
    std::string error;
    const bool read = ReadGlb(CubicScaleGlb(0.0f), flat, error);
    Check(read && flat.ignoredChannels == 1,
          "a CUBICSPLINE scale of one with flat tangents is ignored: " + error);
    anim::Library curved;
    error.clear();
    Check(!ReadGlb(CubicScaleGlb(0.5f), curved, error) &&
              error.find("scale") != std::string::npos,
          "a CUBICSPLINE scale whose tangents leave one is rejected");
}

// A compressed clip of one key whose values sit just off the grid, as an
// editor's float math leaves them.
anim::Library OffGridLibrary() {
    anim::Library library;
    library.name = "block";
    anim::Clip clip;
    clip.name = "clip";
    anim::Sequence sequence;
    sequence.name = "Bone";
    sequence.translation = true;
    anim::Key key;
    key.time = 0.74999994f;
    const float rotation[4] = {0.49999997f, -0.49999997f, 0.1234567f, 0.8660254f};
    std::memcpy(key.rotation, rotation, sizeof(rotation));
    key.translation[0] = 0.99999994f;
    sequence.keys.push_back(key);
    clip.sequences.push_back(sequence);
    library.clips.push_back(clip);
    return library;
}

void TestRounding() {
    const anim::Library library = OffGridLibrary();
    std::vector<uint8_t> bytes;
    std::string error;
    Check(anim::WriteAnp3(library, bytes, error), "ANP3 written: " + error);
    // The key after the package, clip and sequence headers.
    const size_t key = 36 + 36 + 36;
    Check(At<int16_t>(bytes, key) == 2048 && At<int16_t>(bytes, key + 2) == -2048 &&
              At<int16_t>(bytes, key + 4) == 506 && At<int16_t>(bytes, key + 8) == 45 &&
              At<int16_t>(bytes, key + 10) == 1024,
          "compressed values are rounded to the nearest step");
    unsigned int saved = 0;
    unsigned int unused = 0;
    _controlfp_s(&saved, 0, 0);
    _controlfp_s(&unused, _PC_24, _MCW_PC);
    std::vector<uint8_t> single;
    anim::Library read;
    const std::string glb = StoredKeysGlb(RotationExtras(), TranslationExtras(), 1.0f);
    const bool written = anim::WriteAnp3(library, single, error) && ReadGlb(glb, read, error);
    _controlfp_s(&unused, saved, _MCW_PC);
    anim::Library expected;
    ReadGlb(glb, expected, error);
    const auto& a = read.clips.empty() ? std::vector<anim::Key>() : read.clips[0].sequences[0].keys;
    const auto& b = expected.clips[0].sequences[0].keys;
    Check(written && single == bytes && a.size() == b.size() &&
              std::memcmp(a.data(), b.data(), a.size() * sizeof(anim::Key)) == 0,
          "the x87 precision Direct3D sets changes no key");
}

}  // namespace

void RunAnimationTests() {
    std::printf("animation\n");
    anim::Library library;
    TestLibrary(library);
    if (library.clips.size() != 2) {
        return;
    }
    library.name = "block";
    TestAnp3(library);
    TestAnpk(library);
    TestStoredKeys();
    TestRejectedLibraries();
    TestCubicScale();
    TestRounding();
}

}  // namespace tests
