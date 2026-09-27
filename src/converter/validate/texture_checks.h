#pragma once

#include "converter/validate/glb_check.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace validate {

// Images and texture references of the glb (format.md 3.8, 10): embedded
// images are PNG or JPEG, uris resolve through the layers without leaving
// the content root, env and specular references name an image or a file,
// texture names fit 31 characters and texture hints agree per image.
void CheckTextures(const GlbCheck& glb);

enum class ImageFormat { kUnknown, kPng, kJpeg };

ImageFormat SniffImage(const uint8_t* bytes, size_t size);

// Width and height from a PNG header; false for anything else.
bool PngSize(const uint8_t* bytes, size_t size, uint32_t& width, uint32_t& height);

// RW texture names hold 31 characters.
constexpr size_t kMaxTextureName = 31;

}  // namespace validate
