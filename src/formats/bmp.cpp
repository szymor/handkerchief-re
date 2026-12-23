#include "formats/bmp.h"

namespace hdk {

Bitmap load_bmp(const std::filesystem::path& path)
{
    const Bytes data = read_file(path);
    Reader r(data.data(), data.size());
    if (r.u16() != 0x4d42) throw FormatError("not a BMP: " + path.string());
    r.seek(10);
    const uint32_t pixel_offset = r.u32();
    const uint32_t header = r.u32();
    Bitmap b;
    b.width = r.i32();
    b.height = r.i32();
    r.u16();
    b.bits = r.u16();
    const uint32_t compression = r.u32();
    if (header < 40 || compression != 0 || (b.bits != 4 && b.bits != 8) || b.width <= 0 || b.height <= 0 ||
        b.width > 8192 || b.height > 8192)
        throw FormatError("unsupported BMP: " + path.string());

    r.seek(14 + header);
    for (int i = 0; i < (1 << b.bits) && r.pos() + 4 <= pixel_offset; ++i) {
        Color c;
        c.b = r.u8();
        c.g = r.u8();
        c.r = r.u8();
        r.u8();
        b.palette.push_back(c);
    }

    const size_t stride = (size_t(b.width) * size_t(b.bits) + 31) / 32 * 4;
    if (pixel_offset > data.size() || (data.size() - pixel_offset) / stride < size_t(b.height))
        throw FormatError("truncated BMP: " + path.string());
    b.pixels.resize(size_t(b.width) * size_t(b.height));
    for (int y = 0; y < b.height; ++y) {
        const uint8_t* src = data.data() + pixel_offset + stride * size_t(b.height - 1 - y);
        uint8_t* dst = b.pixels.data() + size_t(b.width) * size_t(y);
        for (int x = 0; x < b.width; ++x)
            dst[x] = b.bits == 8 ? src[x] : uint8_t(x & 1 ? src[x / 2] & 15 : src[x / 2] >> 4);
    }
    return b;
}

}  // namespace hdk
