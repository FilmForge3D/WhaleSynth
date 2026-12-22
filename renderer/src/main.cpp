// whalerender entry point: renders a whole song from a profile (embedded id or JSON file)
// through voice, ocean and output safety to a stereo 32-bit float WAV, or one test
// unit / unit JSON to mono; prints level statistics, a sample hash and the real-time factor.
// Exports test units as JSON. A scene of the autoplayer renders through SceneEngine.
#include "signal_statistics.hpp"
#include "wav_writer.hpp"

#include <whale_engine/distance_model.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/scene_engine.hpp>
#include <whale_engine/song_engine.hpp>
#include <whale_engine/test_units.hpp>
#include <whale_engine/version.hpp>
#include <whale_engine/voice_renderer.hpp>
#include <whale_profiles/profile_loader.hpp>
#include <whale_profiles/scene_loader.hpp>
#include <whale_profiles/unit_json.hpp>

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int EXIT_USAGE = 1;
constexpr int EXIT_RENDER_FAILED = 2;
// Plan E20 default; the engine is rate-independent.
constexpr int DEFAULT_SAMPLE_RATE = 48000;
// Typical host block; the output does not depend on it (control grid, plan E2; tested E21).
constexpr int DEFAULT_BLOCK = 512;
constexpr int MAX_BLOCK = 8192;
constexpr std::uint64_t DEFAULT_SEED = 1;
// Output path that renders without writing a file (endurance run, plan E21).
constexpr std::string_view NULL_OUTPUT = "-";
// Safety stop: longer than any test unit plus release.
constexpr double MAX_RENDER_SECONDS = 60.0;

// Options of one render.
struct Options {
    std::string unit_name;
    std::string unit_json_path;
    std::string profile;                       // embedded id, or a path ending in .json
    std::string scene;                         // embedded scene id, or a path ending in .json
    double minutes = 5.0;
    int block = DEFAULT_BLOCK;
    std::optional<double> distance;            // unset: the profile's environment distance
    std::optional<double> distance_end;        // set: the distance moves there over the render
    std::optional<bool> is_doppler_on;         // unset: the medium's default
    std::optional<double> fill;                // N15; unset: the profile's
    std::optional<double> altitude_m;          // N15; unset: the profile's
    std::optional<double> wind_db;             // N18; unset: the profile's
    std::optional<double> wind_gust;           // N18; unset: the profile's
    std::optional<double> ambience_db;         // unset: the engine default (AmbienceSettings)
    std::optional<double> background_db;       // unset: the layer is off
    std::optional<double> bubbles;             // bubble amount 0-5; unset: 3 (engine default)
    whale_engine::GrammarControls grammar{};   // G2 pause controls; the rest stays at the defaults
    std::string events_path;                  // set: unit timeline written there
    std::string output_path;
    std::optional<double> transpose_octaves;  // unset: --unit 0, --unit-json its audibleOctaves
    std::optional<std::uint64_t> seed;         // unset: 1, for a scene its own
    int sample_rate = DEFAULT_SAMPLE_RATE;
};

