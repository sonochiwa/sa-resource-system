#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace convert {

// A text IPL or ZON file named by an IPL line of data\gta.dat.
struct TextIpl {
    std::string vanillaPath;
    std::string logicalPath;
};

enum class DataArchive { Recordings, Scripts };

// An IMG line of data\gta.dat whose archive the converter unpacks.
struct DataImg {
    std::string vanillaPath;
    DataArchive kind = DataArchive::Recordings;
};

// data\gta.dat rewritten for the virtual file system, with the files it names.
struct LevelPlan {
    std::string text;
    std::vector<TextIpl> ipls;
    std::vector<DataImg> archives;
    size_t lineCount = 0;
    size_t rewrittenLines = 0;
    size_t droppedLines = 0;
};

// A logical path is relative, separated by '/', and uses only A-Z, a-z, 0-9,
// '_', '-' and '.', with no empty, "." or ".." segment.
bool IsLogicalPath(std::string_view path);

// Maps DATA\MAPS\<dirs>\<file> to maps/<dirs in lower case>/<file> and
// DATA\<file> to maps/<file>, keeping the file name's case. Returns false for
// any other path.
bool MapIplPath(std::string_view vanillaPath, std::string& logicalPath);

// Keeps every line and its line ending, except that IPL paths become logical
// paths and the IMG lines of the unpacked archives are dropped. Lines after
// EXIT stay unchanged because the game stops reading there.
void PlanLevelFile(std::string_view text, LevelPlan& plan, std::vector<std::string>& notes);

}
