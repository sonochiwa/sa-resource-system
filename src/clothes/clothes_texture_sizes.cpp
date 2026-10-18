#include "clothes/clothes_texture_sizes.h"

#include "texture/image.h"

#include <cstring>

namespace clothes {
namespace {

int BodyFamily(const std::string& name) {
    constexpr const char* kNames[][3] = {{"torso", "torso_fat", "torso_ripped"},
                                        {"legs", "legs_fat", "legs_ripped"}};
    for (int family = 0; family < 2; ++family) {
        for (const char* variant : kNames[family]) {
            if (_stricmp(name.c_str(), variant) == 0) {
                return family;
            }
        }
    }
    return -1;
}

}  // namespace

bool CheckTextureSizes(const std::vector<TextureFile>& files, std::string& error) {
    int width[2] = {};
    int height[2] = {};
    for (const TextureFile& file : files) {
        int imageWidth = 0;
        int imageHeight = 0;
        if (!texture::PeekSize(file.png.data(), file.png.size(), imageWidth, imageHeight)) {
            error = file.name + ": the image dimensions cannot be read";
            return false;
        }
        const int family = BodyFamily(file.name);
        if (family < 0) {
            continue;
        }
        if (width[family] &&
            (imageWidth != width[family] || imageHeight != height[family])) {
            error = file.name + ": body texture variants must have matching dimensions";
            return false;
        }
        width[family] = imageWidth;
        height[family] = imageHeight;
    }
    return true;
}

}  // namespace clothes
