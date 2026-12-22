// Minimal WAV writer: 32-bit IEEE float, interleaved channels (WAVE_FORMAT_IEEE_FLOAT with
// a fact chunk, as the format requires for non-PCM data). Little-endian hosts only.
#pragma once

#include <filesystem>
#include <span>

namespace whalerender {

// Writes `interleaved` samples with `channel_count` channels to `path`; false on I/O error.
bool write_wav_float(const std::filesystem::path& path, std::span<const float> interleaved, int channel_count, int sample_rate);

}  // namespace whalerender
