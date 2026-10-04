#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

// carmods.dat as CVehicleModelInfo::LoadVehicleUpgrades (0x5B65A0) reads it.
namespace convert {

enum class CarModsSection { kLink, kMods, kWheel };

// A line the game acts on, with its 1-based line number in the file and its
// fields, split at spaces, tabs and commas.
struct CarModsLine {
    CarModsSection section = CarModsSection::kLink;
    size_t number = 0;
    std::vector<std::string> fields;
};

// The data lines of carmods.dat in file order, from the file's lines split at
// '\n'. The game reads the file in text mode with fgets into a 512-byte
// buffer, so a longer line goes on as the next one; CFileLoader::LoadLine
// (0x536F80) ends the line at a NUL, turns control characters and commas
// into spaces and skips leading blanks; an empty line or one starting with #
// is skipped. Outside a section a line starting with link, mods or wheel
// (case sensitive) opens that section and any other line is skipped; inside
// one, a line starting with end closes it and every other line is data, a
// single field included.
std::vector<CarModsLine> ReadCarModsLines(const std::vector<std::string>& fileLines);

// The upgrade list (CVehicleModelInfo::m_anUpgrades) each mods line leaves its
// vehicle, by lower-case model name: a line writes its parts and then
// hydralics and stereo from entry 0 on, so a later, shorter line keeps the
// earlier line's entries past its own. Entries past the 18 of the list are
// kept; the game writes them over the model info that follows.
std::map<std::string, std::vector<std::string>> VehicleUpgradeLists(
    const std::vector<CarModsLine>& lines);

// The upgrades list of a vehicle asset for such a list (format.md 7.4): its
// entries other than hydralics and stereo, which the loader appends to every
// vehicle that takes a part, or hydralics and stereo alone when it has no
// other. exact is false when the loader's list then differs from the game's,
// which happens only when a second mods line leaves hydralics or stereo
// inside the list or after its end.
std::vector<std::string> AssetUpgradeList(const std::vector<std::string>& gameList, bool& exact);

}
