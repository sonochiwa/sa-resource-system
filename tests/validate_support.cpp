#include "validate_support.h"

#include "converter/validate/schemas.h"
#include "converter/validate/validate_input.h"
#include "converter/validate/validation.h"
#include "test_support.h"

#include <cstdint>
#include <cstring>

namespace tests {

const char kGlbTail[] = R"(
  "accessors": [
    {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,"min":[0,0,0],"max":[1,1,0]},
    {"bufferView":1,"componentType":5123,"type":"SCALAR","count":3},
    {"bufferView":2,"componentType":5121,"normalized":true,"type":"VEC4","count":3}],
  "bufferViews": [{"buffer":0,"byteOffset":0,"byteLength":36},
    {"buffer":0,"byteOffset":36,"byteLength":6},{"buffer":0,"byteOffset":44,"byteLength":12}],
  "buffers": [{"byteLength":56}],
  "meshes": [
    {"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]},
    {"name":"tri_u8","primitives":[{"attributes":{"POSITION":0,"COLOR_0":2},"indices":1,
     "material":0}]},
    {"name":"col","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":1}]},
    {"name":"col_bad","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],
  "materials": [{"name":"body"},{"name":"collision","extras":{"gtasa":{"surface":"CAR"}}}],
  "scene": 0)";

const char kRoot[] = R"({"role":"root"})";

const char kObjectData[] = R"({"drawDistance":100})";

std::string TriangleBinary() {
    const float positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const uint16_t indices[4] = {0, 1, 2, 0};
    const uint8_t colours[12] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255};
    std::string bin(reinterpret_cast<const char*>(positions), sizeof(positions));
    bin.append(reinterpret_cast<const char*>(indices), sizeof(indices));
    bin.append(reinterpret_cast<const char*>(colours), sizeof(colours));
    return bin;
}

std::string Glb(const std::string& rootExtras, const std::vector<std::string>& nodes,
                const std::string& extra) {
    std::string children;
    std::string list;
    for (size_t i = 0; i < nodes.size(); ++i) {
        children += (i == 0 ? "" : ",") + std::to_string(i + 1);
        list += "," + nodes[i];
    }
    const std::string json = R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],)"
                             R"("nodes":[{"name":"model","children":[)" +
                             children + R"(],"extras":{"gtasa":)" + rootExtras + "}}" + list +
                             "]," + extra + kGlbTail + "}";
    return MakeGlb(json, TriangleBinary());
}

std::string WithData(const std::string& glb, const std::string& data) {
    constexpr char kRootRole[] = R"("role":"root")";
    uint32_t length = 0;
    std::memcpy(&length, glb.data() + 12, sizeof(length));
    std::string json = glb.substr(20, length);
    const std::string rest = glb.substr(20 + length);
    const size_t open = data.find('{');
    const size_t close = data.rfind('}');
    const std::string members = data.substr(open + 1, close - open - 1);
    const size_t root = json.find(kRootRole);
    if (root == std::string::npos || members.find_first_not_of(" \n") == std::string::npos) {
        return glb;
    }
    json.insert(root + sizeof(kRootRole) - 1, "," + members);
    json.erase(json.find_last_not_of(' ') + 1);
    std::string out = MakeGlb(json) + rest;
    const uint32_t total = static_cast<uint32_t>(out.size());
    std::memcpy(&out[8], &total, sizeof(total));
    return out;
}

void WriteAsset(const std::wstring& mod, const std::string& path, const std::string& data,
                const std::string& glb) {
    std::wstring file = mod + L"\\" + std::wstring(path.begin(), path.end()) + L".glb";
    for (wchar_t& c : file) {
        c = c == L'/' ? L'\\' : c;
    }
    WriteFile(file, WithData(glb, data));
}

bool ValidationResult::Has(validate::Severity severity, const std::string& text) const {
    for (const validate::Diagnostic& d : report.Diagnostics()) {
        if (d.severity == severity && (d.message.find(text) != std::string::npos ||
                                       d.subject.find(text) != std::string::npos)) {
            return true;
        }
    }
    return false;
}

std::string ValidationResult::Dump() const {
    std::string text;
    for (const validate::Diagnostic& d : report.Diagnostics()) {
        text += "\n    [" + d.asset + "] " + d.subject + ": " + d.message;
    }
    return text + "\n    " + error;
}

void RunValidate(const std::wstring& path, ValidationResult& result) {
    validate::Schemas schemas;
    validate::InputOptions options;
    options.path = path;
    validate::ValidationInput input;
    if (!validate::LoadSchemas(schemas, result.error) ||
        !validate::ResolveInput(options, input, result.error)) {
        return;
    }
    result.assets = validate::Validate(input, schemas, result.report);
    validate::ReleaseInput(input);
}

}  // namespace tests
