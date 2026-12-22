// WAV writer implementation (layout: Microsoft RIFF/WAVE spec, WAVE_FORMAT_IEEE_FLOAT = 3).
#include "wav_writer.hpp"

#include <bit>
#include <cstdint>
#include <fstream>

namespace whalerender {

namespace {

static_assert(std::endian::native == std::endian::little, "WAV is little-endian; big-endian hosts need byte swapping");

constexpr std::uint16_t FORMAT_IEEE_FLOAT = 3;
constexpr std::uint32_t FORMAT_CHUNK_SIZE = 18;  // includes the cbSize field (0)
constexpr std::uint32_t FACT_CHUNK_SIZE = 4;
constexpr std::uint16_t BITS_PER_SAMPLE = 32;

template <typename Value>
void _put(std::ofstream& stream, Value value) {
    stream.write(reinterpret_cast<const char*>(&value), sizeof(value));
}

}  // namespace

bool write_wav_float(const std::filesystem::path& path, std::span<const float> interleaved, int channel_count, int sample_rate) {
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    const auto channels = static_cast<std::uint16_t>(channel_count);
    const auto data_bytes = static_cast<std::uint32_t>(interleaved.size() * sizeof(float));
    const auto frames = static_cast<std::uint32_t>(interleaved.size() / channels);
    const auto block_align = static_cast<std::uint16_t>(channels * sizeof(float));

    stream.write("RIFF", 4);
    _put<std::uint32_t>(stream, 4 + (8 + FORMAT_CHUNK_SIZE) + (8 + FACT_CHUNK_SIZE) + (8 + data_bytes));
    stream.write("WAVE", 4);
    stream.write("fmt ", 4);
    _put<std::uint32_t>(stream, FORMAT_CHUNK_SIZE);
    _put<std::uint16_t>(stream, FORMAT_IEEE_FLOAT);
    _put<std::uint16_t>(stream, channels);
    _put<std::uint32_t>(stream, static_cast<std::uint32_t>(sample_rate));
    _put<std::uint32_t>(stream, static_cast<std::uint32_t>(sample_rate) * block_align);
    _put<std::uint16_t>(stream, block_align);
    _put<std::uint16_t>(stream, BITS_PER_SAMPLE);
    _put<std::uint16_t>(stream, 0);
    stream.write("fact", 4);
    _put<std::uint32_t>(stream, FACT_CHUNK_SIZE);
    _put<std::uint32_t>(stream, frames);
    stream.write("data", 4);
    _put<std::uint32_t>(stream, data_bytes);
    stream.write(reinterpret_cast<const char*>(interleaved.data()), static_cast<std::streamsize>(data_bytes));
    return static_cast<bool>(stream);
}

}  // namespace whalerender
