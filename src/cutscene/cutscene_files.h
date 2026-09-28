#pragma once

#include <string>

// The files of a cutscene from the virtual file system: CCutsceneMgr reads
// "<name>.CUT" (definition), "<name>.IFP" (animations) and "<name>.DAT"
// (camera paths) from anim\cuts.img through its own directory and file
// handles. The calls that read that directory, find the files and open and
// close anim\cuts.img are redirected: the definition and camera path come
// from cutscene/<name>/<name>.cut and .dat, the animations from the library
// anims/<name> written as the package the game's loader reads. With any
// cutscene in the content the game never opens anim\cuts.img: a file the
// content lacks is logged as an error and the cutscene runs without it. A
// cutscene that exists only as content plays like any other.
namespace cutscene {

// Redirects the calls; all or none. Live at once: the cutscene manager runs
// only in game.
bool CreateCutsceneFileHooks();

// Where each file of the last cutscene came from: "content", "cuts.img" or
// "none", for the autotest.
struct FileSources {
    std::string cut = "none";
    std::string ifp = "none";
    std::string dat = "none";
};
FileSources LastFileSources();

}  // namespace cutscene