void _print_help() {
    std::puts(
        "Usage: whalerender [--help] [--version] [--list-units] [--list-profiles] [--list-scenes]\n"
        "       whalerender --profile <id|file.json> [--seed <n>] [--minutes <m>] [--rate <hz>]\n"
        "                   [--block <n>] [--distance <0-1>] [--distance-end <0-1>]\n"
        "                   [--fill <0-2>] [--altitude <m>] [--wind-db <dB>] [--gust <0-1>]\n"
        "                   [--doppler <on|off>] [--ambience-db <dB>] [--background-db <dB>]\n"
        "                   [--bubbles <0-5>] [--transpose <octaves>]\n"
        "                   [--pause-stretch <s>] [--phrase-gap <f>] [--theme-pause <f|off>]\n"
        "                   [--theme-pause-chance <0-1>] [--whale-bubbles <on|off>]\n"
        "                   [--chain-structure <0-1>] [--events <file.txt>] out.wav\n"
        "       whalerender --scene <id|file.json> [--seed <n>] [--minutes <m>] [--rate <hz>] [--block <n>]\n"
        "                   [--events <file.txt>] out.wav\n"
        "       whalerender (--unit <name> | --unit-json <file>) [--transpose <octaves>] [--seed <n>]\n"
        "                   [--rate <hz>] out.wav\n"
        "       whalerender --export-unit <name> out.json\n"
        "Renders whale sounds offline to a 32-bit float WAV file.\n"
        "  --help          show this text\n"
        "  --version       show the version\n"
        "  --list-units    list the test units\n"
        "  --list-profiles list the embedded profiles\n"
        "  --profile <p>   render a song: embedded profile id or profile JSON file\n"
        "  --list-scenes   list the embedded autoplayer scenes\n"
        "  --scene <s>     render an autoplayer scene: embedded scene id or scene JSON file\n"
        "  --minutes <m>   song length (default 5)\n"
        "  --block <n>     render block size (default 512; the output does not depend on it)\n"
        "  --distance <d>  distance 0-1 (default: the profile's)\n"
        "  --distance-end <d> move evenly from --distance to this distance over the song\n"
        "  --fill <f>      helium share 0-2: resonances up to threefold at 1, fivefold at 2; pitch stays\n"
        "  --altitude <m>  altitude 0-11000 m: quieter and darker air, brighter part filling\n"
        "  --wind-db <dB>  wind level for profiles in the air, -120 (off) to 0 dBFS RMS; replaces the sea ambience\n"
        "  --gust <g>      0 steady to 1 stormy wind\n"
        "  --doppler <on|off> pitch shift of a moving whale (default: on in air, off in water)\n"
        "  --ambience-db <dB> ambience wobble level, -120 (off) to 0 dBFS RMS (default -54)\n"
        "  --background-db <dB> background noise layer (PMEL band) in dB re the wobble level, -120 (off, default) to 40\n"
        "                  (-2.5 = NOAA distance to the calls, 25.7 = PMEL distance)\n"
        "  --bubbles <n>   bubble and burst amount 0-5 (0 none, 1 prototype rates, 3 default, 5 maximum)\n"
        "  --pause-stretch <s> gap between calls: 0 = profile gapsS (default), 1 = natural gapLog, above 1 beyond\n"
        "  --phrase-gap <f> gap between phrases x the profile's repeatGapFactor (default 1)\n"
        "  --theme-pause <f|off> pause between themes x f (default 1); off = the phrase gap instead\n"
        "  --theme-pause-chance <c> share of theme changes with the long pause (default 1), else the phrase gap\n"
        "  --whale-bubbles <on|off> the whale's bubble units (default on); off = silence of the same length\n"
        "  --chain-structure <s> chain phrases: 0 = always the strongest next call, 0.5 = the table (default), 1 = equal\n"
        "  --events <f>    write each unit's start, audible start (+ travel time), theme, phrase and name to a text file\n"
        "  out.wav         output file; - renders without writing\n"
        "  --unit <name>   render one test unit\n"
        "  --unit-json <f> render a unit JSON file (sound lab export, profile schema v1)\n"
        "  --export-unit <name> write a test unit as unit JSON\n"
        "  --transpose <o> make audible: shift up by 0-3 octaves (default 0, or the\n"
        "                  JSON's audibleOctaves)\n"
        "  --seed <n>      random seed (default 1, for a scene its own)\n"
        "  --rate <hz>     sample rate (default 48000)");
}

