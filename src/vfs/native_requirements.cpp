#include "vfs/native_requirements.h"

#include "vfs/file_index.h"

namespace vfs {

const std::vector<std::string>& RequiredNativeFiles() {
    static const std::vector<std::string> paths = {
        "maps/default.dat", "maps/gta.dat", "data/effects.fxp",
        "text/american.gxt", "text/french.gxt", "text/german.gxt",
        "text/italian.gxt", "text/spanish.gxt",
        "data/animgrp.dat", "data/ar_stats.dat", "data/carcols.dat", "data/cargrp.dat",
        "data/clothes.dat", "data/fonts.dat", "data/furnitur.dat", "data/gridref.dat",
        "data/handling.cfg", "data/melee.dat", "data/object.dat", "data/ped.dat",
        "data/pedgrp.dat", "data/pedstats.dat", "data/plants.dat", "data/popcycle.dat",
        "data/procobj.dat", "data/shopping.dat", "data/statdisp.dat", "data/surface.dat",
        "data/surfaud.dat", "data/surfinfo.dat", "data/timecyc.dat", "data/water.dat",
        "data/weapon.dat", "data/script/main.scm", "data/paths/roadblox.dat",
        "data/paths/tracks.dat", "data/paths/tracks2.dat", "data/paths/tracks3.dat",
        "data/paths/tracks4.dat", "data/decision/pedevent.txt",
        "data/decision/allowed/cop.ped", "data/decision/allowed/fireman.ped",
        "data/decision/allowed/gangmbr.ped", "data/decision/allowed/indoors.ped",
        "data/decision/allowed/m_empty.ped", "data/decision/allowed/m_norm.ped",
        "data/decision/allowed/m_plyr.ped", "data/decision/allowed/mission.grp",
        "data/decision/allowed/r_norm.ped", "data/decision/allowed/r_tough.ped",
        "data/decision/allowed/r_weak.ped", "data/decision/allowed/random.grp",
        "data/decision/allowed/random.ped", "data/decision/allowed/random2.grp"
    };
    return paths;
}

std::vector<std::string> MissingNativeFiles(const FileIndex& files) {
    std::vector<std::string> missing;
    for (const std::string& path : RequiredNativeFiles()) {
        const FileEntry* file = files.Find(path);
        if (!file || file->size == 0) {
            missing.push_back(path);
        }
    }
    return missing;
}

}  // namespace vfs
