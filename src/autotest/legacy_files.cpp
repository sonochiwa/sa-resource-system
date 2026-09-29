#include "autotest/legacy_files.h"

#include <cstddef>

namespace autotest {
namespace {

bool StartsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool EndsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

// A file directly inside the directory (no further separator) with the
// extension, e.g. models/gta3.img for "models/" and ".img".
bool DirectChild(std::string_view key, std::string_view directory, std::string_view extension) {
    if (!StartsWith(key, directory) || !EndsWith(key, extension)) {
        return false;
    }
    const std::string_view name = key.substr(directory.size());
    return name.size() > extension.size() && name.find('/') == std::string_view::npos;
}

// A file anywhere below the directory.
bool Below(std::string_view key, std::string_view directory) {
    return key.size() > directory.size() && StartsWith(key, directory);
}

}  // namespace

std::string GamePathKey(std::string_view relativePath) {
    std::string key;
    key.reserve(relativePath.size());
    for (const char c : relativePath) {
        const char folded = c == '\\' ? '/' : c;
        key += folded >= 'A' && folded <= 'Z' ? static_cast<char>(folded - 'A' + 'a') : folded;
    }
    size_t dot = 0;
    while ((dot = key.find("/./")) != std::string::npos) {
        key.erase(dot, 2);
    }
    while (StartsWith(key, "./") || StartsWith(key, "/")) {
        key.erase(0, key[0] == '/' ? 1 : 2);
    }
    return key;
}

bool IsLegacyFile(std::string_view relativePath) {
    const std::string key = GamePathKey(relativePath);
    // CPlayerSkin falls back to this image when the player has chosen no
    // skin; no release of the game ships it, and the game does without.
    if (key == "models/generic/player.bmp") {
        return false;
    }
    return DirectChild(key, "models/", ".img") || DirectChild(key, "anim/", ".img") ||
           key == "anim/ped.ifp" || key == "data/paths/carrec.img" ||
           key == "data/script/script.img" || DirectChild(key, "models/", ".txd") ||
           Below(key, "models/txd/") || Below(key, "models/generic/") ||
           Below(key, "models/grass/") || DirectChild(key, "models/coll/", ".col") ||
           (Below(key, "data/maps/") && (EndsWith(key, ".ide") || EndsWith(key, ".ipl"))) ||
           DirectChild(key, "data/", ".ide") || key == "data/carmods.dat";
}

}  // namespace autotest
