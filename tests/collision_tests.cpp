#include "collision_tests.h"

#include "collision/col_entry.h"
#include "test_support.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace tests {
namespace {

uint32_t U32At(const std::vector<uint8_t>& bytes, size_t offset) {
    uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

collision::Model SampleModel() {
    collision::Model model;
    model.boundsMin = {-1.0f, -1.0f, 0.0f};
    model.boundsMax = {1.0f, 1.0f, 2.0f};
    model.sphereCentre = {0.0f, 0.0f, 1.0f};
    model.sphereRadius = 1.5f;
    model.spheres.push_back({{0.0f, 0.0f, 1.0f}, 0.5f, {9, 0, 0x0F, 0}});
    model.boxes.push_back({{-1.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 2.0f}, {1, 0, 0x0F, 0}});
    model.faces.vertices = {{0, 0, 0}, {128, 0, 0}, {0, 128, 0}};
    model.faces.faces.push_back({{0, 1, 2}, 4, 0x0F});
    model.shadow.vertices = {{0, 0, 256}, {128, 0, 256}, {0, 128, 256}};
    model.shadow.faces.push_back({{0, 2, 1}, 0, 0x0F});
    return model;
}

void TestCol3Layout() {
    const std::vector<uint8_t> entry = collision::WriteCol3("lamppost1", 1226, SampleModel());
    Check(entry.size() % 4 == 0 && std::memcmp(entry.data(), "COL3", 4) == 0,
          "a COL3 entry is aligned and tagged");
    Check(U32At(entry, 4) == entry.size() - 8, "the size field counts from after itself");
    // Flags: not empty and a shadow mesh; spheres start right after the header.
    Check(U32At(entry, 80) == (2 | 16), "flags mark a non-empty model with a shadow mesh");
    Check(U32At(entry, 84) + 4 == 120, "spheres follow the 120-byte header");
    Check(U32At(entry, 88) + 4 == 140, "boxes follow the sphere");
    Check(U32At(entry, 108) == 1, "the shadow face count is stored");
    const uint32_t vertices = U32At(entry, 96) + 4;
    const uint32_t faces = U32At(entry, 100) + 4;
    Check(vertices == 168 && faces == 188, "vertices, aligned to four bytes, then faces");
    Check(U32At(entry, 112) + 4 == 196 && U32At(entry, 116) + 4 == 216,
          "shadow vertices and faces follow the faces");

    std::vector<uint8_t> file = entry;
    const std::vector<uint8_t> empty = collision::WriteCol3("empty", 7, collision::Model{});
    file.insert(file.end(), empty.begin(), empty.end());
    file.resize(file.size() + 64, 0);
    std::vector<collision::Entry> entries;
    std::string error;
    Check(collision::SplitArchive(file, entries, error) && entries.size() == 2,
          "an archive splits into its entries, trailing zeros ignored: " + error);
    Check(entries.size() == 2 && entries[0].name == "lamppost1" && entries[0].modelId == 1226 &&
              entries[0].bytes == entry && entries[1].name == "empty" &&
              U32At(entries[1].bytes, 80) == 0,
          "names, model IDs and bytes of the entries");
    file[entry.size()] = 'X';
    entries.clear();
    Check(!collision::SplitArchive(file, entries, error), "a broken entry is rejected");
}

}  // namespace

void RunCollisionTests() {
    std::printf("collision\n");
    TestCol3Layout();
}

}  // namespace tests
