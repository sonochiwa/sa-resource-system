#include "converter/verify/state_compare.h"

#include "converter/ascii_text.h"
#include "game/texture_types.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>

namespace verify {

namespace {

constexpr double kTransformTolerance = 1e-4;

std::string Fixed(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4f", static_cast<double>(value));
    // "-0.0000" and "0.0000" are the same position.
    return std::string(text) == "-0.0000" ? "0.0000" : text;
}

std::string PointKey(const std::array<float, 3>& point) {
    return Fixed(point[0]) + "," + Fixed(point[1]) + "," + Fixed(point[2]);
}

void CompareFrames(const ModelState& reference, const ModelState& converted,
                   CompareReport& report) {
    // Frames of one name (vanilla duplicates) pair up in frame order.
    std::map<std::string, std::deque<const FrameState*>> byName;
    for (const FrameState& frame : converted.frames) {
        byName[ToLowerAscii(frame.name)].push_back(&frame);
    }
    size_t matched = 0;
    for (const FrameState& frame : reference.frames) {
        const auto found = byName.find(ToLowerAscii(frame.name));
        if (found == byName.end()) {
            report.differences.push_back("frame " + frame.name + " missing from the glb");
            continue;
        }
        const FrameState& other = *found->second.front();
        found->second.pop_front();
        if (found->second.empty()) {
            byName.erase(found);
        }
        ++matched;
        if (!SameName(frame.parent, other.parent)) {
            report.differences.push_back("frame " + frame.name + ": parent " + frame.parent +
                                         " in the DFF, " + other.parent + " in the glb");
        }
        const double drift = convert::MaxDifference(frame.local, other.local);
        if (drift > kTransformTolerance) {
            report.differences.push_back("frame " + frame.name + ": transform differs by " +
                                         std::to_string(drift));
        }
        if ((frame.geometry >= 0) != (other.geometry >= 0) ||
            frame.moreGeometries.size() != other.moreGeometries.size()) {
            report.differences.push_back("frame " + frame.name +
                                         ": the number of atomics differs");
        } else if (frame.geometry >= 0) {
            CompareGeometry(frame.name, reference.geometries[static_cast<size_t>(frame.geometry)],
                            converted.geometries[static_cast<size_t>(other.geometry)], report);
            for (size_t a = 0; a < frame.moreGeometries.size(); ++a) {
                CompareGeometry(
                    frame.name + " atomic " + std::to_string(a + 2),
                    reference.geometries[static_cast<size_t>(frame.moreGeometries[a])],
                    converted.geometries[static_cast<size_t>(other.moreGeometries[a])], report);
            }
        }
    }
    for (const auto& [name, frames] : byName) {
        for (const FrameState* frame : frames) {
            report.differences.push_back("frame " + frame->name + " only in the glb");
        }
    }
    report.summary.push_back("frames: " + std::to_string(reference.frames.size()) + " -> " +
                             std::to_string(converted.frames.size()) + ", " +
                             std::to_string(matched) + " matched by name");
}

bool SamePixels(const TextureState& a, const TextureState& b) {
    if (a.width != b.width || a.height != b.height || a.rgba.size() != b.rgba.size()) {
        return false;
    }
    for (size_t i = 0; i < a.rgba.size(); ++i) {
        // A texture without alpha keeps only its colour channels.
        if ((i % 4 != 3 || a.alpha) && a.rgba[i] != b.rgba[i]) {
            return false;
        }
    }
    return true;
}

// Filter words that sample the top level alike: the same addressing and the
// same point or linear minification and magnification, whatever their mip
// mode (game::kFilterSamplings).
bool SameWithoutMips(uint32_t a, uint32_t b) {
    const auto linear = [](uint32_t filter) {
        bool found = false;
        for (const game::FilterSampling& mode : game::kFilterSamplings) {
            found = found || (mode.mode == (filter & 0xFF) && !mode.point);
        }
        return found;
    };
    return (a & ~0xFFu) == (b & ~0xFFu) && linear(a) == linear(b);
}

// The runtime state the loader must reproduce for a texture of the model's
// own dictionaries: filter and addressing, raster format and mip levels.
void CompareRaster(const std::string& what, const TextureState& texture,
                   const TextureState& other, CompareReport& report) {
    if (texture.filterAddressing != other.filterAddressing && texture.levels == 1 &&
        other.levels == 1 && SameWithoutMips(texture.filterAddressing, other.filterAddressing)) {
        report.explained.push_back(what + ": filter " + FormatHex(texture.filterAddressing, 4) +
                                   " in the TXD, " + FormatHex(other.filterAddressing, 4) +
                                   " from the glb; one mip level, so the mip mode has no effect");
    } else if (texture.filterAddressing != other.filterAddressing) {
        report.differences.push_back(what + ": filter and addressing " +
                                     FormatHex(texture.filterAddressing, 4) + " in the TXD, " +
                                     FormatHex(other.filterAddressing, 4) + " from the glb");
    }
    const uint32_t format = texture.rasterFormat >> 8 & 0xFF;
    const uint32_t otherFormat = other.rasterFormat >> 8 & 0xFF;
    if (format != otherFormat || texture.levels != other.levels) {
        report.differences.push_back(what + ": raster format " + FormatHex(format, 2) + " with " +
                                     std::to_string(texture.levels) + " levels in the TXD, " +
                                     FormatHex(otherFormat, 2) + " with " +
                                     std::to_string(other.levels) + " from the glb");
    }
    // The loader must take a vanilla DXT raster from the content's DDS as it
    // is; compressing the PNG again would change the texels.
    if (!texture.blocks.empty() && other.blocks.empty()) {
        report.differences.push_back(what + ": no DDS stands for the PNG; the loader would "
                                            "compress it again");
    } else if (texture.blocks != other.blocks) {
        report.differences.push_back(what + ": DXT blocks differ from the TXD");
    }
}

void CompareTextures(const std::vector<TextureState>& reference,
                     const std::vector<TextureState>& converted, const char* kind,
                     CompareReport& report) {
    std::map<std::string, const TextureState*> byName;
    for (const TextureState& texture : converted) {
        byName[ToLowerAscii(texture.name)] = &texture;
    }
    const std::string what = kind;
    for (const TextureState& texture : reference) {
        const auto found = byName.find(ToLowerAscii(texture.name));
        if (found == byName.end()) {
            report.differences.push_back(what + " " + texture.name + " missing from the glb");
            continue;
        }
        const TextureState& other = *found->second;
        byName.erase(found);
        if (texture.own != other.own) {
            report.differences.push_back(what + " " + texture.name +
                                         ": vehicle.txd on one side only");
        } else if (texture.own) {
            CompareRaster(what + " " + texture.name, texture, other, report);
        }
        if (texture.alpha != other.alpha) {
            report.differences.push_back(what + " " + texture.name + ": alpha channel differs");
        }
        if (!SamePixels(texture, other)) {
            report.differences.push_back(what + " " + texture.name + ": pixels differ");
        }
    }
    for (const auto& [name, texture] : byName) {
        report.differences.push_back(what + " " + texture->name + " only in the glb");
    }
    report.summary.push_back(what + "s: " + std::to_string(reference.size()) + " -> " +
                             std::to_string(converted.size()) +
                             ", names, filters, rasters, alpha and pixels");
}

// The loose textures join the dictionary after the glb's images in the
// loader's order (format.md 13.3); the game takes a dictionary's first texture
// where a ped's holds none named after it.
void CompareLooseOrder(const std::vector<TextureState>& reference,
                       const std::vector<TextureState>& converted, CompareReport& report) {
    std::vector<std::string> left;
    std::vector<std::string> right;
    for (const TextureState& texture : reference) {
        left.push_back(ToLowerAscii(texture.name));
    }
    for (const TextureState& texture : converted) {
        right.push_back(ToLowerAscii(texture.name));
    }
    if (left != right && left.size() == right.size()) {
        std::string text;
        for (size_t i = 0; i < left.size(); ++i) {
            text += (i ? ", " : "") + left[i] + " / " + right[i];
        }
        report.differences.push_back("loose texture order (DFF / loader): " + text);
    }
}

void ComparePaintjobs(const ModelState& reference, const ModelState& converted,
                      CompareReport& report) {
    if (reference.paintjobs.size() != converted.paintjobs.size()) {
        report.differences.push_back("paintjobs: " + std::to_string(reference.paintjobs.size()) +
                                     " TXDs, " + std::to_string(converted.paintjobs.size()) +
                                     " variants");
    }
    for (size_t i = 0; i < reference.paintjobs.size() && i < converted.paintjobs.size(); ++i) {
        const TextureState& a = reference.paintjobs[i];
        const TextureState& b = converted.paintjobs[i];
        if (!SameName(a.name, b.name) || a.alpha != b.alpha || !SamePixels(a, b)) {
            report.differences.push_back("paintjob " + std::to_string(i + 1) + ": texture " +
                                         a.name + " differs from variant texture " + b.name);
        }
        CompareRaster("paintjob " + std::to_string(i + 1), a, b, report);
    }
    report.summary.push_back("paintjobs: " + std::to_string(reference.paintjobs.size()) + " -> " +
                             std::to_string(converted.paintjobs.size()));
}

std::vector<std::string> LightKeys(const std::vector<LightState>& lights) {
    std::vector<std::string> keys;
    for (const LightState& light : lights) {
        std::string key = PointKey(light.position) + " " + light.coronaTexture + " " +
                          light.shadowTexture;
        for (uint8_t channel : light.colour) {
            key += " " + std::to_string(channel);
        }
        for (float distance : light.distances) {
            key += " " + Fixed(distance);
        }
        for (int value : {light.shadowIntensity, light.shadowZDistance, light.flash,
                          static_cast<int>(light.reflection), light.flare, light.flags,
                          static_cast<int>(light.hasDirection), light.direction[0],
                          light.direction[1], light.direction[2]}) {
            key += " " + std::to_string(value);
        }
        keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

}

void CompareStates(const ModelState& reference, const ModelState& converted,
                   CompareReport& report) {
    CompareFrames(reference, converted, report);
    CompareTextures(reference.textures, converted.textures, "texture", report);
    CompareTextures(reference.looseTextures, converted.looseTextures, "loose texture", report);
    CompareLooseOrder(reference.looseTextures, converted.looseTextures, report);
    ComparePaintjobs(reference, converted, report);
    CompareCollisionImages(reference.collision, converted.collision, report.differences,
                           report.explained,
                           report.summary);
    if (LightKeys(reference.lights) != LightKeys(converted.lights)) {
        report.differences.push_back("2dfx lights differ");
    }
    report.summary.push_back("2dfx lights: " + std::to_string(reference.lights.size()) + " -> " +
                             std::to_string(converted.lights.size()));
}

}
