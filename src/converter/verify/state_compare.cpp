#include "converter/verify/state_compare.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>

namespace verify {

namespace {

constexpr double kTransformTolerance = 1e-4;
constexpr float kShapeTolerance = 1e-4f;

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
// same point or linear filter, whatever their mip mode (rwFILTERNEAREST 1,
// LINEAR 2, MIPNEAREST 3, MIPLINEAR 4, LINEARMIPNEAREST 5, LINEARMIPLINEAR 6).
bool SameWithoutMips(uint32_t a, uint32_t b) {
    const auto linear = [](uint32_t filter) {
        const uint32_t mode = filter & 0xFF;
        return mode == 2 || mode == 5 || mode == 6;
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

std::vector<std::string> ShapeKeys(const std::vector<ShapeState>& shapes) {
    std::vector<std::string> keys;
    for (const ShapeState& shape : shapes) {
        keys.push_back(PointKey(shape.centre) + " r" + Fixed(shape.radius) + " s" +
                       PointKey(shape.size) + " " + std::to_string(shape.surface) + "/" +
                       std::to_string(shape.piece) + "/" + std::to_string(shape.lighting) + "/" +
                       std::to_string(shape.light));
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

std::vector<std::string> FaceKeys(const std::vector<FaceState>& faces) {
    std::vector<std::string> keys;
    for (const FaceState& face : faces) {
        std::array<std::string, 3> corners = {PointKey(face.corners[0]), PointKey(face.corners[1]),
                                              PointKey(face.corners[2])};
        std::rotate(corners.begin(), std::min_element(corners.begin(), corners.end()),
                    corners.end());
        keys.push_back(corners[0] + ";" + corners[1] + ";" + corners[2] + " " +
                       std::to_string(face.surface) + "/" + std::to_string(face.lighting));
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

bool CloseArrays(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    for (size_t i = 0; i < 3; ++i) {
        if (std::fabs(a[i] - b[i]) > kShapeTolerance) {
            return false;
        }
    }
    return true;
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

void CompareCollision(const CollisionState& a, const CollisionState& b, CompareReport& report) {
    if (a.present != b.present) {
        report.differences.push_back("collision present only on one side");
        return;
    }
    if (!CloseArrays(a.boundsMin, b.boundsMin) || !CloseArrays(a.boundsMax, b.boundsMax) ||
        !CloseArrays(a.sphereCentre, b.sphereCentre) ||
        std::fabs(a.sphereRadius - b.sphereRadius) > kShapeTolerance) {
        report.differences.push_back("collision bounds differ");
    }
    const std::pair<const char*, bool> checks[] = {
        {"spheres", ShapeKeys(a.spheres) == ShapeKeys(b.spheres)},
        {"boxes", ShapeKeys(a.boxes) == ShapeKeys(b.boxes)},
        {"faces", FaceKeys(a.faces) == FaceKeys(b.faces)},
        {"shadow faces", FaceKeys(a.shadowFaces) == FaceKeys(b.shadowFaces)},
    };
    for (const auto& [what, same] : checks) {
        if (!same) {
            report.differences.push_back(std::string("collision ") + what + " differ");
        }
    }
    report.summary.push_back(
        "collision: spheres " + std::to_string(a.spheres.size()) + " -> " +
        std::to_string(b.spheres.size()) + ", boxes " + std::to_string(a.boxes.size()) + " -> " +
        std::to_string(b.boxes.size()) + ", faces " + std::to_string(a.faces.size()) + " -> " +
        std::to_string(b.faces.size()) + ", shadow faces " + std::to_string(a.shadowFaces.size()) +
        " -> " + std::to_string(b.shadowFaces.size()));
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
    ComparePaintjobs(reference, converted, report);
    CompareCollision(reference.collision, converted.collision, report);
    if (LightKeys(reference.lights) != LightKeys(converted.lights)) {
        report.differences.push_back("2dfx lights differ");
    }
    report.summary.push_back("2dfx lights: " + std::to_string(reference.lights.size()) + " -> " +
                             std::to_string(converted.lights.size()));
}

}
