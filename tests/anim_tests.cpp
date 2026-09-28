#include "anim_tests.h"

#include "anim/anp3_writer.h"
#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "test_support.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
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
}

}  // namespace tests
