#pragma once

#include "converter/validate/glb_check.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace validate {

// Images and texture references of the glb (format.md 5.8, 13): embedded
// images are PNG or JPEG, uris resolve through the layers without leaving
// the content root, env and specular references name an image or a file,
// texture names fit game::kMaxTextureName and are unique, and texture hints
// agree per image.
void CheckTextures(const GlbCheck& glb);

enum class ImageFormat { kUnknown, kPng, kJpeg };

ImageFormat SniffImage(const uint8_t* bytes, size_t size);

// Width and height from a PNG header; false for anything else.
bool PngSize(const uint8_t* bytes, size_t size, uint32_t& width, uint32_t& height);

// A note for a PNG of 16-bit samples, of which the loader keeps the high
// byte (format.md 13.1).
void NotePngDepth(Report& report, const std::string& subject, const std::vector<uint8_t>& png);

}  // namespace validate
