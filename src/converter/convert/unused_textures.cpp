#include "converter/convert/unused_textures.h"

namespace convert {

bool EmbedUnusedTextures(TextureBinder& binder,
                         const std::vector<const TextureImage*>& textures, std::string& error) {
    for (const TextureImage* texture : textures) {
        if (!binder.EmbedUnused(*texture, error)) {
            return false;
        }
    }
    return true;
}


}