template <typename Number>
bool _parse(std::string_view text, Number& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

// Applies option `name` with argument `value`; false if unknown or malformed.
bool _apply_option(Options& options, std::string_view name, std::string_view value) {
    if (name == "--unit") {
        options.unit_name = value;
        return true;
    }
    if (name == "--unit-json") {
        options.unit_json_path = value;
        return true;
    }
    if (name == "--transpose") {
        double octaves = 0.0;
        if (!_parse(value, octaves) || octaves < 0.0 || octaves > 3.0) return false;
        options.transpose_octaves = octaves;
        return true;
    }
    if (name == "--profile") {
        options.profile = value;
        return true;
    }
    if (name == "--scene") {
        options.scene = value;
        return true;
    }
    if (name == "--minutes") {
        return _parse(value, options.minutes) && options.minutes > 0.0 && options.minutes <= 24.0 * 60.0;
    }
    if (name == "--block") {
        return _parse(value, options.block) && options.block >= 1 && options.block <= MAX_BLOCK;
    }
    if (name == "--distance" || name == "--distance-end") {
        double distance = 0.0;
        if (!_parse(value, distance) || distance < 0.0 || distance > 1.0) return false;
        (name == "--distance" ? options.distance : options.distance_end) = distance;
        return true;
    }
    if (name == "--fill") {
        double fill = 0.0;
        if (!_parse(value, fill) || fill < 0.0 || fill > 2.0) return false;
        options.fill = fill;
        return true;
    }
    if (name == "--altitude") {
        double altitude_m = 0.0;
        if (!_parse(value, altitude_m) || altitude_m < 0.0 || altitude_m > whale_engine::MAX_ALTITUDE_M) return false;
        options.altitude_m = altitude_m;
        return true;
    }
    if (name == "--wind-db") {
        double level_db = 0.0;
        if (!_parse(value, level_db) || level_db < whale_engine::WIND_SILENT_DB || level_db > 0.0) return false;
        options.wind_db = level_db;
        return true;
    }
    if (name == "--gust") {
        double gust = 0.0;
        if (!_parse(value, gust) || gust < 0.0 || gust > 1.0) return false;
        options.wind_gust = gust;
        return true;
    }
    if (name == "--doppler") {
        options.is_doppler_on = value == "on";
        return value == "on" || value == "off";
    }
    if (name == "--ambience-db") {
        double level_db = 0.0;
        if (!_parse(value, level_db) || level_db < whale_engine::AMBIENCE_SILENT_DB || level_db > 0.0) return false;
        options.ambience_db = level_db;
        return true;
    }
    if (name == "--background-db") {
        double level_db = 0.0;
        if (!_parse(value, level_db) || level_db < whale_engine::AMBIENCE_SILENT_DB || level_db > 40.0) return false;
        options.background_db = level_db;
        return true;
    }
    if (name == "--bubbles") {
        double amount = 0.0;
        if (!_parse(value, amount) || amount < 0.0 || amount > whale_engine::AMBIENCE_BUBBLES_MAX) return false;
        options.bubbles = amount;
        return true;
    }
    if (name == "--pause-stretch") return _parse(value, options.grammar.pause_stretch) && options.grammar.pause_stretch >= 0.0;
    if (name == "--phrase-gap") return _parse(value, options.grammar.phrase_gap_scale) && options.grammar.phrase_gap_scale >= 0.0;
    if (name == "--theme-pause") {
        options.grammar.is_theme_pause_on = value != "off";
        return value == "off" || (_parse(value, options.grammar.theme_pause_scale) && options.grammar.theme_pause_scale >= 0.0);
    }
    if (name == "--theme-pause-chance") {
        double& chance = options.grammar.theme_pause_chance;
        return _parse(value, chance) && chance >= 0.0 && chance <= 1.0;
    }
    if (name == "--chain-structure") {
        double& structure = options.grammar.chain_structure;
        return _parse(value, structure) && structure >= 0.0 && structure <= 1.0;
    }
    if (name == "--whale-bubbles") {
        options.grammar.is_bubbles_on = value == "on";
        return value == "on" || value == "off";
    }
    if (name == "--events") {
        options.events_path = value;
        return !value.empty();
    }
    if (name == "--seed") {
        std::uint64_t seed = 0;
        if (!_parse(value, seed)) return false;
        options.seed = seed;
        return true;
    }
    if (name == "--rate") {
        return _parse(value, options.sample_rate) && options.sample_rate >= 8000 && options.sample_rate <= 384000;
    }
    return false;
}

std::optional<Options> _parse_render_options(int argument_count, char** arguments) {
    Options options;
    for (int index = 1; index < argument_count; ++index) {
        const std::string_view argument = arguments[index];
        if (!argument.starts_with("--")) {
            options.output_path = argument;
            continue;
        }
        if (index + 1 >= argument_count || !_apply_option(options, argument, arguments[index + 1])) {
            std::fprintf(stderr, "Invalid option: %.*s\n", static_cast<int>(argument.size()), argument.data());
            return std::nullopt;
        }
        ++index;
    }
    const int sources = !options.unit_name.empty() + !options.unit_json_path.empty() + !options.profile.empty() + !options.scene.empty();
    if (sources != 1 || options.output_path.empty()) {
        std::fputs("Need one of --profile, --scene, --unit or --unit-json, and an output file.\n", stderr);
        return std::nullopt;
    }
    return options;
}

// Seconds the sound travels to the listener: path / sound speed while the Doppler delay is on, else 0.
double _travel_s(const whale_engine::Profile& profile, const Options& options, double distance) {
    const whale_engine::Medium medium = profile.environment.medium;
    const bool is_air = medium == whale_engine::Medium::air;
    if (!options.is_doppler_on.value_or(is_air)) return 0.0;
    const double speed = is_air ? whale_engine::air_sound_speed(whale_engine::air_at_altitude(
                                      options.altitude_m.value_or(profile.environment.altitude_m)))
                                : whale_engine::WATER_SOUND_SPEED;
    return whale_engine::distance_parameters(distance, medium).path_m / speed;
}

// Writes one line when the voice starts a unit (joined units included): start, audible start
// (+ travel time), theme, phrase, unit id; returns the start count now logged.
std::uint64_t _log_event(std::ofstream& events, const whale_engine::SongEngine& engine, const whale_engine::Profile& profile,
                         double start_s, double travel_s, std::uint64_t logged) {
    const whale_engine::WhaleVoice& voice = engine.voice();
    if (voice.units_started() == logged) return logged;
    const whale_engine::Phrase& phrase = profile.phrases[voice.started_phrase()];
    const std::string& unit = profile.units[voice.started_unit_index()].id;
    std::array<char, 256> line{};
    std::snprintf(line.data(), line.size(), "%8.2f %8.2f  %-16s %-16s %s\n", start_s, start_s + travel_s,
                  profile.themes[voice.started_theme()].id.c_str(), phrase.id.c_str(), unit.c_str());
    events << line.data();
    return voice.units_started();
}

std::vector<float> _render(const whale_engine::Unit& unit, double octaves, const Options& options) {
    whale_engine::VoiceRenderer voice;
    voice.prepare(options.sample_rate, options.seed.value_or(DEFAULT_SEED));
    voice.start(unit, octaves);
    std::vector<float> samples;
    std::vector<float> block(DEFAULT_BLOCK);
    const auto limit = static_cast<std::size_t>(MAX_RENDER_SECONDS * options.sample_rate);
    while ((voice.is_active() || voice.is_ringing()) && samples.size() < limit) {
        voice.render(block.data(), DEFAULT_BLOCK);
        samples.insert(samples.end(), block.begin(), block.end());
    }
    return samples;
}

std::optional<std::string> _read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// Loads the unit named by --unit or --unit-json, with the octaves it renders at.
std::optional<whale_profiles::ParsedUnit> _load_unit(const Options& options) {
    if (!options.unit_name.empty()) {
        const whale_engine::Unit* unit = whale_engine::find_test_unit(options.unit_name);
        if (unit == nullptr) {
            std::fprintf(stderr, "Unknown unit: %s (see --list-units)\n", options.unit_name.c_str());
            return std::nullopt;
        }
        return whale_profiles::ParsedUnit{options.unit_name, *unit, 0.0, {}};
    }
    const std::optional<std::string> text = _read_file(options.unit_json_path);
    if (!text) {
        std::fprintf(stderr, "Cannot read %s\n", options.unit_json_path.c_str());
        return std::nullopt;
    }
    whale_profiles::UnitJsonResult result = whale_profiles::unit_from_json(*text);
    if (!result.parsed) {
        std::fprintf(stderr, "%s: %s\n", options.unit_json_path.c_str(), result.error.c_str());
    }
    return std::move(result.parsed);
}

int _export_unit(int argument_count, char** arguments) {
    const whale_engine::Unit* unit = argument_count == 4 ? whale_engine::find_test_unit(arguments[2]) : nullptr;
    if (unit == nullptr) {
        std::fputs("Need --export-unit <test unit> out.json (see --list-units).\n", stderr);
        return EXIT_USAGE;
    }
    std::ofstream file(arguments[3], std::ios::binary);
    file << whale_profiles::unit_to_json(*unit, 0.0) << '\n';
    return file ? 0 : EXIT_RENDER_FAILED;
}

void _print_statistics(const Options& options, double seconds, const whalerender::SignalStatistics& statistics) {
    std::printf("%s: %.2f s, peak %.1f dBFS, RMS %.1f dBFS, DC %.2e, NaN %zu, hash %016llx\n",
                options.output_path.c_str(), seconds, 20.0 * std::log10(statistics.peak + 1e-12),
                20.0 * std::log10(statistics.rms + 1e-12), statistics.dc, statistics.nan_count,
                static_cast<unsigned long long>(statistics.hash));
}

// Loads --profile: a path ending in .json from disk, anything else as an embedded id.
whale_profiles::ProfileResult _load_profile(const std::string& profile) {
    if (!profile.ends_with(".json")) return whale_profiles::load_embedded_profile(profile);
    const std::optional<std::string> text = _read_file(profile);
    if (!text) return {std::nullopt, "cannot read " + profile};
    return whale_profiles::load_profile(*text, profile);
}

// Renders --minutes of stereo from `render(left, right, count, start_s)`, writes the WAV unless the
// output is "-", prints statistics and speed; returns the exit code.
template <typename Render>
int _render_stereo(const Options& options, Render render) {
    const bool is_writing = options.output_path != NULL_OUTPUT;
    const auto total = static_cast<std::int64_t>(std::llround(options.minutes * 60.0 * options.sample_rate));
    std::vector<float> left(static_cast<std::size_t>(options.block));
    std::vector<float> right(left.size());
    std::vector<float> interleaved;
    if (is_writing) interleaved.reserve(static_cast<std::size_t>(total) * 2);
    whalerender::StatisticsAccumulator statistics;
    std::array<float, 2> frame{};
    const auto started = std::chrono::steady_clock::now();
    for (std::int64_t done = 0; done < total; done += options.block) {
        const int count = static_cast<int>(std::min<std::int64_t>(options.block, total - done));
        render(left.data(), right.data(), count, static_cast<double>(done) / options.sample_rate);
        // Statistics and hash run over interleaved frames, so they do not depend on the block size.
        for (int index = 0; index < count; ++index) {
            frame[0] = left[static_cast<std::size_t>(index)];
            frame[1] = right[static_cast<std::size_t>(index)];
            statistics.add(frame);
            if (is_writing) interleaved.insert(interleaved.end(), frame.begin(), frame.end());
        }
    }
    const double wall_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (is_writing && !whalerender::write_wav_float(options.output_path, interleaved, 2, options.sample_rate)) {
        std::fprintf(stderr, "Cannot write %s\n", options.output_path.c_str());
        return EXIT_RENDER_FAILED;
    }
    const double seconds = static_cast<double>(total) / options.sample_rate;
    const whalerender::SignalStatistics result = statistics.result();
    _print_statistics(options, seconds, result);
    std::printf("real-time factor %.1f (%.1f s audio in %.2f s)\n", seconds / std::max(wall_s, 1e-9), seconds, wall_s);
    return whalerender::is_within_limits(result) ? 0 : EXIT_RENDER_FAILED;
}

int _render_song(const Options& options) {
    const whale_profiles::ProfileResult loaded = _load_profile(options.profile);
    if (!loaded.profile) {
        std::fprintf(stderr, "%s\n", loaded.error.c_str());
        return EXIT_USAGE;
    }
    const whale_engine::Profile& profile = *loaded.profile;
    whale_engine::SongEngine engine;
    engine.prepare(options.sample_rate, options.seed.value_or(DEFAULT_SEED), options.block);
    whale_engine::SongEngineSettings settings;
    settings.voice.distance = options.distance.value_or(profile.environment.distance);
    const double start_distance = settings.voice.distance;
    settings.voice.is_doppler_on = options.is_doppler_on;
    settings.voice.fill = options.fill;
    settings.voice.altitude_m = options.altitude_m;
    settings.wind_db = options.wind_db;
    settings.wind_gust = options.wind_gust;
    settings.voice.transpose_octaves = options.transpose_octaves.value_or(-1.0);
    if (options.ambience_db) settings.ambience.level_db = static_cast<float>(*options.ambience_db);
    if (options.background_db) settings.ambience.background_level_db = static_cast<float>(*options.background_db);
    if (options.bubbles) settings.ambience.events_rate_scale = static_cast<float>(*options.bubbles);
    settings.voice.grammar = options.grammar;
    engine.set(settings);
    engine.set_profile(&profile);

    std::ofstream events_file;
    if (!options.events_path.empty()) events_file.open(options.events_path);
    std::ofstream* events = events_file.is_open() ? &events_file : nullptr;
    if (events != nullptr) *events << "  start  audible  theme            phrase           unit\n";
    if (!options.events_path.empty() && events == nullptr) {
        std::fprintf(stderr, "Cannot write %s\n", options.events_path.c_str());
        return EXIT_RENDER_FAILED;
    }
    std::uint64_t logged = 0;
    const double total_s = options.minutes * 60.0;
    return _render_stereo(options, [&](float* left, float* right, int count, double start_s) {
        if (options.distance_end) {
            settings.voice.distance = start_distance + (*options.distance_end - start_distance) * start_s / total_s;
            engine.set(settings);
        }
        engine.render(left, right, count);
        if (events != nullptr) {
            logged = _log_event(*events, engine, profile, start_s, _travel_s(profile, options, settings.voice.distance), logged);
        }
    });
}

// Loads --scene: a path ending in .json from disk, anything else as an embedded id.
whale_profiles::SceneResult _load_scene(const std::string& scene) {
    if (!scene.ends_with(".json")) return whale_profiles::load_embedded_scene(scene);
    const std::optional<std::string> text = _read_file(scene);
    if (!text) return {std::nullopt, "cannot read " + scene};
    return whale_profiles::load_scene(*text, scene);
}

// Writes a line for every animal that starts or stops sounding; `sounding` keeps who did.
void _log_animals(std::ofstream& events, const whale_engine::SceneEngine& engine, const std::vector<whale_engine::Profile>& profiles,
                  double seconds, std::map<std::uint32_t, bool>& sounding) {
    for (const whale_engine::AnimalState& animal : engine.animals().animals()) {
        bool& was_sounding = sounding[animal.id];
        if (was_sounding == animal.is_sounding) continue;
        was_sounding = animal.is_sounding;
        events << std::format("{:9.2f}  {:3}  {:<14} {:.2f}  {}\n", seconds, animal.id, profiles[animal.profile].id, animal.distance,
                              animal.is_sounding ? "start" : "end");
    }
}

int _render_scene(const Options& options) {
    whale_profiles::SceneResult loaded = _load_scene(options.scene);
    if (!loaded.scene) {
        std::fprintf(stderr, "%s\n", loaded.error.c_str());
        return EXIT_USAGE;
    }
    if (options.seed) loaded.scene->seed = *options.seed;
    std::vector<whale_engine::Profile> profiles;
    for (const std::string_view id : whale_profiles::embedded_profile_ids()) {
        profiles.push_back(std::move(*whale_profiles::load_embedded_profile(id).profile));
    }
    std::vector<const whale_engine::Profile*> library;
    for (const whale_engine::Profile& profile : profiles) library.push_back(&profile);
    whale_engine::SceneEngine engine;
    engine.prepare(options.sample_rate, library);
    engine.load(*loaded.scene);

    std::ofstream events;
    if (!options.events_path.empty()) {
        events.open(options.events_path);
        if (!events) {
            std::fprintf(stderr, "Cannot write %s\n", options.events_path.c_str());
            return EXIT_RENDER_FAILED;
        }
        events << "  seconds   id  profile        distance\n";
    }
    std::map<std::uint32_t, bool> sounding;
    return _render_stereo(options, [&](float* left, float* right, int count, double start_s) {
        engine.render(left, right, count);
        if (events.is_open()) _log_animals(events, engine, profiles, start_s, sounding);
    });
}

int _render_unit(const Options& options) {
    std::optional<whale_profiles::ParsedUnit> loaded = _load_unit(options);
    if (!loaded) return EXIT_USAGE;
    loaded->unit.name = loaded->name;
    const double octaves = options.transpose_octaves.value_or(loaded->audible_octaves);
    const std::vector<float> samples = _render(loaded->unit, octaves, options);
    if (!whalerender::write_wav_float(options.output_path, samples, 1, options.sample_rate)) {
        std::fprintf(stderr, "Cannot write %s\n", options.output_path.c_str());
        return EXIT_RENDER_FAILED;
    }
    const whalerender::SignalStatistics statistics = whalerender::measure(samples);
    _print_statistics(options, static_cast<double>(samples.size()) / options.sample_rate, statistics);
    return whalerender::is_within_limits(statistics) ? 0 : EXIT_RENDER_FAILED;
}

}  // namespace

