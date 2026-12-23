// Uncompressed 4-bit and 8-bit BMP reader (all the original uses).
#pragma once
#include "formats/bytes.h"

namespace hdk {

struct Color {
    uint8_t r = 0, g = 0, b = 0;
};

struct Bitmap {
    int width = 0, height = 0, bits = 0;
    std::vector<uint8_t> pixels;  // one byte per pixel, top row first
    std::vector<Color> palette;
};

Bitmap load_bmp(const std::filesystem::path& path);

}  // namespace hdk
