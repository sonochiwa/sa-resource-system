#include "autotest/txd_dump.h"

#include "game/game_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstddef>

namespace autotest {

Lines DictionaryBlock(const char* label, int32_t txdIndex) {
    game::RwTexDictionary* dictionary = game::TxdDictionary(txdIndex);
    if (!dictionary) {
        return {Format("%s %d: not loaded", label, txdIndex)};
    }
    Lines textures;
    const game::RwLLLink* end = &dictionary->texturesInDict.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        auto* texture = reinterpret_cast<game::RwTexture*>(
            reinterpret_cast<uint8_t*>(const_cast<game::RwLLLink*>(link)) -
            offsetof(game::RwTexture, inDictionary));
        game::RwRaster* raster = texture->raster;
        textures.push_back(Format("  texture %s %dx%d format=0x%02X levels=%d filter=0x%04X",
                                  texture->name, raster ? raster->width : 0,
                                  raster ? raster->height : 0, raster ? raster->format : 0,
                                  raster ? game::RwRasterGetNumLevels(raster) : 0,
                                  texture->filterAddressing & 0xFFFF));
    }
    std::sort(textures.begin(), textures.end());
    Lines lines = {Format("%s %d: %u textures", label, txdIndex,
                          static_cast<unsigned>(textures.size()))};
    lines.insert(lines.end(), textures.begin(), textures.end());
    return lines;
}

}  // namespace autotest
