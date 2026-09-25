#include "converter/report_parsers.h"

#include "converter/markdown_text.h"

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace {

constexpr size_t kTopValues = 20;
constexpr size_t kFailureExamples = 3;

ParserId IdAt(size_t index) {
    return static_cast<ParserId>(index);
}

std::string JoinTopValues(const std::map<std::string, uint64_t>& values) {
    std::vector<std::pair<std::string, uint64_t>> sorted(values.begin(), values.end());
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string text;
    for (size_t i = 0; i < sorted.size() && i < kTopValues; ++i) {
        text += (i == 0 ? "" : ", ") + Code(sorted[i].first) + " " + FormatCount(sorted[i].second);
    }
    if (sorted.size() > kTopValues) {
        text += ", and " + FormatCount(sorted.size() - kTopValues) + " more values";
    }
    return text;
}

void AppendSummaryTable(std::string& out, const FormatStats& stats) {
    AppendTableHeader(out, {{"Parser"},
                            {"Files", Align::Right},
                            {"Inputs", Align::Right},
                            {"Items", Align::Right},
                            {"Failures", Align::Right},
                            {"Leftover", Align::Right},
                            {"Truncated", Align::Right},
                            {"Invalid", Align::Right}});
    for (size_t i = 0; i < kParserCount; ++i) {
        const ParserStats& parser = stats.Of(IdAt(i));
        AppendTableRow(out, {ParserName(IdAt(i)), FormatCount(parser.files),
                             FormatCount(parser.inputs), FormatCount(parser.items),
                             FormatCount(parser.failures.size()), FormatCount(parser.leftover),
                             FormatCount(parser.truncated), FormatCount(parser.invalid)});
    }
    out += "\n";
}

void AppendFailures(std::string& out, const FormatStats& stats) {
    out += "### Parser failures\n\n";
    if (CountParserFailures(stats) == 0) {
        out += "None.\n\n";
        return;
    }
    AppendTableHeader(out, {{"Parser"}, {"Reason"}, {"Count", Align::Right}, {"Files"}});
    for (size_t i = 0; i < kParserCount; ++i) {
        std::map<std::string, std::vector<std::string>> byReason;
        for (const ParserFailure& failure : stats.Of(IdAt(i)).failures) {
            byReason[failure.reason].push_back(failure.file);
        }
        for (const auto& [reason, files] : byReason) {
            std::string examples;
            for (size_t j = 0; j < files.size() && j < kFailureExamples; ++j) {
                examples += (j == 0 ? "" : ", ") + files[j];
            }
            AppendTableRow(out, {ParserName(IdAt(i)), reason, FormatCount(files.size()), examples});
        }
    }
    out += "\n";
}

void AppendParserDetail(std::string& out, ParserId id, const ParserStats& parser) {
    if (parser.ranges.empty() && parser.tallies.empty()) {
        return;
    }
    out += "### " + std::string(ParserName(id)) + "\n\n";
    if (!parser.ranges.empty()) {
        AppendTableHeader(out, {{"Value"},
                                {"Samples", Align::Right},
                                {"Min", Align::Right},
                                {"Max", Align::Right},
                                {"Non-finite", Align::Right}});
        for (const auto& [key, range] : parser.ranges) {
            AppendTableRow(out, {key, FormatCount(range.count), FormatNumber(range.min),
                                 FormatNumber(range.max), FormatCount(range.nonFinite)});
        }
        out += "\n";
    }
    for (const auto& [key, values] : parser.tallies) {
        out += "- " + key + ": " + JoinTopValues(values) + ".\n";
    }
    out += "\n";
}

void WriteParserJson(JsonWriter& json, ParserId id, const ParserStats& parser) {
    json.BeginObject();
    json.StringField("name", ParserName(id));
    json.UIntField("files", parser.files);
    json.UIntField("inputs", parser.inputs);
    json.UIntField("items", parser.items);
    json.UIntField("leftover", parser.leftover);
    json.UIntField("truncated", parser.truncated);
    json.UIntField("invalid", parser.invalid);
    json.BeginArrayField("failures");
    for (const ParserFailure& failure : parser.failures) {
        json.BeginObject();
        json.StringField("file", failure.file);
        json.StringField("reason", failure.reason);
        json.EndObject();
    }
    json.EndArray();
    json.BeginObjectField("ranges");
    for (const auto& [key, range] : parser.ranges) {
        json.BeginObjectField(key);
        json.UIntField("samples", range.count);
        json.DoubleField("min", range.min);
        json.DoubleField("max", range.max);
        json.UIntField("nonFinite", range.nonFinite);
        json.EndObject();
    }
    json.EndObject();
    json.BeginObjectField("tallies");
    for (const auto& [key, values] : parser.tallies) {
        json.BeginObjectField(key);
        for (const auto& [value, count] : values) {
            json.UIntField(value, count);
        }
        json.EndObject();
    }
    json.EndObject();
    json.EndObject();
}

}

void AppendParserSections(std::string& out, const FormatStats& stats) {
    out += "## GTA data parsers\n\n";
    out += "The tool's own parsers for the data librw skips, run over every file. Inputs are "
           "the chunks or files handed to a parser; items are the records it produced. A "
           "parser must consume its input exactly: leftover bytes and missing bytes both "
           "count as failures.\n\n";
    AppendSummaryTable(out, stats);
    AppendFailures(out, stats);
    for (size_t i = 0; i < kParserCount; ++i) {
        AppendParserDetail(out, IdAt(i), stats.Of(IdAt(i)));
    }
}

void WriteParsersJson(JsonWriter& json, const FormatStats& stats) {
    json.BeginArrayField("parsers");
    for (size_t i = 0; i < kParserCount; ++i) {
        WriteParserJson(json, IdAt(i), stats.Of(IdAt(i)));
    }
    json.EndArray();
}

uint64_t CountParserFailures(const FormatStats& stats) {
    uint64_t failures = 0;
    for (size_t i = 0; i < kParserCount; ++i) {
        failures += stats.Of(IdAt(i)).failures.size();
    }
    return failures;
}
