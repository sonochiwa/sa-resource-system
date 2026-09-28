#include "converter/convert/ipl_lods.h"

#include "converter/ascii_text.h"
#include "converter/binary.h"
#include "converter/file_io.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace convert {

namespace {

constexpr const char* kGtaDat = "data/gta.dat";
constexpr const char* kStreamMarker = "_stream";
// Binary IPL: "bnry", six counts, then offset/size pairs; instances are
// position, rotation quaternion, model ID, interior, lod index.
constexpr size_t kBinaryHeaderSize = 76;
constexpr size_t kBinaryInstanceCountOffset = 4;
constexpr size_t kBinaryInstanceOffsetOffset = 28;
constexpr size_t kBinaryInstanceSize = 40;
constexpr size_t kBinaryInstanceModelOffset = 28;
constexpr size_t kBinaryInstanceLodOffset = 36;
constexpr size_t kTextLodColumn = 10;

std::string Stem(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    std::string stem;
    std::string extension;
    SplitFileName(slash == std::string::npos ? path : path.substr(slash + 1), stem, extension);
    return stem;
}

}

bool IplLods::Load(const std::filesystem::path& gameDir, ArchiveSet& archives,
                   std::string& error) {
    std::vector<std::string> datLines;
    if (!ReadFileLines(gameDir / std::filesystem::u8path(kGtaDat), datLines, error)) {
        return false;
    }
    for (const std::string& datLine : datLines) {
        const std::vector<std::string> fields = SplitFields(datLine);
        if (fields.size() < 2 || ToLowerAscii(fields[0]) != "ipl") {
            continue;
        }
        std::string path = ToLowerAscii(fields[1]);
        std::replace(path.begin(), path.end(), '\\', '/');
        std::vector<std::string> lines;
        if (!ReadFileLines(gameDir / std::filesystem::u8path(path), lines, error)) {
            return false;
        }
        std::vector<Instance>& instances = textIpls[Stem(path)];
        std::string section;
        for (const std::string& raw : lines) {
            const std::string line = TrimAscii(std::string_view(raw).substr(0, raw.find('#')));
            const std::vector<std::string> columns = SplitFields(line);
            if (columns.size() == 1) {
                const std::string word = ToLowerAscii(columns[0]);
                section = word == "end" ? std::string() : word;
                continue;
            }
            if (section != "inst" || columns.size() <= kTextLodColumn) {
                continue;
            }
            Instance instance;
            instance.model = static_cast<int32_t>(std::strtol(columns[0].c_str(), nullptr, 10));
            instance.lod =
                static_cast<int32_t>(std::strtol(columns[kTextLodColumn].c_str(), nullptr, 10));
            instances.push_back(instance);
        }
        textInstances += instances.size();
        AddLinks(instances, instances);
    }
    for (const std::string& name : archives.EntriesWithExtension("ipl")) {
        const size_t marker = name.find(kStreamMarker);
        if (marker == std::string::npos) {
            continue;
        }
        std::vector<uint8_t> bytes;
        if (!archives.Read(name, bytes, error)) {
            return false;
        }
        if (bytes.size() < kBinaryHeaderSize || std::memcmp(bytes.data(), "bnry", 4) != 0) {
            continue;
        }
        const uint32_t count = ReadValue<uint32_t>(bytes.data() + kBinaryInstanceCountOffset);
        const uint32_t offset = ReadValue<uint32_t>(bytes.data() + kBinaryInstanceOffsetOffset);
        std::vector<Instance> instances;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t at = offset + static_cast<size_t>(i) * kBinaryInstanceSize;
            if (at + kBinaryInstanceSize > bytes.size()) {
                break;
            }
            Instance instance;
            instance.model = ReadValue<int32_t>(bytes.data() + at + kBinaryInstanceModelOffset);
            instance.lod = ReadValue<int32_t>(bytes.data() + at + kBinaryInstanceLodOffset);
            instances.push_back(instance);
        }
        streamInstances += instances.size();
        const auto related = textIpls.find(name.substr(0, marker));
        AddLinks(instances, related != textIpls.end() ? related->second : std::vector<Instance>());
    }
    return true;
}

void IplLods::AddLinks(const std::vector<Instance>& instances,
                       const std::vector<Instance>& targets) {
    for (const Instance& instance : instances) {
        Links& entry = links[instance.model];
        ++entry.instances;
        if (instance.lod < 0) {
            ++entry.withoutLod;
            continue;
        }
        if (static_cast<size_t>(instance.lod) >= targets.size()) {
            ++brokenLinks;
            ++entry.withoutLod;
            continue;
        }
        entry.lods.insert(targets[static_cast<size_t>(instance.lod)].model);
    }
}

int32_t IplLods::UniqueLod(int32_t modelId) const {
    const Links* entry = For(modelId);
    if (entry == nullptr || entry->withoutLod != 0 || entry->lods.size() != 1) {
        return -1;
    }
    return *entry->lods.begin();
}

const IplLods::Links* IplLods::For(int32_t modelId) const {
    const auto found = links.find(modelId);
    return found != links.end() ? &found->second : nullptr;
}

}
