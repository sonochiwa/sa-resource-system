#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Results of running the GTA data parsers over every file: per parser the
// inputs, items and failures, plus value ranges and value counts that a
// format specification needs.
enum class ParserId {
    DffStructure,
    NodeName,
    NightVertexColours,
    Breakable,
    Effect2d,
    ReflectionMaterial,
    SpecularMaterial,
    PipelineSet,
    MaterialEffects,
    UvAnimDictionary,
    DffCollision,
    ColFile,
    Ifp,
    Clumps,
    Count,
};

constexpr size_t kParserCount = static_cast<size_t>(ParserId::Count);

struct NumberRange {
    uint64_t count = 0;
    // NaN and infinities are counted here and left out of min and max.
    uint64_t nonFinite = 0;
    double min = 0.0;
    double max = 0.0;

    void Add(double value);
    void Merge(const NumberRange& other);
};

struct ParserFailure {
    std::string file;
    std::string reason;
};

struct ParserStats {
    // Files with at least one input for this parser.
    uint64_t files = 0;
    // Chunks or files handed to the parser.
    uint64_t inputs = 0;
    // Records the parser produced: names, effects, entries, clips.
    uint64_t items = 0;
    uint64_t truncated = 0;
    uint64_t leftover = 0;
    uint64_t invalid = 0;
    std::vector<ParserFailure> failures;
    std::map<std::string, NumberRange> ranges;
    std::map<std::string, std::map<std::string, uint64_t>> tallies;
};

class FormatStats {
public:
    // Counts one input, and its file when the file is new to the parser.
    void CountInput(ParserId id, const std::string& file);
    // Records a failed status; returns whether the status is OK.
    bool Record(ParserId id, const std::string& file, const formats::ParseStatus& status);
    void AddItems(ParserId id, uint64_t count);
    void Range(ParserId id, const std::string& key, double value);
    void Range(ParserId id, const std::string& key, const NumberRange& values);
    void Tally(ParserId id, const std::string& key, const std::string& value,
               uint64_t count = 1);

    const ParserStats& Of(ParserId id) const;

private:
    std::array<ParserStats, kParserCount> parsers;
    std::array<std::string, kParserCount> lastFiles;
};

const char* ParserName(ParserId id);

// Tally labels.
const char* YesNo(bool value);
std::string FormatNumber(double value);
