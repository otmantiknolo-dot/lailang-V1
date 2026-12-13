#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

namespace lailang {

inline constexpr char LAIC_MAGIC[8] = {'L', 'A', 'I', 'C', '8', '\x00', '\x01', '\x00'};

inline uint64_t laic_fnv1a(const std::string& data) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : data) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

inline uint8_t laic_keystream(size_t idx, uint64_t seed) {
    static const uint8_t kSecret[32] = {
        0x7A, 0x91, 0x3C, 0xE4, 0x5B, 0x28, 0xD0, 0x4F,
        0x19, 0x8E, 0x62, 0xA7, 0xC3, 0x05, 0xB8, 0x6D,
        0x41, 0xF2, 0x99, 0x1E, 0x77, 0x54, 0xE8, 0x2B,
        0x36, 0xC9, 0x80, 0x14, 0xAF, 0x5D, 0x93, 0x0C
    };
    uint64_t mix = seed ^ (static_cast<uint64_t>(idx) * 0x9E3779B97F4A7C15ULL);
    mix ^= (mix >> 30);
    mix *= 0xBF58476D1CE4E5B9ULL;
    mix ^= (mix >> 27);
    return static_cast<uint8_t>((mix & 0xFF) ^ kSecret[idx & 31]);
}

inline bool laic_is_packed(const std::string& raw) {
    if (raw.size() < 16) return false;
    for (int i = 0; i < 8; ++i) {
        if (raw[i] != LAIC_MAGIC[i]) return false;
    }
    return true;
}

inline std::string laic_encode(const std::string& source) {
    uint64_t checksum = laic_fnv1a(source);
    std::string out;
    out.reserve(16 + source.size());
    out.append(LAIC_MAGIC, 8);
    for (int b = 0; b < 8; ++b) {
        out.push_back(static_cast<char>((checksum >> (b * 8)) & 0xFF));
    }
    for (size_t i = 0; i < source.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(source[i]);
        unsigned char enc = c ^ laic_keystream(i, checksum);
        out.push_back(static_cast<char>(enc));
    }
    return out;
}

inline std::string laic_decode(const std::string& raw) {
    if (!laic_is_packed(raw)) {
        throw std::runtime_error("Milaf .laic machi s7i7 (header naqes)");
    }
    uint64_t checksum = 0;
    for (int b = 0; b < 8; ++b) {
        checksum |= (static_cast<uint64_t>(static_cast<unsigned char>(raw[8 + b])) << (b * 8));
    }
    std::string plain;
    plain.resize(raw.size() - 16);
    for (size_t i = 0; i < plain.size(); ++i) {
        unsigned char enc = static_cast<unsigned char>(raw[16 + i]);
        plain[i] = static_cast<char>(enc ^ laic_keystream(i, checksum));
    }
    if (laic_fnv1a(plain) != checksum) {
        throw std::runtime_error("Milaf .laic m-baddel ola khasser (checksum error)");
    }
    return plain;
}

}  // namespace lailang
