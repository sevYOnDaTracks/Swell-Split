// Minimal WAV reader / float32 writer for the command-line tool.
// Reads PCM 16/24/32-bit and IEEE float 32/64-bit, including WAVE_FORMAT_EXTENSIBLE.
#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace swell {

struct WavData {
    int sampleRate = 0;
    int channels = 0;
    std::vector<std::vector<float>> samples;  ///< [channel][frame]
};

inline WavData readWav(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path.string());
    auto read = [&](void* p, std::size_t n) { f.read(static_cast<char*>(p), static_cast<std::streamsize>(n)); return static_cast<std::size_t>(f.gcount()) == n; };
    char id[4];
    uint32_t size = 0;
    if (!read(id, 4) || std::memcmp(id, "RIFF", 4) != 0 || !read(&size, 4) || !read(id, 4) || std::memcmp(id, "WAVE", 4) != 0)
        throw std::runtime_error(path.string() + " is not a RIFF/WAVE file");
    uint16_t format = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t rate = 0;
    std::vector<char> data;
    bool haveFormat = false, haveData = false;
    while (read(id, 4) && read(&size, 4)) {
        if (std::memcmp(id, "fmt ", 4) == 0) {
            std::vector<char> fmt(size);
            if (size < 16 || !read(fmt.data(), size)) throw std::runtime_error("bad fmt chunk");
            std::memcpy(&format, fmt.data(), 2);
            std::memcpy(&channels, fmt.data() + 2, 2);
            std::memcpy(&rate, fmt.data() + 4, 4);
            std::memcpy(&blockAlign, fmt.data() + 12, 2);
            std::memcpy(&bits, fmt.data() + 14, 2);
            if (format == 0xFFFE && size >= 26) std::memcpy(&format, fmt.data() + 24, 2);  // sub-format
            haveFormat = true;
        } else if (std::memcmp(id, "data", 4) == 0) {
            data.resize(size);
            f.read(data.data(), static_cast<std::streamsize>(size));
            data.resize(static_cast<std::size_t>(f.gcount()));
            haveData = true;
            break;
        } else {
            f.seekg(size, std::ios::cur);
        }
        if (size & 1) f.seekg(1, std::ios::cur);
    }
    if (!haveFormat || !haveData || channels == 0) throw std::runtime_error(path.string() + ": missing fmt or data chunk");
    const std::size_t bytes = bits / 8;
    if (!((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && (bits == 32 || bits == 64))))
        throw std::runtime_error(path.string() + ": unsupported sample format");
    WavData out;
    out.sampleRate = static_cast<int>(rate);
    out.channels = channels;
    const std::size_t frames = data.size() / (bytes * channels);
    out.samples.assign(channels, std::vector<float>(frames));
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.data());
    for (std::size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c, p += bytes) {
            float v = 0.0f;
            if (format == 3 && bits == 32) { std::memcpy(&v, p, 4); }
            else if (format == 3) { double d; std::memcpy(&d, p, 8); v = static_cast<float>(d); }
            else if (bits == 16) { int16_t s; std::memcpy(&s, p, 2); v = static_cast<float>(s) / 32768.0f; }
            else if (bits == 24) { int32_t s = (p[0] | (p[1] << 8) | (p[2] << 16)); if (s & 0x800000) s |= ~0xFFFFFF; v = static_cast<float>(s) / 8388608.0f; }
            else { int32_t s; std::memcpy(&s, p, 4); v = static_cast<float>(static_cast<double>(s) / 2147483648.0); }
            out.samples[static_cast<std::size_t>(c)][i] = v;
        }
    return out;
}

/// Writes 32-bit float, no normalisation, no dither.
inline void writeWav(const std::filesystem::path& path, const std::vector<std::vector<float>>& channels, int sampleRate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot write " + path.string());
    const uint16_t ch = static_cast<uint16_t>(channels.size());
    const uint32_t frames = static_cast<uint32_t>(channels.empty() ? 0 : channels[0].size());
    const uint32_t dataBytes = frames * ch * 4, rate = static_cast<uint32_t>(sampleRate);
    auto put = [&](const void* p, std::size_t n) { f.write(static_cast<const char*>(p), static_cast<std::streamsize>(n)); };
    auto u32 = [&](uint32_t v) { put(&v, 4); };
    auto u16 = [&](uint16_t v) { put(&v, 2); };
    put("RIFF", 4); u32(36 + dataBytes); put("WAVE", 4);
    put("fmt ", 4); u32(16); u16(3); u16(ch); u32(rate); u32(rate * ch * 4); u16(static_cast<uint16_t>(ch * 4)); u16(32);
    put("data", 4); u32(dataBytes);
    std::vector<float> interleaved(static_cast<std::size_t>(frames) * ch);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint16_t c = 0; c < ch; ++c) interleaved[static_cast<std::size_t>(i) * ch + c] = channels[c][i];
    put(interleaved.data(), interleaved.size() * 4);
}

}  // namespace swell
