// Bounds-checked little-endian reader. Any read past the end throws.
#pragma once
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace hdk {

struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

using Bytes = std::vector<uint8_t>;

Bytes read_file(const std::filesystem::path& path);

// Finds a path below `root`, ignoring letter case in every component.
// The original was installed from a case-insensitive file system.
std::filesystem::path find_nocase(const std::filesystem::path& root, const std::string& relative);

class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), size_(size) {}

    size_t pos() const { return pos_; }
    size_t left() const { return size_ - pos_; }
    uint8_t u8() { need(1); return p_[pos_++]; }
    uint16_t u16() { need(2); uint16_t v = uint16_t(p_[pos_] | p_[pos_ + 1] << 8); pos_ += 2; return v; }
    int16_t i16() { return int16_t(u16()); }
    uint32_t u32()
    {
        need(4);
        uint32_t v = uint32_t(p_[pos_]) | uint32_t(p_[pos_ + 1]) << 8 | uint32_t(p_[pos_ + 2]) << 16 |
                     uint32_t(p_[pos_ + 3]) << 24;
        pos_ += 4;
        return v;
    }
    int32_t i32() { return int32_t(u32()); }
    std::string str()
    {
        std::string s;
        while (uint8_t c = u8()) s += char(c);
        return s;
    }
    void seek(size_t pos)
    {
        if (pos > size_) throw FormatError("seek past end of data");
        pos_ = pos;
    }

private:
    void need(size_t n) const
    {
        if (size_ - pos_ < n) throw FormatError("unexpected end of data");
    }
    const uint8_t* p_;
    size_t size_;
    size_t pos_ = 0;
};

}  // namespace hdk
