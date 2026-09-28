#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace convert {

// A file a line of a level file names, and the logical path it gets.
struct LevelData {
    std::string vanillaPath;
    std::string logicalPath;
};

enum class DataArchive { Recordings, Scripts, Cutscenes };

// An IMG line of a level file whose archive the converters unpack.
struct DataImg {
    std::string vanillaPath;
    DataArchive kind = DataArchive::Recordings;
};

// data\gta.dat or data\default.dat rewritten for the virtual file system,
// with the files it names.
struct LevelPlan {
    std::string text;
    // Text IPL and ZON files (IPL lines), object type files (IDE lines) and
    // collision files loaded at once (COLFILE lines).
    std::vector<LevelData> ipls;
    std::vector<LevelData> ides;
    std::vector<LevelData> collisions;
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

// Maps MODELS\COLL\<file> to maps/coll/<file>, keeping the file name's case.
// Returns false for any other path.
bool MapCollisionPath(std::string_view vanillaPath, std::string& logicalPath);

// Keeps every line and its line ending, except that IPL, IDE and COLFILE
// paths become logical paths and the IMG lines of the archives the
// converters unpack (car recordings, streamed scripts, cutscene models) are
// dropped. Lines after EXIT stay unchanged because the game stops reading
// there. name is the level file's name for the notes.
void PlanLevelFile(std::string_view name, std::string_view text, LevelPlan& plan,
                   std::vector<std::string>& notes);

}