int main(int argument_count, char** arguments) {
    if (argument_count < 2) {
        _print_help();
        return 0;
    }
    const std::string_view option = arguments[1];
    if (option == "--help") {
        _print_help();
        return 0;
    }
    if (option == "--version") {
        const auto version = whale_engine::version();
        std::printf("whalerender %.*s\n", static_cast<int>(version.size()), version.data());
        return 0;
    }
    if (option == "--list-units") {
        for (const whale_engine::Unit& unit : whale_engine::test_units()) {
            std::printf("%.*s\n", static_cast<int>(unit.name.size()), unit.name.data());
        }
        return 0;
    }
    if (option == "--list-profiles") {
        for (const std::string_view id : whale_profiles::embedded_profile_ids()) {
            std::printf("%.*s\n", static_cast<int>(id.size()), id.data());
        }
        return 0;
    }
    if (option == "--list-scenes") {
        for (const std::string_view id : whale_profiles::embedded_scene_ids()) {
            std::printf("%.*s\n", static_cast<int>(id.size()), id.data());
        }
        return 0;
    }
    if (option == "--export-unit") {
        return _export_unit(argument_count, arguments);
    }
    const std::optional<Options> options = _parse_render_options(argument_count, arguments);
    if (!options) return EXIT_USAGE;
    if (!options->scene.empty()) return _render_scene(*options);
    return options->profile.empty() ? _render_unit(*options) : _render_song(*options);
}
