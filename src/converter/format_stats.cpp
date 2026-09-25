#include "converter/format_stats.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

void NumberRange::Add(double value) {
    if (!std::isfinite(value)) {
        ++nonFinite;
        return;
    }
    if (count == 0) {
        min = value;
        max = value;
    } else {
        min = std::min(min, value);
        max = std::max(max, value);
    }
    ++count;
}

void NumberRange::Merge(const NumberRange& other) {
    nonFinite += other.nonFinite;
    if (other.count == 0) {
        return;
    }
    min = count == 0 ? other.min : std::min(min, other.min);
    max = count == 0 ? other.max : std::max(max, other.max);
    count += other.count;
}

void FormatStats::CountInput(ParserId id, const std::string& file) {
    ParserStats& stats = parsers[static_cast<size_t>(id)];
    ++stats.inputs;
    std::string& lastFile = lastFiles[static_cast<size_t>(id)];
    if (lastFile != file) {
        lastFile = file;
        ++stats.files;
    }
}

bool FormatStats::Record(ParserId id, const std::string& file,
                         const formats::ParseStatus& status) {
    if (status.Ok()) {
        return true;
    }
    ParserStats& stats = parsers[static_cast<size_t>(id)];
    switch (status.failure) {
    case formats::ParseFailure::Truncated:
        ++stats.truncated;
        break;
    case formats::ParseFailure::Leftover:
        ++stats.leftover;
        break;
    default:
        ++stats.invalid;
        break;
    }
    stats.failures.push_back(ParserFailure{file, status.message});
    return false;
}

void FormatStats::AddItems(ParserId id, uint64_t count) {
    parsers[static_cast<size_t>(id)].items += count;
}

void FormatStats::Range(ParserId id, const std::string& key, double value) {
    parsers[static_cast<size_t>(id)].ranges[key].Add(value);
}

void FormatStats::Tally(ParserId id, const std::string& key, const std::string& value,
                        uint64_t count) {
    parsers[static_cast<size_t>(id)].tallies[key][value] += count;
}

void FormatStats::Range(ParserId id, const std::string& key, const NumberRange& values) {
    parsers[static_cast<size_t>(id)].ranges[key].Merge(values);
}

const ParserStats& FormatStats::Of(ParserId id) const {
    return parsers[static_cast<size_t>(id)];
}

const char* ParserName(ParserId id) {
    switch (id) {
    case ParserId::DffStructure:
        return "DFF structure";
    case ParserId::NodeName:
        return "Node Name";
    case ParserId::NightVertexColours:
        return "Night Vertex Colours";
    case ParserId::Breakable:
        return "Breakable Model";
    case ParserId::Effect2d:
        return "2D Effect";
    case ParserId::ReflectionMaterial:
        return "Reflection Material";
    case ParserId::SpecularMaterial:
        return "Specular Material";
    case ParserId::PipelineSet:
        return "Pipeline Set";
    case ParserId::MaterialEffects:
        return "Material Effects (MatFX)";
    case ParserId::UvAnimDictionary:
        return "UV Animation Dictionary";
    case ParserId::DffCollision:
        return "Collision Model (DFF)";
    case ParserId::ColFile:
        return "COL files";
    case ParserId::Ifp:
        return "IFP animations";
    case ParserId::Clumps:
        return "Clumps";
    case ParserId::Count:
        break;
    }
    return "";
}

const char* YesNo(bool value) {
    return value ? "yes" : "no";
}

std::string FormatNumber(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    return buffer;
}
