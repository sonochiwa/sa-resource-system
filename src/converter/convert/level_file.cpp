#include "converter/convert/level_file.h"

#include "converter/ascii_text.h"

namespace convert {

namespace {

constexpr const char* kRecordingArchive = "data\\paths\\carrec.img";
constexpr const char* kScriptArchive = "data\\script\\script.img";
// Its models and cutscene files are the cutscene converter's.
constexpr const char* kCutsceneArchive = "models\\cutscene.img";
constexpr const char* kBlanks = " \t\r";

struct LevelLine {
    std::string text;
    std::string ending;
};

struct LineFields {
    std::string keyword;
    std::string path;
    size_t pathOffset = 0;
};

std::vector<LevelLine> SplitLines(std::string_view text) {
    std::vector<LevelLine> lines;
    size_t begin = 0;
    while (begin < text.size()) {
        LevelLine line;
        size_t end = text.find('\n', begin);
        if (end == std::string_view::npos) {
            line.text = std::string(text.substr(begin));
            begin = text.size();
        } else {
            const size_t next = end + 1;
            if (end > begin && text[end - 1] == '\r') {
                --end;
            }
            line.text = std::string(text.substr(begin, end - begin));
            line.ending = std::string(text.substr(end, next - end));
            begin = next;
        }
        lines.push_back(line);
    }
    return lines;
}

// The game takes the first word of a line as its type and the rest as the
// path (CFileLoader::LoadLevel). Returns false for blank and comment lines.
bool ParseLine(const std::string& text, LineFields& fields) {
    const size_t begin = text.find_first_not_of(kBlanks);
    if (begin == std::string::npos || text[begin] == '#') {
        return false;
    }
    const size_t wordEnd = text.find_first_of(kBlanks, begin);
    fields.keyword = text.substr(begin, wordEnd == std::string::npos ? std::string::npos
                                                                      : wordEnd - begin);
    fields.path.clear();
    const size_t pathBegin =
        wordEnd == std::string::npos ? std::string::npos : text.find_first_not_of(kBlanks, wordEnd);
    if (pathBegin != std::string::npos) {
        const size_t pathEnd = text.find_last_not_of(kBlanks) + 1;
        fields.path = text.substr(pathBegin, pathEnd - pathBegin);
        fields.pathOffset = pathBegin;
    }
    return true;
}

std::vector<std::string> SplitVanillaPath(std::string_view path) {
    std::vector<std::string> parts(1);
    for (char c : path) {
        if (c == '\\' || c == '/') {
            parts.emplace_back();
        } else {
            parts.back().push_back(c);
        }
    }
    return parts;
}

bool IsLogicalCharacter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.';
}

using PathMapper = bool (*)(std::string_view, std::string&);

std::string RewritePathLine(std::string_view name, const std::string& text,
                            const LineFields& fields, PathMapper map,
                            std::vector<LevelData>& files, LevelPlan& plan,
                            std::vector<std::string>& notes) {
    std::string logical;
    if (!map(fields.path, logical)) {
        notes.push_back(std::string(name) + " " + fields.keyword + " " + fields.path +
                        " has no logical path; the line is kept");
        return text;
    }
    files.push_back({fields.path, logical});
    ++plan.rewrittenLines;
    return text.substr(0, fields.pathOffset) + logical +
           text.substr(fields.pathOffset + fields.path.size());
}

// COLFILE <slot> <path>: the path starts after the slot number.
bool SplitColFile(LineFields& fields) {
    const size_t blank = fields.path.find_first_of(kBlanks);
    const size_t path = blank == std::string::npos ? std::string::npos
                                                   : fields.path.find_first_not_of(kBlanks, blank);
    if (path == std::string::npos) {
        return false;
    }
    fields.pathOffset += path;
    fields.path.erase(0, path);
    return true;
}

// Returns true when the line names an archive the converters unpack.
bool TakeDataArchive(const LineFields& fields, LevelPlan& plan) {
    const std::string lower = ToLowerAscii(fields.path);
    if (lower == kRecordingArchive) {
        plan.archives.push_back({fields.path, DataArchive::Recordings});
    } else if (lower == kScriptArchive) {
        plan.archives.push_back({fields.path, DataArchive::Scripts});
    } else if (lower == kCutsceneArchive) {
        plan.archives.push_back({fields.path, DataArchive::Cutscenes});
    } else {
        return false;
    }
    ++plan.droppedLines;
    return true;
}

}

bool IsLogicalPath(std::string_view path) {
    size_t begin = 0;
    while (true) {
        size_t end = path.find('/', begin);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        const std::string_view segment = path.substr(begin, end - begin);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        for (char c : segment) {
            if (!IsLogicalCharacter(c)) {
                return false;
            }
        }
        if (end == path.size()) {
            return true;
        }
        begin = end + 1;
    }
}

bool MapIplPath(std::string_view vanillaPath, std::string& logicalPath) {
    const std::vector<std::string> parts = SplitVanillaPath(vanillaPath);
    if (parts.size() < 2 || ToLowerAscii(parts[0]) != "data") {
        return false;
    }
    std::string result = "maps/";
    if (parts.size() > 2) {
        if (ToLowerAscii(parts[1]) != "maps") {
            return false;
        }
        for (size_t i = 2; i + 1 < parts.size(); ++i) {
            result += ToLowerAscii(parts[i]) + "/";
        }
    }
    result += parts.back();
    if (!IsLogicalPath(result)) {
        return false;
    }
    logicalPath = result;
    return true;
}

bool MapCollisionPath(std::string_view vanillaPath, std::string& logicalPath) {
    const std::vector<std::string> parts = SplitVanillaPath(vanillaPath);
    if (parts.size() != 3 || ToLowerAscii(parts[0]) != "models" ||
        ToLowerAscii(parts[1]) != "coll") {
        return false;
    }
    const std::string result = "maps/coll/" + parts[2];
    if (!IsLogicalPath(result)) {
        return false;
    }
    logicalPath = result;
    return true;
}

void PlanLevelFile(std::string_view name, std::string_view text, LevelPlan& plan,
                   std::vector<std::string>& notes) {
    bool exited = false;
    for (const LevelLine& line : SplitLines(text)) {
        ++plan.lineCount;
        std::string output = line.text;
        LineFields fields;
        if (!exited && ParseLine(line.text, fields)) {
            if (fields.keyword == "EXIT") {
                exited = true;
            } else if (fields.keyword == "IPL" && !fields.path.empty()) {
                output = RewritePathLine(name, line.text, fields, &MapIplPath, plan.ipls, plan,
                                         notes);
            } else if (fields.keyword == "IDE" && !fields.path.empty()) {
                output = RewritePathLine(name, line.text, fields, &MapIplPath, plan.ides, plan,
                                         notes);
            } else if (fields.keyword == "COLFILE" && SplitColFile(fields)) {
                output = RewritePathLine(name, line.text, fields, &MapCollisionPath,
                                         plan.collisions, plan, notes);
            } else if (fields.keyword == "IMG" && TakeDataArchive(fields, plan)) {
                continue;
            } else if (fields.keyword == "IMG" || fields.keyword == "TEXDICTION" ||
                       fields.keyword == "MODELFILE" || fields.keyword == "HIERFILE") {
                notes.push_back(std::string(name) + ": " + fields.keyword + " " + fields.path +
                                " is not converted; the line is kept");
            }
        }
        plan.text += output;
        plan.text += line.ending;
    }
}

}
