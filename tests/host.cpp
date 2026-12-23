// Loads Nexus.clap as a host does and checks it: description and ports, parameters and their texts, state, presets,
// tuning at several host rates (the 48 kHz engine resampled), the same output whatever the block size, voices (notes,
// unison and its detune, the eight-voice limit), Mono, Legato, glide, Melodee's Slide and Tie, MIDI and the channel
// modes, the modulation depths, the four amp modes, the retrigger rate, every model, bounded output at extreme
// settings, a 6-op model taking over from any other, sleeping when silent, and the screen page. Writes demo renders
// (WAV) and the page's pictures (PNG) into the output folder.
//   host Nexus.clap OUT_FOLDER
#include "wav.h"
#include "png.h"
#include "../src/melodee_screen.h"
#ifdef NEXUS_SP16
#include <sixteen/screen.h>
#endif
#include "../src/params.h"
#include "../src/presets.h"

#include <clap/clap.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

namespace
{
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_NEAR(a, b, tol) do { ++checks; const double va = (a), vb = (b); if (! (std::fabs (va - vb) <= (tol))) { ++failures; \
    std::printf ("FAIL %s:%d  %s = %g, %s = %g (tolerance %g)\n", __FILE__, __LINE__, #a, va, #b, vb, (double) (tol)); } } while (0)

using namespace nexus;
const clap_plugin_entry* entry = nullptr;
const clap_plugin_factory* factory = nullptr;

int rescans = 0, paints = 0, processRequests = 0, presetsLoaded = 0, presetErrors = 0, flushes = 0, latencyNotices = 0;
const void* hostExtension (const clap_host*, const char* id)
{
    static const clap_host_params params { [] (const clap_host*, clap_param_rescan_flags f) { rescans += (f & CLAP_PARAM_RESCAN_VALUES) != 0; },
                                           [] (const clap_host*, clap_id, clap_param_clear_flags) {}, [] (const clap_host*) { ++flushes; } };
    static const melodee_screen_host_t screen { [] (const void*, uint32_t) { ++paints; } };
    static const clap_host_preset_load presetLoad {
        [] (const clap_host*, uint32_t, const char*, const char*, int32_t, const char*) { ++presetErrors; },
        [] (const clap_host*, uint32_t, const char*, const char*) { ++presetsLoaded; },
    };
    static const clap_host_latency latency { [] (const clap_host*) { ++latencyNotices; } };
    if (std::strcmp (id, MELODEE_SCREEN_CLAP_HOST) == 0) return &screen;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp (id, CLAP_EXT_LATENCY) == 0) return &latency;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0) return &presetLoad;
    return nullptr;
}

clap_host host {
    CLAP_VERSION, nullptr, "Nexus test host", "tests", "", "1",
    hostExtension, [] (const clap_host*) {}, [] (const clap_host*) { ++processRequests; }, [] (const clap_host*) {},
};

struct Events
{
    struct Any { union { clap_event_header header; clap_event_param_value param; clap_event_note note; clap_event_midi midi; }; };
    std::vector<Any> list;
    clap_input_events in { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Events*> (e->ctx)->list.size(); },
                           [] (const clap_input_events* e, uint32_t i) { return &static_cast<const Events*> (e->ctx)->list[i].header; } };
    void param (uint32_t time, clap_id id, double value)
    {
        Any a {};
        a.param = { { sizeof (clap_event_param_value), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 }, id, nullptr, -1, -1, -1, -1, value };
        list.push_back (a);
    }
    void note (uint32_t time, uint16_t type, int16_t key, double velocity)
    {
        Any a {};
        a.note = { { sizeof (clap_event_note), time, CLAP_CORE_EVENT_SPACE_ID, type, 0 }, -1, 0, 0, key, velocity };
        list.push_back (a);
    }
    void midi (uint32_t time, uint8_t status, uint8_t d1, uint8_t d2)
    {
        Any a {};
        a.midi.header = { sizeof (clap_event_midi), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        a.midi.port_index = 0, a.midi.data[0] = status, a.midi.data[1] = d1, a.midi.data[2] = d2;
        list.push_back (a);
    }
    void sort() { std::stable_sort (list.begin(), list.end(), [] (const Any& a, const Any& b) { return a.header.time < b.header.time; }); }
};

// What a test plays: at a frame, a parameter (plain value), a note, or MIDI bytes.
struct Cue
{
    uint64_t frame;
    enum Kind { param, on, off, midi, choke } kind;
    uint32_t a = 0;   // parameter id, key, or MIDI status
    double b = 0.0;   // value, velocity, or MIDI data 1
    int c = 0;        // MIDI data 2
    int32_t id = -1;  // a note's CLAP note id
};
Cue P (uint64_t f, uint32_t id, double v) { return { f, Cue::param, id, v, 0 }; }
Cue On (uint64_t f, int key, double vel = 0.8) { return { f, Cue::on, (uint32_t) key, vel, 0 }; }
Cue Off (uint64_t f, int key) { return { f, Cue::off, (uint32_t) key, 0.0, 0 }; }
// Notes named by CLAP note id (key -1 in an off or a choke: the id alone).
Cue OnId (uint64_t f, int key, int32_t id, double vel = 0.8) { return { f, Cue::on, (uint32_t) key, vel, 0, id }; }
Cue OffId (uint64_t f, int key, int32_t id) { return { f, Cue::off, (uint32_t) key, 0.0, 0, id }; }
Cue ChokeId (uint64_t f, int key, int32_t id) { return { f, Cue::choke, (uint32_t) key, 0.0, 0, id }; }
Cue Midi (uint64_t f, int status, int d1, int d2) { return { f, Cue::midi, (uint32_t) status, (double) d1, d2 }; }

struct Stereo { std::vector<float> l, r; };

struct Instance
{
    const clap_plugin* plugin = nullptr;
    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const clap_plugin_preset_load* presets = nullptr;
    double rate;
    std::vector<clap_process_status> statuses;

    explicit Instance (double sampleRate = 48000.0, uint32_t maxFrames = 4096) : rate (sampleRate)
    {
        const auto* d = factory->get_plugin_descriptor (factory, 0);
        plugin = factory->create_plugin (factory, &host, d->id);
        CHECK (plugin != nullptr && plugin->init (plugin));
        params = static_cast<const clap_plugin_params*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state*> (plugin->get_extension (plugin, CLAP_EXT_STATE));
        presets = static_cast<const clap_plugin_preset_load*> (plugin->get_extension (plugin, CLAP_EXT_PRESET_LOAD));
        CHECK (plugin->activate (plugin, rate, 1, maxFrames));
        CHECK (plugin->start_processing (plugin));
    }
    ~Instance()
    {
        plugin->stop_processing (plugin);
        plugin->deactivate (plugin);
        plugin->destroy (plugin);
    }
    double value (uint32_t id)
    {
        double v = 0.0;
        params->get_value (plugin, id, &v);
        return v;
    }
    bool preset (const char* key) { return presets->from_location (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key); }

    Stereo render (uint64_t frames, const std::vector<Cue>& cues = {}, uint32_t block = 128, bool playing = false, double bpm = 120.0)
    {
        Stereo out;
        out.l.assign (frames, 0.0f), out.r.assign (frames, 0.0f);
        statuses.clear();
        for (uint64_t at = 0; at < frames; at += block)
        {
            const uint32_t n = (uint32_t) std::min<uint64_t> (block, frames - at);
            clap_event_transport tr {};
            tr.header = { sizeof (clap_event_transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
            tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
            tr.tempo = bpm;
            tr.song_pos_beats = (clap_beattime) std::llround ((double) at / rate * bpm / 60.0 * (double) CLAP_BEATTIME_FACTOR);
            Events e;
            for (const auto& c : cues)
                if (c.frame >= at && c.frame < at + n)
                {
                    const uint32_t t = (uint32_t) (c.frame - at);
                    switch (c.kind)
                    {
                        case Cue::param: e.param (t, c.a, c.b); break;
                        case Cue::on: e.note (t, CLAP_EVENT_NOTE_ON, (int16_t) c.a, c.b); break;
                        case Cue::off: e.note (t, CLAP_EVENT_NOTE_OFF, (int16_t) c.a, 0.0); break;
                        case Cue::choke: e.note (t, CLAP_EVENT_NOTE_CHOKE, (int16_t) c.a, 0.0); break;
                        case Cue::midi: e.midi (t, (uint8_t) c.a, (uint8_t) c.b, (uint8_t) c.c); break;
                    }
                    if (c.kind == Cue::on || c.kind == Cue::off || c.kind == Cue::choke) e.list.back().note.note_id = c.id;
                }
            e.sort();
            float* outs[2] = { out.l.data() + at, out.r.data() + at };
            clap_audio_buffer buffer {};
            buffer.data32 = outs;
            buffer.channel_count = 2;
            clap_output_events none { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
            clap_process p {};
            p.steady_time = (int64_t) at;
            p.frames_count = n;
            p.transport = &tr;
            p.audio_outputs = &buffer;
            p.audio_outputs_count = 1;
            p.in_events = &e.in;
            p.out_events = &none;
            const auto status = plugin->process (plugin, &p);
            CHECK (status != CLAP_PROCESS_ERROR);
            statuses.push_back (status);
        }
        return out;
    }
};

// --- Analysis ---------------------------------------------------------------------------------------------------------
double rms (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0.0;
    to = std::min (to, x.size());
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return to > from ? std::sqrt (s / (double) (to - from)) : 0.0;
}
double peak (const std::vector<float>& x)
{
    double p = 0.0;
    for (float v : x) p = std::max (p, (double) std::fabs (v));
    return p;
}
bool finite (const std::vector<float>& x)
{
    for (float v : x) if (! std::isfinite (v)) return false;
    return true;
}
// The frequency of a sine over [from, to), from its rising zero crossings.
double frequency (const std::vector<float>& x, double rate, size_t from, size_t to)
{
    double first = -1.0, last = -1.0;
    int count = 0;
    to = std::min (to, x.size());
    for (size_t i = std::max<size_t> (from, 1); i < to; ++i)
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
        {
            const double t = (double) (i - 1) + (double) -x[i - 1] / (double) (x[i] - x[i - 1]);
            if (first < 0.0) first = t;
            last = t, ++count;
        }
    return count > 1 ? (count - 1) * rate / (last - first) : 0.0;
}
double cents (double hz, double ref) { return 1200.0 * std::log2 (hz / ref); }
double semis (double hz) { return 12.0 * std::log2 (hz / 440.0); }
// The level of frequency `hz` in [from, to) (a Hann-windowed single-bin DFT).
double level (const std::vector<float>& x, double rate, double hz, size_t from, size_t to)
{
    std::complex<double> acc = 0.0;
    const size_t n = std::min (to, x.size()) - from;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * (double) i / (double) n);
        acc += w * (double) x[from + i] * std::polar (1.0, -2.0 * M_PI * hz * (double) i / rate);
    }
    return std::abs (acc) * 4.0 / (double) n;
}
// A pure sine voice: FM 2-op with no modulation, the gate bypassed (Drone), the envelope at full.
std::vector<Cue> sine (std::vector<Cue> more = {})
{
    using namespace ParamId;
    std::vector<Cue> c = { P (0, model, 10), P (0, timbre, 0), P (0, morph, 0.5), P (0, ampMode, Amp::drone), P (0, env1Sustain, 1),
                           P (0, env1Attack, 0) };
    c.insert (c.end(), more.begin(), more.end());
    return c;
}

void run (const char* name, const std::function<void()>& test)
{
    const int before = failures;
    test();
    std::printf ("%-12s %s\n", name, failures == before ? "ok" : "FAILED");
}

// The largest step from one sample to the next.
double largestStep (const std::vector<float>& x)
{
    double step = 0.0;
    for (size_t i = 1; i < x.size(); ++i) step = std::max (step, (double) std::fabs (x[i] - x[i - 1]));
    return step;
}
// Plays in a process of its own, so a crash (or a hang: ten minutes of it) fails a check and not the whole run. True when
// it ended with all its checks passed.
bool survives (const std::function<void()>& play)
{
    std::fflush (stdout);
    const pid_t child = fork();
    if (child == 0)
    {
        alarm (600);
        const int before = failures;
        play();
        std::fflush (stdout);
        _exit (failures == before ? 0 : 1);
    }
    int status = 0;
    if (child < 0 || waitpid (child, &status, 0) != child) return false;
    if (WIFSIGNALED (status)) std::printf ("  ended by signal %d\n", WTERMSIG (status));
    return WIFEXITED (status) && WEXITSTATUS (status) == 0;
}

// --- Tests ------------------------------------------------------------------------------------------------------------
void testDescription()
{
    CHECK (factory->get_plugin_count (factory) == 1);
    const auto* d = factory->get_plugin_descriptor (factory, 0);
    CHECK (std::strcmp (d->id, "com.hdslave.nexus") == 0);
    CHECK (std::strcmp (d->name, "hdslave Nexus") == 0);
    Instance a;
    const auto* audio = static_cast<const clap_plugin_audio_ports*> (a.plugin->get_extension (a.plugin, CLAP_EXT_AUDIO_PORTS));
    const auto* notes = static_cast<const clap_plugin_note_ports*> (a.plugin->get_extension (a.plugin, CLAP_EXT_NOTE_PORTS));
    CHECK (audio && audio->count (a.plugin, false) == 1 && audio->count (a.plugin, true) == 0);
    clap_audio_port_info ai {};
    CHECK (audio->get (a.plugin, 0, false, &ai) && ai.channel_count == 2);
    clap_note_port_info ni {};
    CHECK (notes && notes->get (a.plugin, 0, true, &ni) && (ni.supported_dialects & CLAP_NOTE_DIALECT_MIDI));
#ifdef NEXUS_SP16
    // The SP-16 edition has the SP-16 page (tests/sp16.cpp) instead of Melodee's.
    CHECK (a.plugin->get_extension (a.plugin, SIXTEEN_EXT_SCREEN) != nullptr && a.plugin->get_extension (a.plugin, MELODEE_SCREEN_CLAP) == nullptr);
#else
    CHECK (a.plugin->get_extension (a.plugin, MELODEE_SCREEN_CLAP) != nullptr);
#endif
}

void testParams()
{
    Instance a;
    CHECK (a.params->count (a.plugin) == (uint32_t) paramCount);
    std::set<std::string> names;
    for (uint32_t i = 0; i < a.params->count (a.plugin); ++i)
    {
        clap_param_info info {};
        CHECK (a.params->get_info (a.plugin, i, &info));
        CHECK (info.id == i);                   // ids are the table's places, fixed forever
        CHECK (names.insert (info.name).second); // names unique
        CHECK (info.default_value >= info.min_value && info.default_value <= info.max_value);
        CHECK_NEAR (a.value (info.id), info.default_value, 0.0);
        // Texts read back (at five places along the range).
        for (int k = 0; k <= 4; ++k)
        {
            const Param& p = paramTable[i];
            double v = info.min_value + (info.max_value - info.min_value) * k / 4.0;
            if (p.kind != Kind::continuous) v = std::round (v);
            char text[64] = {};
            CHECK (a.params->value_to_text (a.plugin, info.id, v, text, sizeof (text)));
            double back = -99.0;
            const bool parsed = a.params->text_to_value (a.plugin, info.id, text, &back);
            CHECK (parsed);
            // Texts are rounded for the eye: within a step of what they show.
            const double tolerance = p.kind != Kind::continuous ? 0.0 : std::max (0.02 * (info.max_value - info.min_value), 0.006);
            if (p.unit != Unit::gain || v > 0.0)
            {
                if (! (std::fabs (back - v) <= tolerance))
                    std::printf ("  text \"%s\" of %s (%g) read back as %g\n", text, info.name, v, back);
                CHECK (std::fabs (back - v) <= tolerance);
            }
        }
    }
    // Some texts as a person types them.
    double v = 0.0;
    CHECK (a.params->text_to_value (a.plugin, ParamId::model, "Bass Drum", &v) && v == 21);
    CHECK (a.params->text_to_value (a.plugin, ParamId::env1Attack, "1 s", &v) && std::fabs (envMs ((float) v) - 1000.0f) < 1.0f);
    CHECK (a.params->text_to_value (a.plugin, ParamId::cutoff, "1 kHz", &v) && std::fabs (cutoffHz ((float) v) - 1000.0f) < 1.0f);
    CHECK (a.params->text_to_value (a.plugin, ParamId::pan, "L50", &v) && v == -0.5);
    CHECK (! a.params->text_to_value (a.plugin, ParamId::harmonics, "nan", &v));
    char text[64];
    CHECK (a.params->value_to_text (a.plugin, ParamId::frequency, -12, text, sizeof (text)) && std::string (text) == "-12 st");
    CHECK (a.params->value_to_text (a.plugin, ParamId::volume, 1, text, sizeof (text)) && std::string (text) == "+0.0 dB");
    // Defaults as the plug-in Nexus follows starts: Virtual Analog, Gate, Poly with four notes.
    CHECK (paramTable[ParamId::model].def == 8 && paramTable[ParamId::ampMode].def == Amp::gate && paramTable[ParamId::notes].def == 4);
    CHECK_NEAR (envMs (paramTable[ParamId::env1Decay].def), 200.0, 0.01);
}

struct Stream
{
    std::vector<uint8_t> bytes;
    size_t at = 0;
    clap_ostream out { this, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
        auto* self = static_cast<Stream*> (s->ctx);
        self->bytes.insert (self->bytes.end(), (const uint8_t*) d, (const uint8_t*) d + n);
        return (int64_t) n;
    } };
    clap_istream in { this, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
        auto* self = static_cast<Stream*> (s->ctx);
        const uint64_t take = std::min<uint64_t> (n, self->bytes.size() - self->at);
        std::memcpy (d, self->bytes.data() + self->at, take);
        self->at += take;
        return (int64_t) take;
    } };
};

void testState()
{
    using namespace ParamId;
    Stream s;
    {
        Instance a;
        a.render (256, { P (0, model, 5), P (0, harmonics, 0.25), P (0, route (2, 3), -0.5), P (0, assignTarget0 + 2, Target::pan),
                         P (0, velTimbre, -0.75) });
        CHECK (a.state->save (a.plugin, &s.out));
    }
    {
        Instance b;
        CHECK (b.state->load (b.plugin, &s.in));
        CHECK (b.value (model) == 5 && b.value (harmonics) == 0.25 && b.value (route (2, 3)) == -0.5 && b.value (assignTarget0 + 2) == Target::pan);
        CHECK (b.value (velTimbre) == -0.75);
        Stream bad;
        bad.bytes = { 'N', 'O', 'P', 'E', 1, 0, 0, 0, 0, 0, 0, 0 };
        CHECK (! b.state->load (b.plugin, &bad.in));
        // An unknown id is skipped, a missing one keeps its default.
        Stream odd;
        const char tag[4] = { 'N', 'X', 'U', 'S' };
        const uint32_t header[2] = { 1, 2 };
        const struct { uint32_t id; float value; } pairs[2] = { { 9999, 1.0f }, { morph, 0.75f } };
        odd.bytes.insert (odd.bytes.end(), tag, tag + 4);
        odd.bytes.insert (odd.bytes.end(), (const uint8_t*) header, (const uint8_t*) header + 8);
        odd.bytes.insert (odd.bytes.end(), (const uint8_t*) pairs, (const uint8_t*) pairs + 16);
        CHECK (b.state->load (b.plugin, &odd.in));
        CHECK (b.value (velTimbre) == 0.0);
        CHECK (b.value (morph) == 0.75 && b.value (model) == 8);
        // Only the written version loads: a blob claiming a newer (or zero) version is refused whole, values kept.
        for (uint32_t version : { 0u, 2u, 99u })
        {
            Stream future;
            future.bytes = s.bytes;
            std::memcpy (future.bytes.data() + 4, &version, 4);
            CHECK (! b.state->load (b.plugin, &future.in));
            CHECK (b.value (morph) == 0.75 && b.value (model) == 8);
        }
        // A blob cut short changes nothing either.
        Stream cut;
        cut.bytes.assign (s.bytes.begin(), s.bytes.begin() + 20);
        CHECK (! b.state->load (b.plugin, &cut.in));
        CHECK (b.value (morph) == 0.75 && b.value (model) == 8);
    }
}

void testPresets (const std::string& folder)
{
    // Discovery lists every preset, keys unique.
    const auto* pf = static_cast<const clap_preset_discovery_factory*> (entry->get_factory (CLAP_PRESET_DISCOVERY_FACTORY_ID));
    CHECK (pf != nullptr && pf->count (pf) == 1);
    std::set<std::string> keys;
    for (const auto& p : presetTable) CHECK (keys.insert (p.key).second);
    CHECK (presetCount == 29);
    for (const auto& p : presetTable)
    {
        Instance a;
        CHECK (a.preset (p.key));
        // A phrase: a note, then a chord.
        const auto out = a.render (96000, { On (0, 60, 0.8), Off (24000, 60), On (28800, 48, 0.86), On (28800, 55, 0.7), On (28800, 64, 0.8),
                                             Off (67200, 48), Off (67200, 55), Off (67200, 64) },
                                   128, true);
        CHECK (finite (out.l) && finite (out.r));
        CHECK (rms (out.l, 0, 96000) > 1e-3);
        CHECK (peak (out.l) <= 1.0 && peak (out.r) <= 1.0);
        writeWav ((folder + "/preset-" + p.key + ".wav").c_str(), out.l, out.r, 48000);
    }
    Instance a;
    CHECK (a.preset ("filter-bass") && a.value (ParamId::model) == 0 && a.value (ParamId::frequency) == -12 && a.value (ParamId::voiceMode) == VoiceMode::legato);
    const int errors = presetErrors;
    CHECK (! a.preset ("no-such-preset") && presetErrors == errors + 1);
}

// Check the duration of the body independently of the strike level. One strike, then the same
// key at two velocities at the same frame, across different host block sizes.
void testDrumVoices()
{
    struct Drum { const char* key; int model, note; double minMs, maxMs; };
    const Drum drums[] = { { "deep-kick", 21, 36, 190, 240 }, { "dry-snare", 22, 53, 23, 35 },
                           { "sizzle-closed", 23, 60, 24, 37 }, { "sizzle-open", 23, 60, 235, 305 } };
    for (const auto& d : drums)
    {
        const std::vector<Cue> hits { On (1200, d.note, 0.88), Off (4800, d.note),
                                      On (42000, d.note, 0.72), On (42000, d.note, 0.9), Off (44400, d.note) };
        Instance a, b;
        CHECK (a.preset (d.key) && b.preset (d.key));
        CHECK (a.value (ParamId::model) == d.model);
        const auto x = a.render (48000, hits, 128), y = b.render (48000, hits, 37);
        CHECK (x.l == y.l && x.r == y.r);
        double total = 0.0, sum = 0.0;
        for (int i = 1200; i < 42000; ++i) total += (double) x.l[i] * x.l[i];
        CHECK (total > 0.0);
        int at = 1200;
        while (at < 42000 && sum < 0.9 * total)
        {
            sum += (double) x.l[at] * x.l[at];
            ++at;
        }
        const double ms = (at - 1200) / 48.0;
        CHECK (ms >= d.minMs && ms <= d.maxMs);
    }
}

// A4 is 440 Hz at any host rate (the engine runs at 48 kHz and is resampled), and a semitone is a semitone.
void testTuning()
{
    for (double rate : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0 })
    {
        Instance a (rate);
        const auto out = a.render ((uint64_t) rate, sine ({ On (0, 69, 1.0) }));
        const double hz = frequency (out.l, rate, (size_t) (0.2 * rate), (size_t) rate);
        if (std::fabs (cents (hz, 440.0)) > 0.3) std::printf ("  %.0f Hz: A4 at %.3f Hz\n", rate, hz);
        CHECK (std::fabs (cents (hz, 440.0)) < 0.3);
        const auto high = a.render ((uint64_t) rate, sine ({ On (0, 81, 1.0) }));
        CHECK (std::fabs (cents (frequency (high.l, rate, (size_t) (0.2 * rate), (size_t) rate), 880.0)) < 0.3);
    }
    // Frequency moves pitch; a high note keeps its level through the resampler.
    Instance b (44100.0);
    const auto up = b.render (44100, sine ({ P (0, ParamId::frequency, 7), On (0, 69, 1.0) }));
    CHECK (std::fabs (semis (frequency (up.l, 44100.0, 8820, 44100)) - 7.0) < 0.01);
    Instance c (48000.0), d (44100.0);
    const auto bright = d.render (44100, sine ({ On (0, 120, 1.0) })); // 8.4 kHz
    const auto direct = c.render (48000, sine ({ On (0, 120, 1.0) }));
    CHECK_NEAR (rms (bright.l, 8820, 44100) / rms (direct.l, 9600, 48000), 1.0, 0.01);
}

// The same output whatever the host's block size (and the host rate's own: events land on the engine's 48 kHz clock).
void testBlocks()
{
    using namespace ParamId;
    auto scene = [] (double rate, uint32_t block) {
        Instance a (rate);
        const uint64_t s = (uint64_t) rate;
        return a.render (2 * s, { P (0, model, 13), P (0, lfo1Rate, 0.5), P (0, route (0, 2), 0.6), P (0, voiceMode, VoiceMode::poly),
                                   On (s / 10, 60, 0.9), On (s / 10 + 37, 64, 0.6), P (s / 3, harmonics, 0.9), Midi (s / 2, 0xe0, 0, 90),
                                   On (s / 2 + 5, 67), Off (s, 60), Midi (s + 3, 0xb0, 1, 100), Off (3 * s / 2, 64), Off (3 * s / 2, 67) },
                         block, true);
    };
    for (double rate : { 48000.0, 44100.0 })
    {
        const auto ref = scene (rate, 128);
        CHECK (rms (ref.l, 0, ref.l.size()) > 1e-3);
        for (uint32_t block : { 1u, 37u, 64u, 4096u })
        {
            const auto other = scene (rate, block);
            bool same = other.l == ref.l && other.r == ref.r;
            if (! same) std::printf ("  rate %.0f block %u differs from block 128\n", rate, block);
            CHECK (same);
        }
    }
}

void testVoices()
{
    using namespace ParamId;
    // Unison 2 at full detune: two tones 30 cents either side.
    {
        Instance a;
        const auto out = a.render (96000, sine ({ P (0, unison, 2), P (0, detune, 1), P (0, spread, 0), On (0, 69, 1.0) }));
        const double low = 440.0 * std::pow (2.0, -30.0 / 1200.0), high = 440.0 * std::pow (2.0, 30.0 / 1200.0);
        const double l = level (out.l, 48000.0, low, 9600, 96000), h = level (out.l, 48000.0, high, 9600, 96000);
        const double centre = level (out.l, 48000.0, 440.0, 9600, 96000);
        CHECK (l > 0.02 && h > 0.02 && std::fabs (l - h) < 0.2 * l);
        CHECK (centre < 0.3 * l);
    }
    // Spread puts unison voices apart: hard left and right at full spread.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, unison, 2), P (0, detune, 1), P (0, spread, 1), On (0, 69, 1.0) }));
        const double l = level (out.l, 48000.0, 440.0 * std::pow (2.0, -30.0 / 1200.0), 9600, 48000);
        const double r = level (out.r, 48000.0, 440.0 * std::pow (2.0, -30.0 / 1200.0), 9600, 48000);
        CHECK (l > 0.02 && r < 0.05 * l);
    }
    // Notes: four at most by default; a fifth lets the oldest go.
    {
        Instance a;
        std::vector<Cue> c = sine ({ P (0, env1Release, 0) });
        const int keys[5] = { 57, 60, 64, 67, 71 };
        for (int i = 0; i < 5; ++i) c.push_back (On ((uint64_t) i * 4800, keys[i], 1.0));
        const auto out = a.render (48000, c);
        auto hz = [] (int k) { return 440.0 * std::pow (2.0, (k - 69) / 12.0); };
        CHECK (level (out.l, 48000.0, hz (57), 9600, 14400) > 0.02);   // before the fifth
        CHECK (level (out.l, 48000.0, hz (57), 30000, 48000) < 0.002); // after: gone
        for (int i = 1; i < 5; ++i) CHECK (level (out.l, 48000.0, hz (keys[i]), 30000, 48000) > 0.02);
    }
    // Eight voices in all: unison 8 leaves room for one note.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, notes, 8), P (0, unison, 8), P (0, detune, 0.0), P (0, env1Release, 0),
                                                  On (0, 57, 1.0), On (12000, 69, 1.0) }));
        CHECK (level (out.l, 48000.0, 220.0, 36000, 48000) < 0.002);
        CHECK (level (out.l, 48000.0, 440.0, 36000, 48000) > 0.05);
    }
    // A key played again while it rings reuses its voice: never two voices on one pitch.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, env1Release, envKnob (300)), On (0, 69, 1.0), Off (12000, 69), On (14400, 69, 0.5) }));
        CHECK_NEAR (rms (out.l, 24000, 48000) / rms (out.l, 4800, 12000), 0.5, 0.05);
    }
}

#ifdef NEXUS_SP16
// The SP-16 edition has four voices: NOTES and UNISON go up to 4 (a saved 8 loads as 4), and a new note takes a voice
// still ringing out once all four are busy, so no more than four ever render.
void testFourVoices()
{
    using namespace ParamId;
    Instance a;
    for (uint32_t id : { (uint32_t) notes, (uint32_t) unison })
    {
        clap_param_info info {};
        CHECK (a.params->get_info (a.plugin, id, &info) && info.min_value == 1.0 && info.max_value == 4.0);
    }
    CHECK (a.preset ("string-ensemble") && a.value (notes) == 4.0); // saved with NOTES 6
    a.render (256, { P (0, unison, 8) });
    CHECK (a.value (unison) == 4.0);
    auto hz = [] (int k) { return 440.0 * std::pow (2.0, (k - 69) / 12.0); };
    // Four keys let go into a long release, then a fifth: one of the four tails stops, the other three ring on.
    const int keys[4] = { 57, 60, 64, 67 };
    std::vector<Cue> c = sine ({ P (0, notes, 4), P (0, detune, 0), P (0, env1Release, envKnob (2000)) });
    for (int k : keys) c.push_back (On (100, k, 1.0)), c.push_back (Off (4800, k));
    c.push_back (On (9600, 71, 1.0));
    Instance b;
    const auto out = b.render (24000, c);
    int ringing = 0, stopped = 0;
    for (int k : keys)
    {
        const double l = level (out.l, 48000.0, hz (k), 14400, 24000);
        ringing += l > 0.02, stopped += l < 0.002;
    }
    if (ringing != 3 || stopped != 1) std::printf ("  four tails and a fifth key: %d ring, %d stopped\n", ringing, stopped);
    CHECK (ringing == 3 && stopped == 1);
    CHECK (level (out.l, 48000.0, hz (71), 14400, 24000) > 0.02);
}
#endif

void testMonoLegato()
{
    using namespace ParamId;
    const double s = 48000.0;
    // Legato: a key over a held one glides there with no new attack; back to the held key on release.
    {
        Instance a;
        const auto out = a.render (72000, sine ({ P (0, voiceMode, VoiceMode::legato), P (0, glide, glideKnob (50)), P (0, ampMode, Amp::ping),
                                                  P (0, lpgDecay, 0.9), On (0, 57, 1.0), On (24000, 69, 1.0), Off (48000, 69) }));
        CHECK_NEAR (semis (frequency (out.l, s, 12000, 23000)), -12.0, 0.02);
        CHECK_NEAR (semis (frequency (out.l, s, 40000, 47000)), 0.0, 0.03);
        CHECK_NEAR (semis (frequency (out.l, s, 60000, 71000)), -12.0, 0.05);
        CHECK (rms (out.l, 24000, 25200) < rms (out.l, 22000, 23200) * 1.1); // no new strike
    }
    // Mono: a new key strikes again.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, voiceMode, VoiceMode::mono), P (0, ampMode, Amp::ping), P (0, lpgDecay, 0.6),
                                                  On (0, 57, 1.0), On (24000, 69, 1.0) }));
        CHECK (rms (out.l, 24600, 25800) > 2.0 * rms (out.l, 22000, 23200));
    }
    // Glide: a one-pole of the glide time (time constant), from the held key.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, voiceMode, VoiceMode::legato), P (0, glide, glideKnob (100)),
                                                  On (0, 57, 1.0), On (12000, 69, 1.0) }));
        const double at = semis (frequency (out.l, s, 12000 + 4800 - 480, 12000 + 4800 + 480)); // one time constant in
        CHECK_NEAR (at, -12.0 * std::exp (-1.0), 0.6);
    }
    // Melodee's Slide: CC 84 names the held key; the next key carries its voice on (Glide, or 60 ms) with no strike.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, ampMode, Amp::ping), P (0, lpgDecay, 0.9), On (0, 57, 1.0),
                                                  Midi (24000, 0xb0, 84, 57), On (24000, 69, 1.0), Off (24000, 57) }));
        CHECK_NEAR (semis (frequency (out.l, s, 36000, 48000)), 0.0, 0.05);
        CHECK (rms (out.l, 24000, 25200) < rms (out.l, 22000, 23200) * 1.1);
        CHECK (semis (frequency (out.l, s, 24480, 25440)) < -3.0); // still on its way
    }
    // Tie: CC 68 held over it, the pitch jumps at once.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, ampMode, Amp::ping), P (0, lpgDecay, 0.9), On (0, 57, 1.0), Midi (24000, 0xb0, 68, 127),
                                                  Midi (24000, 0xb0, 84, 57), On (24000, 69, 1.0), Off (24000, 57), Midi (24000, 0xb0, 68, 0) }));
        CHECK_NEAR (semis (frequency (out.l, s, 24960, 26400)), 0.0, 0.05);
        CHECK (rms (out.l, 24000, 25200) < rms (out.l, 22000, 23200) * 1.1);
    }
#ifdef NEXUS_SP16
    // Legato, the held key again: a new note, so a new strike. The first note's off leaves it sounding, its own ends it.
    {
        auto play = [&] (int amp, std::vector<Cue> hits) {
            Instance a;
            hits.insert (hits.begin(), { P (0, voiceMode, VoiceMode::legato), P (0, ampMode, amp), P (0, lpgDecay, 0.6), P (0, env1Release, envKnob (20)) });
            return a.render (72000, sine (hits)).l;
        };
        const auto twice = play (Amp::ping, { OnId (0, 57, 1, 1.0), OnId (24000, 57, 2, 1.0) });
        CHECK (rms (twice, 24600, 25800) > 2.0 * rms (twice, 22000, 23200));
        const auto held = play (Amp::drone, { OnId (0, 57, 1, 1.0), OnId (24000, 57, 2, 1.0), OffId (30000, 57, 1), OffId (54000, 57, 2) });
        CHECK (rms (held, 42000, 54000) > 0.02);
        CHECK (rms (held, 66000, 72000) < 1e-3);
        const auto over = play (Amp::ping, { OnId (0, 57, 1, 1.0), OnId (24000, 69, 2, 1.0) });
        CHECK (rms (over, 24600, 25800) < 1.1 * rms (over, 22000, 23200)); // another key still glides
    }
#endif
}

void testMidi()
{
    using namespace ParamId;
    // MIDI notes, bend (range in semitones), the mod wheel and pressure as sources.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, bendRange, 12), Midi (0, 0x90, 69, 127), Midi (24000, 0xe0, 127, 127) }));
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 4800, 23000)), 0.0, 0.02);
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 30000, 48000)), 12.0 * 8191.0 / 8192.0, 0.02);
    }
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, assignTarget0 + 3, Target::pitch), P (0, assign (3, 3), 1.0), Midi (0, 0x90, 69, 127),
                                                  Midi (24000, 0xb0, 1, 127) }));
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 30000, 48000)), pitchRange * depth (1.0f), 0.02);
    }
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, assignTarget0 + 2, Target::pitch), P (0, assign (2, 2), 1.0), P (0, atCurve, -1.0),
                                                  Midi (0, 0x90, 69, 127), Midi (24000, 0xa0, 69, 64) }));
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 30000, 48000)), pitchRange * depth (1.0f) * std::pow (64.0 / 127.0, 4.0), 0.02);
    }
    // The channel modes at 0: 120 cuts the sound, 123 lets keys go; neither moves a parameter.
    for (int cc : { 120, 123 })
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, env1Release, envKnob (20)), On (0, 60, 1.0), Midi (24000, 0xb0, (uint8_t) cc, 0) }));
        CHECK (rms (out.l, 12000, 24000) > 0.01);
        CHECK (rms (out.l, 36000, 48000) < 1e-4);
        for (uint32_t id = 118; id < 128; ++id) CHECK (a.value (id) == paramTable[id].def);
    }
    // A choke stops its key at once.
    {
        Instance a;
        auto c = sine ({ P (0, env1Release, envKnob (2000)), On (0, 60, 1.0), On (0, 64, 1.0) });
        c.push_back ({ 24000, Cue::choke, 60, 0.0, 0 });
        const auto out = a.render (48000, c);
        CHECK (level (out.l, 48000.0, 261.63, 30000, 48000) < 0.002);
        CHECK (level (out.l, 48000.0, 329.63, 30000, 48000) > 0.02);
    }
    // Sustain holds released keys until it lifts.
    {
        Instance a;
        const auto out = a.render (72000, sine ({ P (0, env1Release, 0), Midi (0, 0xb0, 64, 127), On (0, 60, 1.0), Off (12000, 60),
                                                  Midi (48000, 0xb0, 64, 0) }));
        CHECK (rms (out.l, 24000, 47000) > 0.01);
        CHECK (rms (out.l, 60000, 72000) < 1e-4);
    }
}

void testModulation()
{
    using namespace ParamId;
    const double s = 48000.0;
    // A square LFO at full depth on pitch: two octaves either way (the attenuverter's curve: 0.9975 at full).
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, lfo1Shape, LfoShape::square), P (0, lfo1Rate, rateKnob (1)), P (0, lfo1Retrig, 1),
                                                  P (0, route (0, 0), 1.0), On (0, 69, 1.0) }));
        CHECK_NEAR (semis (frequency (out.l, s, 2400, 21600)), 24.0 * depth (1.0f), 0.05);
        CHECK_NEAR (semis (frequency (out.l, s, 26400, 45600)), -24.0 * depth (1.0f), 0.05);
        // Half the amount reaches a quarter of the depth.
        CHECK_NEAR (depth (0.5f), 0.5 * 0.45 * 1.05, 1e-6);
    }
    // A route switched off does nothing.
    {
        Instance a;
        const auto out = a.render (24000, sine ({ P (0, route (0, 0), 1.0), P (0, route (0, 0) + 1, 0), On (0, 69, 1.0) }));
        CHECK_NEAR (semis (frequency (out.l, s, 2400, 24000)), 0.0, 0.01);
    }
    // Velocity to pitch through the assign matrix.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, assign (1, 0), 1.0), P (0, assignTarget0, Target::pitch), On (0, 69, 0.5) }));
        CHECK_NEAR (semis (frequency (out.l, s, 9600, 48000)), 24.0 * depth (1.0f) * 0.5, 0.02);
    }
    // The dedicated route matches a velocity-to-timbre matrix route, including the velocity curve, on a chord.
    auto velocityChord = [] (std::vector<Cue> settings, uint32_t block) {
        settings.push_back (P (0, model, 0));
        settings.push_back (P (0, velCurve, 2));
        settings.push_back (On (0, 48, 0.4));
        settings.push_back (On (0, 60, 0.8));
        Instance a (44100.0);
        return a.render (4800, settings, block);
    };
    const auto dry = velocityChord ({}, 128);
    for (double amount : { -0.75, 0.75 })
    {
        const auto direct = velocityChord ({ P (0, velTimbre, amount) }, 37);
        const auto matrix = velocityChord ({ P (0, assignTarget0 + 3, Target::timbre), P (0, assign (1, 3), amount) }, 128);
        CHECK (direct.l == matrix.l && direct.r == matrix.r);
        CHECK (direct.l != dry.l);
    }
    // The cycle: unipolar rises from 0 to the depth over Rise, falls over Fall.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, cycRise, cycleKnob (250)), P (0, cycFall, cycleKnob (250)), P (0, cycBipolar, 0),
                                                  P (0, cycRetrig, 1), P (0, route (2, 0), 1.0), On (0, 69, 1.0) }));
        CHECK_NEAR (semis (frequency (out.l, s, 11400, 12600)), 24.0 * depth (1.0f), 0.6);
        CHECK (semis (frequency (out.l, s, 23400, 24000)) < 1.0);
    }
    // Env 2 on pitch: sustain holds, release falls.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, env2Decay, envKnob (20)), P (0, env2Sustain, 0.5), P (0, route (1, 0), 1.0), On (0, 69, 1.0),
                                                  Off (24000, 69) }));
        CHECK_NEAR (semis (frequency (out.l, s, 14400, 24000)), 12.0 * depth (1.0f), 0.1);
    }
}

void testAmp()
{
    using namespace ParamId;
    auto run = [] (int amp, std::vector<Cue> more = {}) {
        Instance a;
        std::vector<Cue> c = { P (0, model, 8), P (0, ampMode, amp), On (0, 60, 1.0), Off (48000, 60) };
        c.insert (c.end(), more.begin(), more.end());
        return a.render (96000, c).l;
    };
    // Gate: open while held, closes on release.
    const auto gate = run (Amp::gate);
    CHECK (rms (gate, 40000, 47000) > 0.5 * rms (gate, 2000, 9000));
    CHECK (rms (gate, 84000, 96000) < 0.05 * rms (gate, 2000, 9000));
    // Ping: decays while held.
    const auto ping = run (Amp::ping);
    CHECK (rms (ping, 40000, 47000) < 0.2 * rms (ping, 500, 3000));
    // Env: follows Env 1 (a slow attack shows).
    const auto env = run (Amp::env, { P (0, env1Attack, envKnob (400)) });
    CHECK (rms (env, 0, 2400) < 0.4 * rms (env, 24000, 30000));
    // Drone: Env 1 as a VCA, no gate: release follows Env 1's.
    const auto drone = run (Amp::drone, { P (0, env1Release, envKnob (100)) });
    CHECK (rms (drone, 40000, 47000) > 0.01);
    CHECK (rms (drone, 70000, 96000) < 0.02 * rms (drone, 40000, 47000));
}

void testRetrigger()
{
    using namespace ParamId;
    // 1/16 at 120 BPM: a strike every 6000 frames while the key is held.
    Instance a;
    const auto out = a.render (48000, { P (0, model, 10), P (0, ampMode, Amp::ping), P (0, lpgDecay, 0.2), P (0, trigRate, 5), On (0, 69, 1.0),
                                        Off (36000, 69) },
                               128, true, 120.0);
    std::vector<float> env (out.l.size());
    float e = 0.0f;
    for (size_t i = 0; i < env.size(); ++i) e = std::max (std::fabs (out.l[i]), e * 0.995f), env[i] = e;
    int strikes = 0;
    for (size_t i = 480; i < 36000; i += 6000)
    {
        const size_t at = i - 480;
        CHECK (env[at + 6000 - 600] < 0.5 * env[at + 1000]);
        ++strikes;
    }
    CHECK (strikes == 6);
}

// Two hits of one key in one frame play the louder one once; on a tie the later wins (host-facts). hdslaveOS stamps
// a whole block's MIDI at frame 0, so a pad over the sequence lands both hits in one tick batch. Poly and Mono.
void testSameFrameDoubleHit()
{
    using namespace ParamId;
    const std::vector<Cue> base { P (0, model, 10), P (0, ampMode, Amp::gate), P (0, cutoff, 1.0), P (0, env1Attack, 0), P (0, env1Decay, 0),
                                  P (0, env1Sustain, 1), P (0, env1Release, envKnob (100)) };
    auto withHits = [&] (const std::vector<Cue>& hits) {
        Instance a;
        std::vector<Cue> cues = base;
        cues.insert (cues.end (), hits.begin (), hits.end ());
        return a.render (4800, cues, 128, false, 120.0);
    };
    auto sameAs = [] (const Stereo& a, const Stereo& b) {
        if (a.l.size () != b.l.size () || a.r.size () != b.r.size ()) return false;
        for (size_t i = 0; i < a.l.size (); ++i)
            if (a.l[i] != b.l[i] || a.r[i] != b.r[i]) return false;
        return true;
    };
    for (int mode : { (int) VoiceMode::poly, (int) VoiceMode::mono, (int) VoiceMode::legato })
    {
        Instance probe;
        CHECK (probe.value (ParamId::voiceMode) >= 0.0);
        auto modeCue = [&] { return std::vector<Cue> { P (0, ParamId::voiceMode, mode) }; };
        auto renderMode = [&] (const std::vector<Cue>& hits) {
            Instance a;
            std::vector<Cue> cues = base;
            cues.push_back (P (0, ParamId::voiceMode, mode));
            cues.insert (cues.end (), hits.begin (), hits.end ());
            return a.render (4800, cues, 128, false, 120.0);
        };
        const auto loud = renderMode ({ On (0, 69, 1.0), Off (2400, 69) });
        const auto loudFirst = renderMode ({ On (0, 69, 1.0), On (0, 69, 0.2), Off (2400, 69) });
        const auto loudSecond = renderMode ({ On (0, 69, 0.2), On (0, 69, 1.0), Off (2400, 69) });
        CHECK (sameAs (loudFirst, loud)); // the quieter second hit must not win
        CHECK (sameAs (loudSecond, loud)); // the louder second hit plays, once
        const auto quiet = renderMode ({ On (0, 69, 0.2), Off (2400, 69) });
        CHECK (rms (loud.l, 480, 2400) > 2.0 * rms (quiet.l, 480, 2400)); // the hits really differ
        (void) withHits, (void) modeCue;
    }
    // A later same-key hit (next block, voices already rendered) retriggers normally, it is not coalesced:
    // two equal hits 2400 frames apart sound as two attacks (second window comparable to the first),
    // where a swallowed second hit would leave only the first hit's sustain/decay there.
    {
        Instance a;
        std::vector<Cue> cues = base;
        cues.push_back (P (0, ParamId::voiceMode, (int) VoiceMode::poly));
        cues.push_back (On (0, 69, 1.0));
        cues.push_back (On (2400, 69, 1.0));
        cues.push_back (Off (4800, 69));
        const auto out = a.render (7200, cues, 128, false, 120.0);
        CHECK (rms (out.l, 2880, 4800) > 0.7 * rms (out.l, 480, 2400)); // second attack present
    }
}

// A key let go and pressed again in the frame of its strike is down: on, off, on holds the note until the next off, the
// louder of the hits, once. Also after more pairs, on a key held before, and under the pedal (lifted, it does not take a
// key that is down). On, on, off (hdslaveOS's retrigger) and on, off still end it.
void testRepress()
{
    using namespace ParamId;
    auto same = [] (const Stereo& a, const Stereo& b) { return a.l == b.l && a.r == b.r; };
    for (int mode : { (int) VoiceMode::poly, (int) VoiceMode::mono, (int) VoiceMode::legato })
    {
        auto play = [&] (std::vector<Cue> cues) {
            Instance a;
            cues.insert (cues.begin(), { P (0, model, 10), P (0, voiceMode, mode), P (0, env1Release, envKnob (20)), P (0, lpgDecay, 0) });
            return a.render (48000, cues);
        };
        const Cue on = On (0, 60, 1.0), soft = On (0, 60, 0.4), off = Off (0, 60), end = Off (24000, 60);
        const auto held = play ({ on, end });
        CHECK (rms (held.l, 12000, 24000) > 0.02 && rms (held.l, 36000, 48000) < 1e-4);
        CHECK (same (play ({ on, off, on, end }), held));
        CHECK (same (play ({ soft, off, on, end }), held));
        CHECK (same (play ({ on, off, soft, end }), held));
        CHECK (same (play ({ on, on, off, on, end }), held));
        CHECK (same (play ({ on, off, on, off, on, end }), held));
        // The host's retrigger and a tap end at once.
        const auto tap = play ({ on, off });
        CHECK (rms (tap.l, 0, 2400) > 1e-3 && rms (tap.l, 12000, 24000) < 1e-3);
        CHECK (same (play ({ on, on, off }), tap));
        CHECK (same (play ({ on, off, on, off }), tap));
        // A key held before the frame.
        auto later = [&] (std::vector<Cue> cues) {
            for (auto& c : cues) c.frame = 9600;
            cues.insert (cues.begin(), on);
            cues.push_back (end);
            return play (cues);
        };
        const auto again = later ({ off, on });
        CHECK (rms (again.l, 14400, 24000) > 0.02 && rms (again.l, 36000, 48000) < 1e-4);
        CHECK (same (later ({ off, on, off, on }), again));
        // The pedal down: the key pressed again holds the note by itself once the pedal lifts, and its off ends it.
        const Cue down = Midi (0, 0xb0, 64, 127), up = Midi (12000, 0xb0, 64, 0);
        CHECK (same (play ({ down, on, off, on, up, end }), held));
        CHECK (rms (play ({ down, on, off, up }).l, 18000, 24000) < 1e-3);
    }
}

// Table lookups in the vendored models that a modulated or smoothed value took past the table's end (the changes are
// listed in third_party/eurorack/NOTES.md), at settings a player can make. The first two ended the host.
void testTables()
{
    using namespace ParamId;
    auto notes8 = [] (std::vector<Cue> c, int lowest, int keys, uint64_t each, uint64_t frames) {
        uint32_t x = 1;
        for (uint64_t at = 0; at + each <= frames; at += each)
        {
            x = x * 1664525u + 1013904223u;
            const int key = lowest + (int) ((x >> 16) % (uint32_t) keys);
            c.push_back (On (at, key, 0.8)), c.push_back (Off (at + each - each / 8, key));
        }
        return c;
    };
    // Wavetable: Row and Column at the top while the bank moves under an LFO. Smoothed, they reach the last wave exactly,
    // and the wave after it was read.
    CHECK (survives ([&] {
        Instance a;
        const uint64_t frames = 40 * 48000;
        const auto out = a.render (frames, notes8 ({ P (0, model, 13), P (0, harmonics, 0.5), P (0, timbre, 1), P (0, morph, 1),
                                                     P (0, lfo1Rate, rateKnob (8.64f)), P (0, route (0, 1), 1), P (0, route (0, 3), 1) },
                                                   36, 64, 12000, frames), 512);
        CHECK (finite (out.l) && finite (out.r) && rms (out.l, 0, frames) > 1e-3);
    }));
    // Waveshaping: MORPH moved fast under a note of a few hertz.
    for (int shape : { 2, 3, 4 })
        CHECK (survives ([&] {
            Instance a;
            const auto out = a.render (4 * 48000, { P (0, model, 9), P (0, harmonics, 1), P (0, timbre, 1), P (0, ParamId::frequency, -48),
                                                    P (0, lfo1Shape, shape), P (0, lfo1Rate, rateKnob (20)), P (0, route (0, 3), 1),
                                                    On (0, 0), On (0, 12), On (0, 24), On (0, 36) }, 512);
            CHECK (finite (out.l) && finite (out.r) && rms (out.l, 0, 4 * 48000) > 1e-3);
        }));
    // Wave Terrain: the pitch jumping under an LFO swings the path off the terrain's edge; it read other waves, or what
    // lies past them, and on AUX the memory before the sine table: steps of half of full scale.
    for (double aux : { 0.0, 1.0 })
        for (double hz : { 3.0, 8.64, 20.0 })
        {
            Instance a;
            std::vector<Cue> c { P (0, model, 5), P (0, timbre, 1), P (0, morph, aux > 0.0 ? 0.0 : 0.5), P (0, harmonics, aux > 0.0 ? 1.0 : 0.7),
                                 P (0, auxMix, aux), P (0, lfo1Shape, 2), P (0, lfo1Rate, rateKnob ((float) hz)), P (0, route (0, 0), 1), On (0, 60) };
            if (aux == 0.0) c.push_back (On (0, 72)), c.push_back (On (0, 84)), c.push_back (On (0, 96));
            const auto out = a.render (6 * 48000, c, 512);
            const double step = largestStep (out.l), bound = aux > 0.0 ? 0.2 : 0.4;
            if (step >= bound) std::printf ("  Wave Terrain, %s, LFO at %g Hz: a step of %.3f\n", aux > 0.0 ? "AUX" : "OUT", hz, step);
            CHECK (rms (out.l, 0, 6 * 48000) > 0.01 && step < bound);
        }
    // Speech: HARMONICS turned from a word bank to the vowels in mid-word played frames past the end of the phonemes:
    // up to 12 dB louder than the vowel. It is the vowel's level now, from the word's current frame on.
    for (int i = 0; i < 24; ++i)
    {
        const double from = 0.5 + 0.1 * (i % 6), to = 0.2 + 0.03 * (i % 4), t = 0.1 * (i % 11), m = 0.125 * (i % 9);
        const int key = 40 + 5 * (i % 8);
        const uint64_t turn = 2400 + 2400 * (uint64_t) (i % 5);
        auto play = [&] (double first) {
            Instance a;
            return a.render (turn + 48000, { P (0, model, 15), P (0, harmonics, first), P (0, timbre, t), P (0, morph, m), On (0, key, 1.0),
                                             P (turn, harmonics, to) }, 512).l;
        };
        const auto word = play (from), vowel = play (to);
        const double steady = rms (vowel, turn + 24000, turn + 48000);
        double loudest = 0.0;
        for (uint64_t at = turn + 2400; at < turn + 48000; at += 4800) loudest = std::max (loudest, rms (word, at, at + 4800));
        if (loudest >= 1.6 * steady)
            std::printf ("  Speech, HARMONICS %.2f to %.2f: %.1f dB over the vowel\n", from, to, 20.0 * std::log10 (loudest / steady));
        CHECK (steady > 1e-3 && loudest < 1.6 * steady);
    }
    // Every model with everything moving to both ends of its range at once (for `make sanitize`, which sees every read).
    for (int m = 0; m < modelCount; ++m)
        for (int shape : { 0, 2, 4 })
            CHECK (survives ([&] {
                Instance a;
                std::vector<Cue> c { P (0, model, m), P (0, auxMix, 0.5), P (0, timbreAtt, 1), P (0, morphAtt, shape == 2 ? -1 : 1), P (0, fmAtt, 0.5),
                                     P (0, lfo1Shape, shape), P (0, lfo1Rate, rateKnob (8.64f)), P (0, lfo2Shape, 3), P (0, lfo2Rate, rateKnob (31)),
                                     P (0, assignSource0, Source::lfo2), P (0, assignTarget0, Target::harmonics), P (0, assign (0, 0), 1),
                                     P (0, assignTarget0 + 1, Target::pitch), P (0, assign (0, 1), shape == 4 ? 1 : 0.1) };
                for (int t = 0; t < 4; ++t) c.push_back (P (0, route (0, t), t == 0 ? (shape == 0 ? 0.0 : 0.7) : 1.0));
                const uint64_t frames = 3 * 48000;
                const auto out = a.render (frames, notes8 (c, 12, 97, 4800, frames), 512);
                CHECK (finite (out.l) && finite (out.r) && peak (out.l) <= 1.0);
            }));
    // A pressure that is not a number is no pressure (it went through the assign matrix into the voice).
    for (int target = Target::pitch; target < Target::count; ++target)
        CHECK (survives ([&] {
            auto play = [&] (bool pressed) {
                Instance a;
                a.render (4800, { P (0, model, 8), P (0, assignTarget0 + 2, target), P (0, assign (2, 2), 1), On (0, 60, 1.0) });
                clap_event_note_expression e {};
                e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_EXPRESSION, 0 };
                e.expression_id = CLAP_NOTE_EXPRESSION_PRESSURE, e.note_id = -1, e.key = 60, e.value = std::nan ("");
                clap_input_events in { &e, [] (const clap_input_events*) { return 1u; },
                                       [] (const clap_input_events* x, uint32_t) { return &static_cast<const clap_event_note_expression*> (x->ctx)->header; } };
                std::vector<float> l (512), r (512);
                float* outs[2] = { l.data(), r.data() };
                clap_audio_buffer buffer {};
                buffer.data32 = outs, buffer.channel_count = 2;
                clap_output_events none { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
                clap_process p {};
                p.frames_count = 512, p.audio_outputs = &buffer, p.audio_outputs_count = 1, p.in_events = pressed ? &in : nullptr, p.out_events = &none;
                a.plugin->process (a.plugin, &p);
                return a.render (4800, {});
            };
            const auto out = play (true);
            CHECK (finite (out.l) && out.l == play (false).l);
        }));
}

// Chiptune played with a trigger (every AMP mode but Drone) makes its own envelope and bypasses the gate, as on the
// module, and with T ATT at 0 that envelope never falls: nothing ended the note. A key let go must go quiet and free
// its voice in Gate, Ping and Env, with TRIG and without, the Chip Arp preset too, under the pedal and in Mono. Ping
// rings out from the strike whether the key is held or not; a voice used again stays closed until its new strike.
// (That held notes play as before is held by the fingerprint's chiptune-held-* scenarios, recorded from 0.1.7.)
void testChiptune()
{
    using namespace ParamId;
    struct Case { const char* preset; int amp; float tatt; int trig; };
    const Case cases[] = { { "chip-arp", -1, 0.0f, -1 }, { nullptr, Amp::gate, 0.0f, 0 }, { nullptr, Amp::gate, 0.0f, 5 },
                           { nullptr, Amp::ping, 0.0f, 0 }, { nullptr, Amp::env, 0.0f, 3 }, { nullptr, Amp::gate, 0.3f, 5 } };
    const uint64_t off = 48000;
    auto quietAfter = [] (Instance& a, const std::vector<float>& out, uint64_t from, double held) {
        // 3.5 to 4 s after the key: below -60 dB (Env 1's 300 ms release through the gate takes the longest).
        CHECK (rms (out, from + 168000, from + 192000) < 0.001 * held);
        a.render (3 * 48000, {}, 128, true, 120.0);
        CHECK (a.statuses.back() == CLAP_PROCESS_SLEEP);
    };
    for (const auto& k : cases)
    {
        Instance a;
        std::vector<Cue> c;
        if (k.preset != nullptr) CHECK (a.preset (k.preset));
        else c = { P (0, model, 7), P (0, ampMode, k.amp), P (0, timbreAtt, k.tatt), P (0, trigRate, k.trig) };
        c.push_back (On (0, 60, 1.0));
        c.push_back (Off (off, 60));
        const auto out = a.render (6 * 48000, c, 128, true, 120.0).l;
        const double held = rms (out, 2400, 12000);
        CHECK (held > 0.01);
        quietAfter (a, out, off, held);
    }
    // The pedal holds a let-go key; lifted, it closes.
    {
        Instance a;
        const auto out = a.render (6 * 48000, { P (0, model, 7), On (0, 60, 1.0), Midi (1000, 0xb0, 64, 127), Off (24000, 60),
                                                Midi (off, 0xb0, 64, 0) }, 128, true).l;
        const double held = rms (out, 2400, 12000);
        CHECK (rms (out, 36000, off) > 0.5 * held);
        quietAfter (a, out, off, held);
    }
    // Ping: a tap and a held key ring the same.
    {
        Instance a, b;
        const std::vector<Cue> c = { P (0, model, 7), P (0, ampMode, Amp::ping), P (0, timbreAtt, 0.3f), P (0, lpgDecay, 0.6f) };
        auto tap = c, hold = c;
        tap.push_back (On (0, 60, 1.0)), tap.push_back (Off (2400, 60));
        hold.push_back (On (0, 60, 1.0)), hold.push_back (Off (140000, 60));
        const auto t = a.render (48000, tap, 128, true).l, h = b.render (48000, hold, 128, true).l;
        bool same = true;
        for (size_t i = 0; i < 24000; ++i) same &= t[i] == h[i];
        CHECK (same);
        CHECK (rms (t, 2400, 4800) > 0.01);
    }
    // A voice used again (Mono: the same voice) after its note closed: silent until the new note's strike, as in a
    // fresh instance, not playing the last note's arpeggio step at once.
    auto onset = [] (const std::vector<float>& x, size_t from) {
        for (size_t i = from; i < x.size(); ++i)
            if (std::fabs (x[i]) > 1e-4f) return (long) (i - from);
        return -1L;
    };
    {
        Instance a, fresh;
        const uint64_t again = 5 * 48000;
        const auto used = a.render (again + 4800, { P (0, voiceMode, VoiceMode::mono), P (0, model, 7), On (0, 60, 1.0), Off (24000, 60),
                                                    On (again, 67, 1.0) }, 128, true).l;
        const auto first = fresh.render (4800, { P (0, voiceMode, VoiceMode::mono), P (0, model, 7), On (0, 67, 1.0) }, 128, true).l;
        CHECK (onset (first, 0) > 0);
        CHECK (onset (used, again) >= onset (first, 0));
    }
    // A key pressed again while its note closes: no jump back to full before the new strike.
    {
        Instance a;
        const uint64_t again = 24000 + 4800;
        const auto out = a.render (again + 4800, { P (0, voiceMode, VoiceMode::mono), P (0, model, 7), On (0, 60, 1.0), Off (24000, 60),
                                                   On (again, 60, 1.0) }, 128, true).l;
        double before = 0.0, after = 0.0;
        for (size_t i = again - 48; i < again; ++i) before = std::max (before, (double) std::fabs (out[i]));
        for (size_t i = again; i < again + 48; ++i) after = std::max (after, (double) std::fabs (out[i]));
        CHECK (before > 0.0);
        CHECK (after <= 1.25 * before);
    }
    // MODEL or AMP moved off Chiptune and back while a note closes: it goes on closing, it does not open again.
    for (const auto& away : { std::pair<uint32_t, double> { model, 8 }, { ampMode, Amp::drone } })
    {
        Instance a;
        const uint64_t at = 72000;
        const auto out = a.render (at + 9600, { P (0, model, 7), P (0, lpgDecay, 0.5), On (0, 60, 1.0), Off (24000, 60), P (at, away.first, away.second),
                                                P (at + 120, away.first, away.first == model ? 7 : Amp::gate) }, 128, true).l;
        const double before = rms (out, at - 4800, at), after = rms (out, at + 480, at + 4800);
        CHECK (before > 0.0);
        CHECK (after <= 1.25 * before);
    }
    // The close is the same at any block size.
    {
        const std::vector<Cue> c = { P (0, model, 7), P (0, trigRate, 5), On (0, 60, 1.0), On (500, 64, 0.7), Off (20000, 60), Off (30001, 64) };
        Instance a, b;
        const auto big = a.render (96000, c, 128, true).l, small = b.render (96000, c, 37, true).l;
        bool same = true;
        for (size_t i = 0; i < big.size(); ++i) same &= big[i] == small[i];
        CHECK (same);
    }
}

// Edges a review found: values queued over a reset, NOTES with a key played again while it rings, the pedal's notes
// let go before a held key, notes shorter than a block, a slide off a pedal-held voice, a glide set with its note,
// unison raised under Mono, the filter coming back in.
void testEdges()
{
    using namespace ParamId;
    auto hz = [] (int k) { return 440.0 * std::pow (2.0, (k - 69) / 12.0); };
    // A value the host flushed is kept across a reset.
    {
        Instance a;
        clap_event_param_value e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = ParamId::frequency, e.note_id = e.port_index = e.channel = e.key = -1, e.value = 12.0;
        const clap_event_param_value* list[1] = { &e };
        clap_input_events in { list, [] (const clap_input_events*) { return 1u; },
                               [] (const clap_input_events* x, uint32_t) { return &static_cast<const clap_event_param_value* const*> (x->ctx)[0]->header; } };
        a.params->flush (a.plugin, &in, nullptr);
        a.plugin->reset (a.plugin);
        const auto out = a.render (24000, sine ({ On (0, 69, 1.0) }));
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 4800, 24000)), 12.0, 0.02);
        CHECK (a.value (ParamId::frequency) == 12.0);
    }
    // NOTES 2: a key played again while it rings counts as a note: the oldest held one lets go. (Unison 3 needs six
    // voices; the SP-16 edition's four take unison 2.)
    constexpr int wideUnison = editionVoices >= 6 ? 3 : 2;
    for (int u : { 1, wideUnison })
    {
        Instance a;
        const auto out = a.render (120000, sine ({ P (0, notes, 2), P (0, unison, u), P (0, detune, 0), P (0, env1Release, envKnob (150)),
                                                   On (0, 57, 1.0), On (2400, 60, 1.0), Off (4800, 57), On (4800, 64, 1.0), On (9600, 57, 1.0) }));
        CHECK (level (out.l, 48000.0, hz (60), 96000, 120000) < 0.002); // B let go
        CHECK (level (out.l, 48000.0, hz (57), 96000, 120000) > 0.02);
        CHECK (level (out.l, 48000.0, hz (64), 96000, 120000) > 0.02);
    }
    // Past NOTES the pedal's notes go before a key still held.
    {
        Instance a;
        const auto out = a.render (120000, sine ({ P (0, env1Release, envKnob (100)), On (0, 45, 1.0), Midi (100, 0xb0, 64, 127),
                                                   On (2400, 57, 1.0), Off (3000, 57), On (4800, 60, 1.0), Off (5400, 60), On (7200, 64, 1.0),
                                                   Off (7800, 64), On (9600, 67, 1.0) }));
        CHECK (level (out.l, 48000.0, hz (45), 96000, 120000) > 0.02); // the held key stays
        CHECK (level (out.l, 48000.0, hz (57), 96000, 120000) < 0.002); // the oldest pedal note went
    }
    // A note shorter than a block still sounds, in every amp mode (Drone with an instant attack: its 5 ms one cannot
    // open in a quarter of a millisecond).
    for (int amp : { Amp::gate, Amp::ping, Amp::env, Amp::drone })
    {
        Instance a;
        const auto out = a.render (24000, { P (0, model, 21), P (0, ampMode, amp), P (0, env1Attack, 0), On (100, 48, 1.0), Off (100, 48) });
        if (peak (out.l) < 0.01) std::printf ("  amp %d: a zero-length note is silent\n", amp);
        CHECK (peak (out.l) > 0.01);
    }
    // A pedal-held voice slid to a key that is held is that key's now: the pedal lifting does not end it.
    {
        Instance a;
        const auto out = a.render (72000, sine ({ P (0, env1Release, envKnob (30)), Midi (0, 0xb0, 64, 127), On (0, 57, 1.0), Off (2400, 57),
                                                  Midi (4800, 0xb0, 84, 57), On (4800, 69, 1.0), Off (4800, 57), Midi (24000, 0xb0, 64, 0) }));
        CHECK (level (out.l, 48000.0, 440.0, 48000, 72000) > 0.02);
    }
    // A glide set at the same time as a legato note is the note's.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, voiceMode, VoiceMode::legato), On (0, 57, 1.0), P (12000, glide, glideKnob (200)),
                                                  On (12000, 69, 1.0) }));
        const double at = semis (frequency (out.l, 48000.0, 12000 + 2400, 12000 + 3360));
        CHECK (at < -6.0); // still on its way 50 ms in
    }
    // Mono: unison raised while keys are held; back to the first key, every voice plays at its velocity.
    {
        Instance a;
        const auto one = a.render (96000, sine ({ P (0, voiceMode, VoiceMode::mono), On (0, 69, 1.0) }));
        Instance b;
        const auto two = b.render (120000, sine ({ P (0, voiceMode, VoiceMode::mono), On (0, 69, 1.0), On (2400, 72, 1.0), P (4800, unison, 2),
                                                   Off (9600, 72) }));
        CHECK (rms (two.l, 24000, 120000) > 1.2 * rms (one.l, 24000, 96000));
    }
    // The filter comes back in from where the sound is: no step when cutoff leaves fully open.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ On (0, 69, 1.0), P (24000, cutoff, 0.99) }));
        double normal = 0.0, at = 0.0;
        for (size_t i = 12001; i < 20000; ++i) normal = std::max (normal, (double) std::fabs (out.l[i] - out.l[i - 1]));
        for (size_t i = 24001; i < 26000; ++i) at = std::max (at, (double) std::fabs (out.l[i] - out.l[i - 1]));
        CHECK (at < 1.5 * normal);
    }
}

// What a second review found: values queued over a deactivation, the victim picked when more notes come in one block
// than voices allow, Reset All Controllers and the pedal, sleeping with small host blocks, a key replayed after unison
// was lowered, note-offs by CLAP note id.
void testReview()
{
    using namespace ParamId;
    auto hz = [] (int k) { return 440.0 * std::pow (2.0, (k - 69) / 12.0); };
    auto flushOne = [] (const clap_plugin* plugin, const clap_plugin_params* params, uint32_t id, double value) {
        clap_event_param_value e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id, e.note_id = e.port_index = e.channel = e.key = -1, e.value = value;
        const clap_event_param_value* list[1] = { &e };
        clap_input_events in { list, [] (const clap_input_events*) { return 1u; },
                               [] (const clap_input_events* x, uint32_t) { return &static_cast<const clap_event_param_value* const*> (x->ctx)[0]->header; } };
        params->flush (plugin, &in, nullptr);
    };
    // A value queued just before the host deactivates does not come back over what was set while inactive.
    {
        Instance a;
        a.render (128, {});
        a.plugin->stop_processing (a.plugin);
        flushOne (a.plugin, a.params, ParamId::frequency, 12.0); // active: queued
        a.plugin->deactivate (a.plugin);
        flushOne (a.plugin, a.params, ParamId::frequency, 0.0); // inactive: set at once
        CHECK (a.plugin->activate (a.plugin, 48000.0, 1, 4096));
        CHECK (a.plugin->start_processing (a.plugin));
        const auto out = a.render (24000, sine ({ On (0, 69, 1.0) }));
        CHECK_NEAR (semis (frequency (out.l, 48000.0, 4800, 24000)), 0.0, 0.02);
        CHECK (a.value (ParamId::frequency) == 0.0);
    }
    // NOTES 4, unison 2, five keys on one frame: only the first lets go. (Unison 2 needs eight voices; the SP-16
    // edition's four take unison 1.)
    {
        Instance a;
        std::vector<Cue> c = sine ({ P (0, unison, editionVoices >= 8 ? 2 : 1), P (0, detune, 0), P (0, env1Release, 0) });
        const int keys[5] = { 57, 60, 64, 67, 71 };
        for (int k : keys) c.push_back (On (100, k, 1.0));
        const auto out = a.render (48000, c);
        CHECK (level (out.l, 48000.0, hz (57), 24000, 48000) < 0.002);
        for (int i = 1; i < 5; ++i)
        {
            if (level (out.l, 48000.0, hz (keys[i]), 24000, 48000) < 0.02) std::printf ("  key %d was cut\n", keys[i]);
            CHECK (level (out.l, 48000.0, hz (keys[i]), 24000, 48000) > 0.02);
        }
    }
    // NOTES 2, four keys on one frame (a chord as hdslaveOS sends it), unison 1 and 3 (2 in the SP-16 edition): the two
    // newest stay, as when the keys come apart. To 0.1.5 three stayed: the first key, let go for the third before it had
    // played a block, still counted as held, and was chosen again for the fourth.
    for (int u : { 1, editionVoices >= 6 ? 3 : 2 })
        for (bool apart : { false, true })
        {
            Instance a;
            std::vector<Cue> c = sine ({ P (0, notes, 2), P (0, unison, u), P (0, detune, 0), P (0, env1Release, 0) });
            const int keys[4] = { 57, 60, 64, 67 };
            for (int i = 0; i < 4; ++i) c.push_back (On (apart ? 100 + 600 * (uint64_t) i : 100, keys[i], 1.0));
            const auto out = a.render (48000, c);
            for (int i = 0; i < 4; ++i)
            {
                const double l = level (out.l, 48000.0, hz (keys[i]), 24000, 48000);
                const bool stays = i >= 2;
                if (stays != (l > 0.02))
                    std::printf ("  NOTES 2, unison %d, four keys %s: key %d %s (level %g)\n", u, apart ? "apart" : "on one frame", keys[i],
                                 stays ? "was cut" : "still sounds", l);
                CHECK (stays ? l > 0.02 : l < 0.002);
            }
        }
    // Reset All Controllers lifts the sustain pedal.
    {
        Instance a;
        const auto out = a.render (48000, sine ({ P (0, env1Release, 0), Midi (0, 0xb0, 64, 127), On (0, 60, 1.0), Off (4800, 60),
                                                  Midi (12000, 0xb0, 121, 0) }));
        CHECK (rms (out.l, 6000, 11000) > 0.01);
        CHECK (rms (out.l, 24000, 48000) < 1e-4);
    }
    // Silent in small host blocks (shorter than the event delay), it still lets the host sleep.
    {
        Instance a (44100.0);
        a.render (44100, {}, 16);
        CHECK (a.statuses.back() == CLAP_PROCESS_SLEEP);
    }
    // Unison lowered, a key replayed while its old voices ring: only one voice stays on that pitch.
    {
        Instance a;
        const auto one = a.render (48000, sine ({ P (0, env1Release, envKnob (2000)), On (0, 69, 1.0) }));
        Instance b;
        const auto out = b.render (72000, sine ({ P (0, unison, 3), P (0, detune, 0), P (0, env1Release, envKnob (2000)), On (0, 69, 1.0),
                                                  Off (12000, 69), P (14000, unison, 1), On (14400, 69, 1.0) }));
        CHECK_NEAR (rms (out.l, 48000, 72000) / rms (one.l, 24000, 48000), 1.0, 0.1);
    }
    // A note-off by CLAP note id (key -1) lets go of that note only.
    {
        Instance a;
        auto c = sine ({ P (0, env1Release, 0) });
        a.render (48, c);
        std::vector<float> l (48000), r (48000);
        for (int pass = 0; pass < 2; ++pass)
        {
            Events e;
            if (pass == 0)
            {
                e.note (0, CLAP_EVENT_NOTE_ON, 57, 1.0), e.list.back().note.note_id = 7;
                e.note (0, CLAP_EVENT_NOTE_ON, 64, 1.0), e.list.back().note.note_id = 8;
            }
            else
                e.note (0, CLAP_EVENT_NOTE_OFF, -1, 0.0), e.list.back().note.note_id = 7;
            float* outs[2] = { l.data() + pass * 24000, r.data() + pass * 24000 };
            clap_audio_buffer buffer {};
            buffer.data32 = outs;
            buffer.channel_count = 2;
            clap_output_events none { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
            for (uint32_t at = 0; at < 24000; at += 4000)
            {
                float* chunk[2] = { outs[0] + at, outs[1] + at };
                buffer.data32 = chunk;
                clap_process p {};
                p.frames_count = 4000;
                p.audio_outputs = &buffer;
                p.audio_outputs_count = 1;
                Events none2;
                p.in_events = at == 0 ? &e.in : &none2.in;
                p.out_events = &none;
                a.plugin->process (a.plugin, &p);
            }
        }
        CHECK (level (l, 48000.0, hz (57), 36000, 48000) < 0.002);
        CHECK (level (l, 48000.0, hz (64), 36000, 48000) > 0.02);
    }
}

// What a third review found: the output passes +-1 when voices pile up, a held note's id forgotten after 32 more
// notes (it sticks), and chokes and All Sound Off stepping to zero in one sample.
void testThird()
{
    using namespace ParamId;
    auto hz = [] (int k) { return 440.0 * std::pow (2.0, (k - 69) / 12.0); };
    // The output stage: a chord at full Volume (+6 dB) sums past full scale; it stays within +-1, and below the knee
    // (0.8, about -2 dBFS) passes as it is (the same chord at a quarter of that volume, four times over, is the same
    // sample for sample).
    {
        const std::vector<Cue> chord = { On (0, 48, 1.0), On (0, 55, 1.0), On (0, 60, 1.0), On (0, 64, 1.0) };
        auto at = [&] (double volume) {
            Instance a;
            std::vector<Cue> c = { P (0, ParamId::volume, volume) };
            c.insert (c.end(), chord.begin(), chord.end());
            return a.render (48000, c);
        };
        const auto full = at (2.0), quiet = at (0.5);
        CHECK (peak (full.l) <= 1.0 && peak (full.r) <= 1.0);
        CHECK (4.0 * std::max (peak (quiet.l), peak (quiet.r)) > 1.0); // what it would reach unbounded
        CHECK (std::max (peak (quiet.l), peak (quiet.r)) < 0.8);
        double worst = 0.0;
        size_t below = 0;
        for (size_t i = 0; i < full.l.size(); ++i)
            for (const auto* ch : { &full.l, &full.r })
            {
                const auto& q = ch == &full.l ? quiet.l : quiet.r;
                if (std::fabs (4.0 * q[i]) >= 0.79) continue;
                ++below;
                worst = std::max (worst, std::fabs ((double) (*ch)[i] - 4.0 * q[i]));
            }
        CHECK (below > 48000);
        if (worst > 1e-5) std::printf ("  below the knee the output moved by %g\n", worst);
        CHECK (worst < 1e-5);
        // Unison 8 at full volume through a fully resonant filter (several times full scale summed): still within +-1.
        Instance hot;
        const auto loud = hot.render (48000, sine ({ P (0, unison, 8), P (0, notes, 1), P (0, detune, 0), P (0, spread, 0), P (0, volume, 2),
                                                     P (0, resonance, 1), P (0, cutoff, 0.5), On (0, 69, 1.0) }));
        CHECK (peak (loud.l) <= 1.0 && peak (loud.r) <= 1.0 && peak (loud.l) > 0.95);
    }
    // A held note's id still names it after 32 more notes (each on and off by id): an off and a choke by id alone
    // (key -1) reach it.
    {
        Instance a;
        std::vector<Cue> c = sine ({ P (0, env1Release, 0), OnId (0, 57, 1, 1.0), OnId (0, 64, 2, 1.0) });
        for (int i = 0; i < 32; ++i)
        {
            const uint64_t at = 480 + 480 * (uint64_t) i;
            c.push_back (OnId (at, 69 + i % 12, 3 + i, 0.5));
            c.push_back (OffId (at + 240, -1, 3 + i));
        }
        c.push_back (OffId (16800, -1, 1));
        c.push_back (ChokeId (16800, -1, 2));
        const auto out = a.render (36000, c);
        CHECK (level (out.l, 48000.0, hz (57), 9600, 14400) > 0.02); // held through the 32
        CHECK (level (out.l, 48000.0, hz (64), 9600, 14400) > 0.02);
        if (level (out.l, 48000.0, hz (57), 24000, 36000) >= 0.002) std::printf ("  note id 1 (key 57) stuck\n");
        if (level (out.l, 48000.0, hz (64), 24000, 36000) >= 0.002) std::printf ("  note id 2 (key 64) stuck\n");
        CHECK (level (out.l, 48000.0, hz (57), 24000, 36000) < 0.002);
        CHECK (level (out.l, 48000.0, hz (64), 24000, 36000) < 0.002);
        CHECK (rms (out.l, 24000, 36000) < 1e-4); // nothing else left either
    }
    // Two notes of one key told apart by id (since 0.1.10 in both editions): the older note's off or choke leaves the
    // newer one playing, the newer one's ends the key. An off with id -1 (hdslaveOS, MIDI) ends the key as before.
    {
        auto late = [] (std::vector<Cue> ends) {
            Instance a;
            std::vector<Cue> c = sine ({ P (0, env1Release, 0), OnId (0, 60, 10, 1.0), OnId (480, 60, 11, 1.0) });
            c.insert (c.end(), ends.begin(), ends.end());
            const auto out = a.render (24000, c);
            return rms (out.l, 19200, 24000);
        };
        const double older = late ({ OffId (960, 60, 10) }), both = late ({ OffId (960, 60, 10), OffId (1440, 60, 11) });
        const double plain = late ({ OffId (960, 60, -1) }), olderChoke = late ({ ChokeId (960, 60, 10) });
        const double newerChoke = late ({ ChokeId (960, 60, 11) });
        if (older <= 0.01 || olderChoke <= 0.01)
            std::printf ("  an older id's end stopped the newer note: off %.6f, choke %.6f\n", older, olderChoke);
        CHECK (older > 0.01 && both < 1e-4 && plain < 1e-4 && olderChoke > 0.01 && newerChoke < 1e-4);
#ifdef NEXUS_SP16
        // The newer one's off ends it alone too: the key sounds until its last note ends, or an off without an id.
        const double newer = late ({ OffId (960, 60, 11) }), last = late ({ OffId (960, 60, 11), OffId (1440, 60, 10) });
        const double byIdOnly = late ({ OffId (960, -1, 11) }), byIdBoth = late ({ OffId (960, -1, 10), OffId (1440, -1, 11) });
        const double three = late ({ OnId (720, 60, 12, 1.0), OffId (960, 60, 11), OffId (1440, 60, 12) });
        const double threeEnd = late ({ OnId (720, 60, 12, 1.0), OffId (960, 60, 12), OffId (1200, 60, 10), OffId (1440, 60, 11) });
        const double reused = late ({ OffId (960, 60, 11), OffId (1200, 60, 10), OnId (1440, 60, 10, 1.0), OffId (1920, 60, 10) });
        const double wild = late ({ OffId (960, 60, 11), OffId (1440, 60, -1) }), every = late ({ OffId (960, -1, -1) });
        if (newer <= 0.01) std::printf ("  the newer id's off stopped the older note: %.6f\n", newer);
        CHECK (newer > 0.01 && byIdOnly > 0.01 && three > 0.01);
        CHECK (last < 1e-4 && byIdBoth < 1e-4 && threeEnd < 1e-4 && reused < 1e-4 && wild < 1e-4 && every < 1e-4);
#endif
    }
    // A choke and All Sound Off fade within a block instead of stepping to zero: at nine places along a 110 Hz cycle
    // (40 degrees apart), no sample-to-sample step past a quarter of the level (a cut at the crest steps the whole
    // level).
    for (int how = 0; how < 2; ++how)
    {
        double worst = 0.0;
        for (int k = 0; k < 9; ++k)
        {
            Instance a;
            const uint64_t at = 12000 + 48 * (uint64_t) k;
            auto c = sine ({ On (0, 45, 1.0) });
            if (how == 0) c.push_back ({ at, Cue::choke, 45, 0.0, 0 });
            else c.push_back (Midi (at, 0xb0, 120, 0));
            const auto out = a.render (24000, c);
            double amplitude = 0.0, step = 0.0;
            for (size_t i = 6000; i < 12000; ++i) amplitude = std::max (amplitude, (double) std::fabs (out.l[i]));
            for (size_t i = at; i < at + 600; ++i) step = std::max (step, (double) std::fabs (out.l[i] - out.l[i - 1]));
            CHECK (amplitude > 0.1);
            CHECK (rms (out.l, at + 600, 24000) < 1e-6); // and it has stopped
            worst = std::max (worst, step / amplitude);
        }
        if (worst >= 0.25) std::printf ("  %s steps by %.2f of the level\n", how == 0 ? "a choke" : "CC 120", worst);
        CHECK (worst < 0.25);
    }
}

// Every model plays, finite and bounded, each at its loudest settings too.
void testModels (const std::string& folder)
{
    using namespace ParamId;
    std::vector<float> allL, allR;
    for (int m = 0; m < modelCount; ++m)
    {
        Instance a;
        const auto out = a.render (48000, { P (0, model, m), On (0, 48, 0.9), On (0, 55, 0.9), Off (24000, 48), Off (24000, 55) }, 128, true);
        CHECK (finite (out.l) && finite (out.r));
        if (rms (out.l, 0, 24000) < 1e-4) std::printf ("  model %d (%s) is silent\n", m, modelChoices[m]);
        CHECK (rms (out.l, 0, 24000) > 1e-4);
        CHECK (peak (out.l) <= 1.0 && peak (out.r) <= 1.0);
        allL.insert (allL.end(), out.l.begin(), out.l.end());
        allR.insert (allR.end(), out.r.begin(), out.r.end());
        Instance hot;
        const auto loud = hot.render (48000, { P (0, model, m), P (0, harmonics, 1), P (0, timbre, 1), P (0, morph, 1), P (0, resonance, 1),
                                               P (0, cutoff, 0.6), P (0, volume, 2), P (0, unison, 8), P (0, notes, 1), P (0, detune, 0),
                                               P (0, spread, 0), P (0, fmAtt, 1), P (0, timbreAtt, 1), P (0, route (0, 0), 1), On (0, 36, 1.0),
                                               On (100, 108, 1.0) });
        CHECK (finite (loud.l) && finite (loud.r));
        if (peak (loud.l) > 1.0 || peak (loud.r) > 1.0) std::printf ("  model %d at its loudest peaks at %g\n", m, std::max (peak (loud.l), peak (loud.r)));
        CHECK (peak (loud.l) <= 1.0 && peak (loud.r) <= 1.0);
    }
    writeWav ((folder + "/models.wav").c_str(), allL, allR, 48000);
}

// A model takes over the RAM its voice's models share as the last one left it. The 6-op models keep the tail of their
// staggered rendering there and play it in their first block, so they clear it when they take over. After Particle,
// whose diffuser fills that RAM with 16-bit words (read as floats, its small negative samples are NaN), the output
// stays finite; and a 6-op note is the same, sample for sample, whatever model the voice played before, a 6-op one
// too. (The three 6-op models are one engine, but it starts again at every model change and after every choke.)
void testModelSwitch()
{
    using namespace ParamId;
    const int particle = 18;
    for (int fm = 2; fm <= 4; ++fm)
    {
        // A droning Particle voice, the model switched under it.
        {
            Instance a;
            const auto out = a.render (36000, { P (0, model, particle), P (0, ampMode, Amp::drone), On (0, 60, 1.0), P (24000, model, fm) });
            if (! finite (out.l) || ! finite (out.r)) std::printf ("  Particle to model %d (%s): the output is not finite\n", fm, modelChoices[fm]);
            CHECK (finite (out.l) && finite (out.r));
            CHECK (rms (out.l, 12000, 24000) > 1e-4); // Particle sounded,
            CHECK (rms (out.l, 30000, 36000) > 1e-4); // and the 6-op model plays on
        }
        // The voice choked, the model changed while nothing plays, then a note.
        Stereo first;
        for (int prev = 0; prev < modelCount; ++prev)
        {
            Instance a;
            const auto out = a.render (30000, { P (0, model, prev), P (0, ampMode, Amp::drone), On (0, 60, 1.0), { 6000, Cue::choke, 60, 0.0, 0 },
                                                P (12000, model, fm), On (18000, 60, 1.0) });
            CHECK (finite (out.l) && finite (out.r));
            CHECK (rms (out.l, 9000, 18000) == 0.0);
            CHECK (rms (out.l, 24000, 30000) > 1e-4);
            if (first.l.empty()) { first = out; continue; }
            const bool same = std::equal (out.l.begin() + 18000, out.l.end(), first.l.begin() + 18000)
                              && std::equal (out.r.begin() + 18000, out.r.end(), first.r.begin() + 18000);
            if (! same) std::printf ("  model %d (%s) after model %d (%s) plays what that one left\n", fm, modelChoices[fm], prev, modelChoices[prev]);
            CHECK (same);
        }
    }
    // A note cut while it plays (a choke, All Sound Off, or the model changed under the held key, to any other model or
    // to another 6-op bank, and changed back) leaves the FM voices nothing of it: the next notes have their attack and
    // their own key and velocity, the same, sample for sample, as the same notes in an instance that never played. The
    // engine keeps two FM voices and gives each new note the other one, so the second note reaches the voice that was
    // cut. Mono, so one Nexus voice plays them all; Gate and Ping, as the stale gate showed in both.
    for (int fm = 2; fm <= 4; ++fm)
        for (int amp : { (int) Amp::gate, (int) Amp::ping })
        {
            auto play = [&] (int how) {
                Instance a;
                std::vector<Cue> c { P (0, model, fm), P (0, ampMode, amp), P (0, voiceMode, VoiceMode::mono), P (0, harmonics, 0.5) };
                if (how > 0) c.push_back (On (0, 60, 1.0));
                if (how == 1) c.push_back ({ 24000, Cue::choke, 60, 0.0, 0 });
                else if (how == 2) c.push_back (Midi (24000, 0xb0, 120, 0));
                else if (how >= 3)
                    c.push_back (P (24000, model, how == 3 ? 0 : 2 + (fm - 1) % 3)), c.push_back (P (26000, model, fm)),
                        c.push_back (Off (28000, 60));
                for (uint64_t at : { 36000, 60000 }) c.push_back (On (at, 64, 0.7)), c.push_back (Off (at + 12000, 64));
                return a.render (72000, c);
            };
            const auto fresh = play (0);
            for (int how = 1; how <= 4; ++how)
            {
                const auto cut = play (how);
                for (uint64_t at : { 36000, 60000 })
                {
                    CHECK (rms (fresh.l, at, at + 12000) > 1e-3);
                    const bool same = std::equal (cut.l.begin() + at, cut.l.begin() + at + 12000, fresh.l.begin() + at)
                                      && std::equal (cut.r.begin() + at, cut.r.begin() + at + 12000, fresh.r.begin() + at);
                    if (! same)
                        std::printf ("  model %d (%s), %s, the note at %d after %s: rms %.4f, not %.4f\n", fm, modelChoices[fm],
                                     amp == Amp::gate ? "Gate" : "Ping", (int) at,
                                     how == 1 ? "a choke" : how == 2 ? "CC 120" : how == 3 ? "a model change" : "another 6-op bank",
                                     rms (cut.l, at, at + 2400), rms (fresh.l, at, at + 2400));
                    CHECK (same);
                }
            }
        }
}

// A new model, preset, filter mode or amp mode under held keys: the output goes over smoothly. It cut from the old sound to
// the new within a sample, a click. Measured as the largest step from one sample to the next in the 600 after the change,
// against the largest the sound has without it, just before and once it has settled.
void testChanges()
{
    using namespace ParamId;
    const uint64_t at = 38400;
    auto clicks = [&] (const std::string& name, const char* from, const char* to, std::vector<Cue> c, const std::vector<int>& keys) {
        Instance a;
        if (from != nullptr) CHECK (a.preset (from));
        for (int key : keys) c.push_back (On (128, key));
        std::vector<Cue> first, second;
        for (auto cue : c) if (cue.frame < at) first.push_back (cue); else cue.frame -= at, second.push_back (cue);
        auto l = a.render (at, first).l;
        if (to != nullptr) CHECK (a.preset (to));
        const auto after = a.render (9600, second).l;
        l.insert (l.end(), after.begin(), after.end());
        auto step = [&] (uint64_t b, uint64_t e) { return largestStep ({ l.begin() + (long) b, l.begin() + (long) e }); };
        const double change = step (at - 1, at + 600), own = std::max (step (0, at), step (at + 600, l.size()));
        const bool click = change > 0.02 && change > 2.6 * own;
        if (click) std::printf ("  %s: a step of %.3f, %.1f times the sound's own\n", name.c_str(), change, change / std::max (own, 1e-6));
        CHECK (! click);
    };
    for (int m = 0; m < modelCount; ++m)
        for (int further : { 1, 5, 11, 17 })
        {
            const int to = (m + further) % modelCount;
            clicks (std::string (modelChoices[m]) + " to " + modelChoices[to], nullptr, nullptr, { P (0, model, m), P (at, model, to) }, { 48, 55, 64 });
        }
    for (const char* from : { "pd-keys", "filter-bass", "drawbar-organ", "terrain-lead", "speech" })
        for (const char* to : { "fm-bells", "formant-voice", "chord-stab", "noise-sweep", "wavetable-pad", "swarm-pad", "sizzle-closed", "saw-lead", "kick" })
            clicks (std::string (from) + " to " + to, from, to, {}, { 48 });
    for (const char* from : { "filter-bass", "saw-lead", "drawbar-organ", "modal-bell" })
        for (int key : { 36, 43, 48, 55 })
            for (int mode = 0; mode < 4; ++mode)
            {
                const std::string name = std::string (from) + ", key " + std::to_string (key);
                if (mode < 3) clicks (name + ", filter " + std::to_string (mode), from, nullptr, { P (at, filterMode, mode) }, { key });
                clicks (name + ", amp " + std::to_string (mode), from, nullptr, { P (at, ampMode, mode) }, { key });
            }
    // The same at any block size, with changes inside a block, on one frame and before the last one is through.
    auto play = [&] (uint32_t size) {
        Instance a;
        return a.render (48000, { P (0, model, 6), P (0, cutoff, 0.5), P (0, resonance, 0.6), On (100, 48), On (100, 55), P (9001, model, 13), P (9001, filterMode, 1),
                                  P (9040, model, 8), P (9100, filterMode, 2), P (9101, ampMode, Amp::drone), P (14000, model, 2), On (14003, 60),
                                  P (20000, model, 21), Off (20001, 48), Off (20001, 55), Off (20001, 60), P (30000, model, 0), On (30001, 50) }, size);
    };
    const auto whole = play (512);
    CHECK (finite (whole.l) && rms (whole.l, 9000, 20000) > 0.01);
    for (uint32_t size : { 1u, 37u, 4096u })
    {
        const auto other = play (size);
        CHECK (other.l == whole.l && other.r == whole.r);
    }
    // Nothing of the old sound stays behind: a change under a sounding voice, All Sound Off, and silence follows.
    {
        Instance a;
        const auto out = a.render (24000, { P (0, model, 8), On (0, 48), P (9600, model, 21), Midi (9650, 0xb0, 120, 0) }).l;
        CHECK (rms (out, 4800, 9600) > 0.01 && rms (out, 12000, 24000) == 0.0);
    }
}

// Silent: the host may let it sleep; sounding: not.
void testSleep()
{
    Instance a;
    a.render (4800, { On (0, 60, 1.0) });
    for (auto s : a.statuses) CHECK (s == CLAP_PROCESS_CONTINUE);
    a.render (4800, { Off (0, 60) });
    a.render (96000, {});
    CHECK (a.statuses.back() == CLAP_PROCESS_SLEEP);
}

#ifndef NEXUS_SP16
// The page: every page drawn, the wheel and Push edit, K1-K3 follow the control picked, nothing drawn while nothing
// changes, frames while voices sound.
void testScreen (const std::string& folder)
{
    using namespace ParamId;
    Instance a;
    const auto* screen = static_cast<const melodee_screen_t*> (a.plugin->get_extension (a.plugin, MELODEE_SCREEN_CLAP));
    std::vector<uint32_t> pixels (320 * 218, 0);
    melodee_screen_frame_t frame {};
    frame.pixels = pixels.data();
    frame.width = 320, frame.height = 218, frame.stride = 320;
    frame.area = MELODEE_SCREEN_PAGE;
    frame.colour = 0x003ee6ffu;
    for (int k = 0; k < 3; ++k) frame.pots[k] = -1, frame.pots_live[k] = 1;
    uint64_t now = 1000;
    auto paint = [&] (bool whole = false) { frame.redraw_all = whole ? 1u : 0u, frame.time_ms = now; return screen->draw (a.plugin, &frame); };
    auto shot = [&] (const std::string& name) { paint (true); CHECK (writePng ((folder + "/screen-" + name + ".png").c_str(), pixels.data(), 320, 218, 320, 2)); };
    auto in = [&] (uint32_t kind, int value, bool shift = false) { melodee_screen_input_t e { kind, value, shift ? 1u : 0u }; return screen->input (a.plugin, &e); };
    auto knobs = [&] () { std::vector<uint32_t> ids (3); screen->controls (a.plugin, ids.data()); return ids; };

    CHECK (paint (true));
    CHECK (! paint()); // nothing changed
    const auto k = knobs();
    CHECK (k[0] == model && k[1] == ParamId::frequency && k[2] == harmonics);
    // Wheel to HARMONICS, Push, turn: the value moves and the host hears of it.
    in (MELODEE_SCREEN_WHEEL, 2);
    CHECK (knobs()[0] == harmonics);
    const int before = rescans;
    in (MELODEE_SCREEN_PUSH, 0);
    in (MELODEE_SCREEN_WHEEL, 10);
    CHECK_NEAR (a.value (harmonics), 0.5 + 10.0 / 128.0, 1e-6);
    CHECK (rescans > before);
    in (MELODEE_SCREEN_PUSH, 0); // done
    // Velocity to Timbre has an editable control on VOICE.
    in (MELODEE_SCREEN_STEP, 1);
    in (MELODEE_SCREEN_WHEEL, 13);
    CHECK (knobs()[0] == velTimbre);
    in (MELODEE_SCREEN_PUSH, 0);
    in (MELODEE_SCREEN_WHEEL, -10);
    CHECK (a.value (velTimbre) < 0.0);
    in (MELODEE_SCREEN_PUSH, 0);
    // A switch flips on Push.
    in (MELODEE_SCREEN_STEP, 1); // ENV
    in (MELODEE_SCREEN_WHEEL, 4);                             // RTRG 1
    CHECK (knobs()[0] == env1Retrig);
    in (MELODEE_SCREEN_PUSH, 0);
    CHECK (a.value (env1Retrig) == 0);
    // A matrix: Shift + Push turns a route off.
    in (MELODEE_SCREEN_STEP, 1), in (MELODEE_SCREEN_STEP, 1), in (MELODEE_SCREEN_STEP, 1); // MOD
    CHECK (knobs()[0] == route (0, 0));
    in (MELODEE_SCREEN_PUSH, 0, true);
    CHECK (a.value (route (0, 0) + 1) == 0);
    in (MELODEE_SCREEN_STEP, -1), in (MELODEE_SCREEN_STEP, -1), in (MELODEE_SCREEN_STEP, -1), in (MELODEE_SCREEN_STEP, -1),
        in (MELODEE_SCREEN_STEP, -1);
    CHECK (knobs()[0] == harmonics);

    // Every page, silent and then sounding (a chord on the Wavetable Pad).
    static const char* const names[] = { "plaits", "voice", "env", "lfo", "cycle", "mod", "assign" };
    a.preset ("wavetable-pad");
    a.render (4800, { P (0, route (0, 0) + 1, 1), P (0, harmonics, 0.2), P (0, assign (0, 0), 0.4), P (0, assign (1, 2), -0.3) });
    for (int p = 0; p < 7; ++p)
    {
        shot (std::string (names[p]) + "-idle");
        in (MELODEE_SCREEN_STEP, 1);
    }
    a.render (48000, { On (0, 60, 0.9), On (0, 64, 0.8), On (0, 67, 0.7), On (0, 71, 0.6) });
    for (int p = 0; p < 7; ++p)
    {
        now += 50;
        CHECK (paint()); // sounding: a new frame
        shot (names[p]);
        // A moving panel drawn at its own origin must match the same panel in the full page.
        a.render (1920, {});
        now += 50;
        paint();
        const auto partial = pixels;
        paint (true);
        CHECK (partial == pixels);
        in (MELODEE_SCREEN_STEP, 1);
    }
    // The legend with Shift.
    frame.shift = 1;
    shot ("legend");
    frame.shift = 0;
    // Silent again: no more frames.
    a.render (4800, { Off (0, 60), Off (0, 64), Off (0, 67), Off (0, 71) });
    a.render (480000, {});
    paint();
    now += 100;
    CHECK (! paint());

    // Put to sleep by the host in the middle of a release (no more process calls): the page comes to rest within a second,
    // as it looks when the voices have ended, and asks for no more frames. The voices are still there: when the host
    // calls again it moves again, and a new note finds it awake.
    for (int p = 0; p < 7; ++p)
    {
        auto ask = [&] { const int was = paints; now += 20; paint(); return paints > was; };
        a.render (4800, { On (0, 60, 0.9), Off (2400, 60) });
        CHECK (ask());
        int asked = 0;
        while (asked < 200 && ask()) ++asked;
        if (asked >= 60) std::printf ("  page %s asks for frames %d times asleep\n", names[p], asked);
        CHECK (asked < 60);
        now += 5000;
        CHECK (! paint());
        const auto asleep = pixels;
        paint (true);
        CHECK (asleep == pixels);
        int was = paints;
        a.render (128, {});
        CHECK (paints > was);
        CHECK (ask());
        a.render (480000, {}); // the release over
        paint();
        was = paints;
        paint (true);
        CHECK (paints == was);
        if (p < 2 && asleep != pixels) std::printf ("  page %s asleep is not the page at rest\n", names[p]);
        CHECK (p >= 2 || asleep == pixels); // (the others show where the shared LFOs, Cycle and Random stopped)
        in (MELODEE_SCREEN_STEP, 1);
    }
}

// The page edits a parameter and the host sets it too (a pot, its automation) in the same block or flush: the host's
// value is the newer one and wins on both sides, so the page's is not told to the host after it. Every other edit is
// told, and an edit a full queue refused waits.
void testHostWins()
{
    using namespace ParamId;
    struct Told
    {
        std::vector<std::pair<clap_id, double>> list;
        bool full = false;
        clap_output_events out { this, [] (const clap_output_events* o, const clap_event_header* e) {
            auto& t = *static_cast<Told*> (o->ctx);
            if (t.full) return false;
            if (e->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
                t.list.push_back ({ v->param_id, v->value });
            }
            return true;
        } };
    };
    for (int how = 0; how < 3; ++how) // a block; a flush; a flush with nowhere to tell
    {
        Instance a;
        const auto* screen = static_cast<const melodee_screen_t*> (a.plugin->get_extension (a.plugin, MELODEE_SCREEN_CLAP));
        auto in = [&] (uint32_t kind, int value) { melodee_screen_input_t e { kind, value, 0u }; return screen->input (a.plugin, &e); };
        auto call = [&] (Told& told, const Events& e, bool block) {
            if (! block) { a.params->flush (a.plugin, &e.in, how == 2 && ! e.list.empty() ? nullptr : &told.out); return; }
            std::vector<float> l (128), r (128);
            float* outs[2] = { l.data(), r.data() };
            clap_audio_buffer buffer {};
            buffer.data32 = outs, buffer.channel_count = 2;
            clap_process p {};
            p.frames_count = 128, p.audio_outputs = &buffer, p.audio_outputs_count = 1, p.in_events = &e.in, p.out_events = &told.out;
            a.plugin->process (a.plugin, &p);
        };
        const Events nothing;
        // HARMONICS and TIMBRE edited on the page.
        in (MELODEE_SCREEN_WHEEL, 2), in (MELODEE_SCREEN_PUSH, 0), in (MELODEE_SCREEN_WHEEL, 10), in (MELODEE_SCREEN_PUSH, 0);
        in (MELODEE_SCREEN_WHEEL, 1), in (MELODEE_SCREEN_PUSH, 0), in (MELODEE_SCREEN_WHEEL, 20), in (MELODEE_SCREEN_PUSH, 0);
        const double timbreEdited = a.value (timbre);
        CHECK (a.value (harmonics) != 0.5 && timbreEdited != 0.5);
        Told told;
        Events e;
        e.param (0, harmonics, 0.25);
        e.param (0, 9999, 0.25); // not one of ours
        call (told, e, how == 0);
        call (told, nothing, how == 0);
        call (told, nothing, true);
        CHECK (a.value (harmonics) == 0.25 && a.value (timbre) == timbreEdited);
        int timbres = 0;
        for (const auto& [id, value] : told.list)
        {
            if (id == harmonics) std::printf ("  the host set 0.25 and was then told %g\n", value);
            CHECK (id != harmonics);
            timbres += id == timbre && value == timbreEdited;
        }
        CHECK (timbres == 1);
        // Refused, then told once.
        in (MELODEE_SCREEN_PUSH, 0), in (MELODEE_SCREEN_WHEEL, 5), in (MELODEE_SCREEN_PUSH, 0);
        told.list.clear(), told.full = true;
        call (told, nothing, how == 0);
        told.full = false;
        call (told, nothing, how == 0);
        call (told, nothing, how == 0);
        CHECK (told.list.size() == 1 && told.list[0].first == timbre && told.list[0].second == a.value (timbre));
    }
}
#endif

// Nothing a player reads names the hardware this follows: the description, parameter names, modules and page
// labels, every choice text (not just each default), the page tabs and the macro role labels the page shows.
// (Attribution lives in the README and THIRD_PARTY.md.)
void testPlayerText()
{
    const auto* d = factory->get_plugin_descriptor (factory, 0);
    const std::string description = d->description;
    for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
        CHECK (description.find (banned) == std::string::npos);
    Instance a;
    for (uint32_t i = 0; i < a.params->count (a.plugin); ++i)
    {
        clap_param_info info {};
        CHECK (a.params->get_info (a.plugin, i, &info));
        const auto& row = paramTable[paramIndex (info.id)];
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
        {
            CHECK (std::string (info.name).find (banned) == std::string::npos);
            CHECK (std::string (info.module).find (banned) == std::string::npos);
            CHECK (std::string (row.label).find (banned) == std::string::npos);
        }
        char text[64] = {};
        CHECK (a.params->value_to_text (a.plugin, info.id, info.default_value, text, sizeof (text)));
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
            CHECK (std::string (text).find (banned) == std::string::npos);
        // Every choice a player can land on, through the host's own text and the table the page draws from.
        if (row.kind == Kind::choice)
            for (int v = (int) row.min; v <= (int) row.max; ++v)
            {
                char choiceText[64] = {};
                CHECK (a.params->value_to_text (a.plugin, info.id, (double) v, choiceText, sizeof (choiceText)));
                for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
                {
                    CHECK (std::string (choiceText).find (banned) == std::string::npos);
                    CHECK (std::string (row.choices[v - (int) row.min]).find (banned) == std::string::npos);
                }
            }
    }
    for (const char* tab : pageNames)
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
            CHECK (std::string (tab).find (banned) == std::string::npos);
    for (const auto& role : modelRoles)
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
        {
            CHECK (std::string (role.harmonics).find (banned) == std::string::npos);
            CHECK (std::string (role.timbre).find (banned) == std::string::npos);
            CHECK (std::string (role.morph).find (banned) == std::string::npos);
            CHECK (std::string (role.aux).find (banned) == std::string::npos);
        }
    for (const auto& p : presetTable)
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
            CHECK (std::string (p.name).find (banned) == std::string::npos);
}

// The delay from a note to its sound (the stamp delay, four blocks of trigger delay and up to a block waiting for
// the next 12-sample tick, as a group delay), reported per host rate; the tail is unbounded (below).
void testLatencyTail()
{
    using namespace ParamId;
    auto expectedLatency = [] (uint32_t rate) {
        uint64_t delay = 12;
        if (rate != 48000)
        {
            const double ratio = std::min (1.0, (double) rate / 48000.0);
            const int half = (int) std::ceil (16.0 / ratio);
            const int taps = (2 * half + 3) & ~3;
            delay = (uint64_t) (taps - half) + 13;
        }
        return (uint32_t) ((delay + 48 + 11) * rate + 47999) / 48000;
    };
    auto resamplerAhead = [] (uint32_t rate) {
        if (rate == 48000) return 0;
        const double ratio = std::min (1.0, (double) rate / 48000.0);
        const int half = (int) std::ceil (16.0 / ratio);
        return ((2 * half + 3) & ~3) - half;
    };
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        // Activation tells the host the delay changed, so it re-reads the value for this rate.
        const int notices = latencyNotices;
        Instance a (rate);
        CHECK (latencyNotices == notices + 1);
        const auto* latency = static_cast<const clap_plugin_latency*> (a.plugin->get_extension (a.plugin, CLAP_EXT_LATENCY));
        const auto* tail = static_cast<const clap_plugin_tail*> (a.plugin->get_extension (a.plugin, CLAP_EXT_TAIL));
        CHECK (latency != nullptr && tail != nullptr);
        if (latency == nullptr || tail == nullptr) continue;
        const uint32_t reported = latency->get (a.plugin);
        CHECK (reported == expectedLatency ((uint32_t) rate));
        CHECK (tail->get (a.plugin) == UINT32_MAX); // a string at longest decay still sounds minutes on (README)
        // A Ping note's first sounding sample (Virtual Analog: a sharp onset on the trigger path) falls no later
        // than the reported delay, and no earlier than the resampler's reach plus a tick before it.
        for (uint64_t off : { 0ull, 5ull, 11ull })
        {
            Instance b (rate);
            const uint64_t noteAt = (uint64_t) (rate / 10.0) + off, frames = (uint64_t) (rate / 2.0);
            const auto out = b.render (frames, { P (0, model, 8), P (0, ampMode, Amp::ping), On (noteAt, 60),
                                                  Off (noteAt + frames / 2, 60) });
            long first = -1;
            for (size_t i = 0; i < out.l.size(); ++i)
                if (out.l[i] != 0.0f || out.r[i] != 0.0f) { first = (long) i; break; }
            CHECK (first >= 0);
            const long onset = first - (long) noteAt;
            const long slack = (long) ((resamplerAhead ((uint32_t) rate) + 12) * rate / 48000.0) + 2;
            if (! (onset <= (long) reported && (long) reported - onset <= slack))
                std::printf ("  rate %.0f off %llu: onset %ld, reported %u, slack %ld\n", rate, (unsigned long long) off, onset,
                             reported, slack);
            CHECK (onset <= (long) reported && (long) reported - onset <= slack);
        }
    }
    // The longest release is still plainly sounding six seconds after the key goes: the tail is not its 5 s knob.
    Instance a (48000.0);
    const auto out = a.render (48000 * 8, { P (0, model, 8), P (0, ampMode, Amp::env), P (0, env1Attack, 0),
                                             P (0, env1Sustain, 1), P (0, env1Release, 1), P (0, lpgDecay, 1), On (4800, 60),
                                             Off (24000, 60) });
    CHECK (rms (out.l, 24000 + 48000 * 6, 24000 + 48000 * 6 + 4800) > 1e-3);
}

// A flood past the event queue's end (4,095 waiting) loses nothing and sounds the same at any block size: the
// oldest waiting event is taken at once to make room (engine.h). Unreachable at hdslaveOS's event counts; pinned
// here so the policy cannot drift unnoticed.
void testQueueFlood()
{
    using namespace ParamId;
    std::vector<Cue> cues;
    for (int i = 0; i < 6000; ++i)
        cues.push_back (P (0, harmonics, (i % 8) * 0.1));
    cues.push_back (P (0, harmonics, 0.25));
    cues.push_back (P (0, model, 8));
    cues.push_back (On (0, 60, 1.0));
    cues.push_back (Off (24000, 60));
    Instance a, b;
    const auto small = a.render (48000, cues, 128);
    const auto large = b.render (48000, cues, 4096);
    CHECK (finite (small.l) && finite (small.r));
    CHECK (rms (small.l, 4800, 24000) > 1e-3);
    CHECK (small.l == large.l && small.r == large.r);
    CHECK (a.value (harmonics) == 0.25);
}

// A shared (not per-voice) LFO no route takes is not evaluated for sound: its shape, rate and phase cannot move
// the output by a bit, while the same LFO routed plainly does (so the comparison can hear it). Pins the skip in
// tickModulators (the phase still advances; only the pure value is left unevaluated).
void testUnroutedLfo()
{
    using namespace ParamId;
    auto renderWith = [] (double shape, double rateKnob, double phase, double amount) {
        Instance a;
        return a.render (48000, { P (0, model, 8), P (0, lfo1Shape, shape), P (0, lfo1Rate, rateKnob),
                                  P (0, lfo1Phase, phase), P (0, route (0, 0), amount), On (0, 60), Off (24000, 60) });
    };
    const auto unroutedA = renderWith (LfoShape::sine, 0.9, 0.0, 0.0);
    const auto unroutedB = renderWith (LfoShape::square, 0.2, 0.5, 0.0);
    CHECK (rms (unroutedA.l, 4800, 24000) > 1e-3);
    CHECK (unroutedA.l == unroutedB.l && unroutedA.r == unroutedB.r);
    const auto routed = renderWith (LfoShape::sine, 0.9, 0.0, 0.5);
    CHECK (routed.l != unroutedA.l || routed.r != unroutedA.r);
}
// --- The song's place a little off its line ------------------------------------------------------------------------
// hdslaveOS tells the place only at its own 128-frame blocks, worked out from its ticks, and it is not quite a straight
// line from block to block: a swung tick moves it by up to 0.2 tick (0.0021 of a quarter at swing 60), a tick on a
// block's edge and MTC's speed trim by less, and a plug-in two tracks play is run twice a block (its second call told a
// block on, the next block's first call a block back). None of that is a locate: an LFO locked to the song must not
// start a cycle again (its Random shape drawing a new value off its boundary), nor lose one.

// One process call: its frames, the place it is told, and where its output goes in the song (from its frame).
struct Call
{
    uint32_t frames;
    double beats;
    uint64_t at;
};

// The calls hdslaveOS makes over `blocks` of its blocks at `bpm` and `rate`: each block told the place `place (frame)`
// at its start, counted on through it. `cut (block)` in 1..127 plays a block in two calls split there (an instrument
// is played in parts, split where a note falls); `twice` runs every block twice (a plug-in two tracks share).
std::vector<Call> hostCalls (uint64_t blocks, double bpm, double rate, const std::function<double (uint64_t)>& place,
                             const std::function<uint32_t (uint64_t)>& cut = {}, bool twice = false)
{
    const double perFrame = bpm / 60.0 / rate;
    std::vector<Call> calls;
    for (uint64_t b = 0; b < blocks; ++b)
    {
        const uint64_t at = b * 128;
        for (int run = 0; run < (twice ? 2 : 1); ++run)
        {
            const double told = place (at) + run * 128 * perFrame;
            const uint32_t s = cut ? cut (b) : 0;
            if (s > 0 && s < 128)
            {
                calls.push_back ({ s, told, at });
                calls.push_back ({ 128 - s, told + s * perFrame, at + s });
            }
            else
                calls.push_back ({ 128, told, at });
        }
    }
    return calls;
}

// Plays the calls, the song playing throughout; each call's output is added where it goes, or with `inOrder` put one
// after another (the plug-in's own stream, as it was played).
std::vector<float> playCalls (Instance& a, const std::vector<Call>& calls, double bpm, bool inOrder = false)
{
    uint64_t total = 0;
    for (const auto& c : calls)
        total += c.frames;
    std::vector<float> l (inOrder ? total : calls.empty() ? 0 : calls.back().at + calls.back().frames, 0.0f), cl (128), cr (128);
    Events none;
    clap_output_events ignored { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
    int64_t steady = 0;
    for (const auto& c : calls)
    {
        clap_event_transport tr {};
        tr.header = { sizeof (clap_event_transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
        tr.tempo = bpm;
        tr.song_pos_beats = (clap_beattime) std::llround (c.beats * (double) CLAP_BEATTIME_FACTOR);
        std::fill (cl.begin(), cl.end(), 0.0f);
        std::fill (cr.begin(), cr.end(), 0.0f);
        float* outs[2] = { cl.data(), cr.data() };
        clap_audio_buffer buffer {};
        buffer.data32 = outs;
        buffer.channel_count = 2;
        clap_process p {};
        p.steady_time = steady;
        p.frames_count = c.frames;
        p.transport = &tr;
        p.audio_outputs = &buffer;
        p.audio_outputs_count = 1;
        p.in_events = &none.in;
        p.out_events = &ignored;
        CHECK (a.plugin->process (a.plugin, &p) != CLAP_PROCESS_ERROR);
        for (uint32_t i = 0; i < c.frames; ++i)
            l[(size_t) ((inOrder ? (uint64_t) steady : c.at) + i)] += cl[i];
        steady += c.frames;
    }
    return l;
}

// hdslaveOS's place at a frame with the sequencer's swing (`swing` %): its ticks (96 a quarter) are swing/50 of their
// length in the first sixteenth of each eighth and (100 - swing)/50 in the second, and the place is the next tick's
// number less the frames still to it in plain ticks (EngineHost: song = (tick_now - until_tick / tick_length) / 96).
// So it stands 0.2 tick back at each long tick's start (swing 60), 0.2 on at each short one's; never before the top.
struct SwungPlace
{
    double base;   // frames a plain tick
    double swing;
    std::vector<double> starts { 0.0 }; // each tick's first frame
    size_t from = 0;                    // the tick the last frame asked for was in
    SwungPlace (double bpm, double rate, double swingPercent) : base (rate * 60.0 / bpm / 96.0), swing (swingPercent) {}
    double length (size_t k) const { return (k % 48) < 24 ? base * swing / 50.0 : base * (100.0 - swing) / 50.0; }
    // The first frame of tick k.
    double tickAt (size_t k)
    {
        while (starts.size() <= k + 1)
            starts.push_back (starts.back() + length (starts.size() - 1));
        return starts[k];
    }
    double operator() (uint64_t frame)
    {
        size_t k = tickAt (from) <= (double) frame ? from : 0;
        while (tickAt (k + 1) <= (double) frame)
            ++k;
        from = k;
        return std::max (0.0, ((double) k + 1.0 - (tickAt (k + 1) - (double) frame) / base) / 96.0);
    }
};


// The pitch a Random LFO on the song's sixteenths gives a sine voice, in the middle of each sixteenth: its bounds
// (frames, in the song) placed in the output by `at`.
std::vector<double> stepPitches (const std::vector<float>& l, double rate, const std::vector<double>& bounds,
                                 const std::function<double (double)>& at)
{
    std::vector<double> out;
    for (size_t k = 0; k + 1 < bounds.size(); ++k)
    {
        const double from = at (bounds[k] + 0.35 * (bounds[k + 1] - bounds[k])), to = at (bounds[k] + 0.75 * (bounds[k + 1] - bounds[k]));
        if (to >= (double) l.size())
            break;
        out.push_back (semis (frequency (l, rate, (size_t) from, (size_t) to)));
    }
    return out;
}
// How many of the steps' pitches are not the reference's (more than 0.3 semitone off), and how many there are.
int unlike (const std::vector<double>& got, const std::vector<double>& want, size_t from = 0)
{
    int n = got.size() == want.size() ? 0 : 1000;
    for (size_t k = from; k < got.size() && k < want.size(); ++k)
        n += std::fabs (got[k] - want[k]) > 0.3;
    return n;
}

void testPositionJitter()
{
    using namespace ParamId;
    const double rate = 44100.0;
    const bool debug = std::getenv ("NEXUS_DEBUG") != nullptr;
    // LFO 2 and the Random source, free, held still (they would draw from the same random numbers as LFO 1 does at
    // their own times, so a place moved a little would change which draws come first).
    auto patch = [] { return sine ({ P (0, lfo1Shape, LfoShape::random), P (0, lfo1Sync, 1), P (0, lfo1Div, 8), P (0, lfo1Retrig, 0),
                                     P (0, route (0, 0), 1.0), P (0, lfo2Rate, 0.0), P (0, rndRate, 0.0), On (0, 69, 1.0) }); };
    for (double bpm : { 127.0, 40.0 })
    {
        const double perFrame = bpm / 60.0 / rate, step = 0.25 / perFrame;
        const double beats = bpm > 100.0 ? 64.0 : 24.0;
        const uint64_t blocks = (uint64_t) (beats / perFrame / 128.0);
        auto song = [&] (const std::vector<Call>& calls, bool inOrder = false) {
            Instance a (rate);
            a.render (1, patch(), 1, false, bpm); // the patch and the note, stopped
            return playCalls (a, calls, bpm, inOrder);
        };
        std::vector<double> bounds; // the sixteenths' starts, straight
        for (int k = 0; k * step < (double) blocks * 128.0 + step; ++k)
            bounds.push_back (k * step);
        auto same = [] (double f) { return f; };
        const auto want = stepPitches (song (hostCalls (blocks, bpm, rate, [&] (uint64_t at) { return (double) at * perFrame; })), rate, bounds, same);
        CHECK (want.size() > 90);
        int distinct = 0; // a new value drawn on each sixteenth: the steps differ
        for (size_t k = 1; k < want.size(); ++k)
            distinct += std::fabs (want[k] - want[k - 1]) > 0.3;
        CHECK (distinct >= (int) want.size() * 9 / 10);
        auto check = [&] (const char* name, const std::vector<double>& got, const std::vector<double>& reference) {
            const int n = unlike (got, reference);
            if (debug)
                std::printf ("debug jitter %.0f BPM %s: %zu sixteenths, %d not as straight\n", bpm, name, got.size(), n);
            CHECK (n == 0);
        };

        // Up to 0.002 quarter off the line, either way, block by block; then each block played in two parts.
        std::mt19937 random (7);
        std::vector<double> off (blocks + 1);
        for (auto& o : off)
            o = std::uniform_real_distribution<double> (-0.002, 0.002) (random);
        auto jittered = [&] (uint64_t at) { return std::max (0.0, (double) at * perFrame + off[at / 128]); };
        check ("off 0.002", stepPitches (song (hostCalls (blocks, bpm, rate, jittered)), rate, bounds, same), want);
        std::vector<uint32_t> cuts (blocks);
        for (auto& c : cuts)
            c = 1 + (uint32_t) (random() % 127);
        check ("off 0.002, in parts", stepPitches (song (hostCalls (blocks, bpm, rate, jittered, [&] (uint64_t b) { return cuts[b]; })), rate, bounds, same), want);

        // The sequencer's swing at 60 %: the sixteenths start where the swung ticks put them.
        SwungPlace swung (bpm, rate, 60.0);
        std::vector<double> swungBounds;
        for (size_t k = 0; k < bounds.size(); ++k)
            swungBounds.push_back (swung.tickAt (k * 24));
        check ("swing 60", stepPitches (song (hostCalls (blocks, bpm, rate, [&] (uint64_t at) { return swung (at); })), rate, swungBounds, same), want);

        // Run twice a block (two tracks play it), heard as the plug-in plays it (its calls one after another): song frame
        // F's place is told first in the second run of the block before F's.
        auto own = [] (double f) {
            const double blocksIn = std::floor (f / 128.0);
            return blocksIn < 1.0 ? f : f + (blocksIn - 1.0) * 128.0;
        };
        check ("run twice", stepPitches (song (hostCalls (blocks, bpm, rate, [&] (uint64_t at) { return (double) at * perFrame; }, {}, true), true),
                                         rate, bounds, own), want);
    }
    // A real locate still counts: the place moved back across a sixteenth's start by more than a 64th note starts that
    // sixteenth again (a new value); by less, the LFO holds and the values go on as they were, that much later. 127 BPM,
    // the place moved back 0.03 quarter after beat 1 (the fifth sixteenth's start).
    {
        const double bpm = 127.0, perFrame = bpm / 60.0 / rate, step = 0.25 / perFrame;
        const uint64_t blocks = (uint64_t) (4.0 / perFrame / 128.0), at = (uint64_t) (1.03 / perFrame / 128.0) * 128;
        auto song = [&] (double by) {
            Instance a (rate);
            a.render (1, patch(), 1, false, bpm);
            return playCalls (a, hostCalls (blocks, bpm, rate, [&] (uint64_t f) { return (double) f * perFrame - (f >= at ? by : 0.0); }), bpm);
        };
        std::vector<double> bounds;
        for (int k = 0; k <= 16; ++k)
            bounds.push_back (k * step);
        auto same = [] (double f) { return f; };
        const auto want = stepPitches (song (0.0), rate, bounds, same);
        for (double by : { 0.05, 0.08 })
        {
            std::vector<double> later; // the sixteenths after beat 1 come `by` later
            for (size_t k = 0; k < bounds.size(); ++k)
                later.push_back (k <= 4 ? bounds[k] : bounds[k] + by / perFrame);
            auto got = stepPitches (song (by), rate, later, same);
            // A locate: from the fifth sixteenth on, each value is the one straight's next sixteenth had (one more drawn).
            std::vector<double> expect (want.begin(), want.begin() + 4);
            for (size_t k = 4; k < want.size(); ++k)
                expect.push_back (by < 1.0 / 16.0 ? want[k] : k + 1 < want.size() ? want[k + 1] : 0.0);
            const size_t both = std::min (got.size(), expect.size() - (by < 1.0 / 16.0 ? 0 : 1)); // the song's end cuts the last
            got.resize (both), expect.resize (both);
            CHECK (both >= 12);
            const int n = unlike (got, expect);
            if (debug)
                std::printf ("debug jitter locate back %.2f: %zu sixteenths, %d not as expected\n", by, got.size(), n);
            CHECK (n == 0);
        }
    }
}

// The edge of a jump, as hdslaveOS has it: a move of more than a 64th note is a jump, exactly a 64th is not. The place
// told a 64th behind where the last block's frames led (held), or a hair more (a jump: the sixteenth at beat 1 starts
// again, one more value drawn), after a block told -0.0019 to +0.0017 off its line, eight ways: each the same. Before,
// the LFO set the place against its own last control tick (up to a tick behind the host's count), so a move a little
// over a 64th could be held after one block and not after another.
void testJumpEdge()
{
    using namespace ParamId;
    const double rate = 44100.0, bpm = 127.0, perFrame = bpm / 60.0 / rate, step = 0.25 / perFrame;
    const bool debug = std::getenv ("NEXUS_DEBUG") != nullptr;
    auto patch = [] { return sine ({ P (0, lfo1Shape, LfoShape::random), P (0, lfo1Sync, 1), P (0, lfo1Div, 8), P (0, lfo1Retrig, 0),
                                     P (0, route (0, 0), 1.0), P (0, lfo2Rate, 0.0), P (0, rndRate, 0.0), On (0, 69, 1.0) }); };
    const uint64_t blocks = (uint64_t) (4.0 / perFrame / 128.0), at = (uint64_t) (1.02 / perFrame / 128.0) * 128;
    auto song = [&] (const std::function<double (uint64_t)>& place) {
        Instance a (rate);
        a.render (1, patch(), 1, false, bpm);
        return playCalls (a, hostCalls (blocks, bpm, rate, place), bpm);
    };
    std::vector<double> bounds;
    for (int k = 0; k <= 16; ++k)
        bounds.push_back (k * step);
    auto same = [] (double f) { return f; };
    const auto want = stepPitches (song ([&] (uint64_t f) { return (double) f * perFrame; }), rate, bounds, same);
    int wrong = 0;
    for (double by : { 1.0 / 16.0, 1.0 / 16.0 + 0.0004 })
        for (double off : { 0.001, -0.001, 0.0013, -0.0007, 0.0002, -0.0019, 0.0, 0.0017 })
        {
            const double before = (double) (at - 128) * perFrame + off; // the block before, told `off` off its line
            const auto l = song ([&] (uint64_t f) {
                if (f < at - 128)
                    return (double) f * perFrame;
                if (f < at)
                    return before;
                return before + (double) (f - at + 128) * perFrame - by;
            });
            std::vector<double> later; // the sixteenths after beat 1 come `by` later, less `off`
            for (size_t k = 0; k < bounds.size(); ++k)
                later.push_back (k <= 4 ? bounds[k] : bounds[k] + (by - off) / perFrame);
            auto got = stepPitches (l, rate, later, same);
            const bool jump = by > 1.0 / 16.0;
            std::vector<double> expect (want.begin(), want.begin() + 4);
            for (size_t k = 4; k + 1 < want.size(); ++k)
                expect.push_back (jump ? want[k + 1] : want[k]);
            const size_t both = std::min (got.size(), expect.size());
            got.resize (both), expect.resize (both);
            const int n = both >= 12 ? unlike (got, expect) : 1000;
            if (debug)
                std::printf ("debug jump edge %.4f after %+.4f: %zu sixteenths, %d not as expected\n", by, off, both, n);
            wrong += n != 0;
        }
    CHECK (wrong == 0);
}

} // namespace

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: host Nexus.clap OUT_FOLDER\n");
        return 2;
    }
    void* library = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    entry = library ? static_cast<const clap_plugin_entry*> (dlsym (library, "clap_entry")) : nullptr;
    if (entry == nullptr || ! entry->init (argv[1]))
    {
        std::printf ("FAIL cannot load %s\n", argv[1]);
        return 1;
    }
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const std::string folder = argv[2];
    run ("description", testDescription);
    run ("params", testParams);
    run ("state", testState);
    run ("presets", [&] { testPresets (folder); });
    run ("drumvoices", testDrumVoices);
    run ("tuning", testTuning);
    run ("blocks", testBlocks);
    run ("voices", testVoices);
#ifdef NEXUS_SP16
    run ("fourvoices", testFourVoices);
#endif
    run ("mono", testMonoLegato);
    run ("midi", testMidi);
    run ("modulation", testModulation);
    run ("amp", testAmp);
    run ("retrigger", testRetrigger);
    run ("sameframedoublehit", testSameFrameDoubleHit);
    run ("repress", testRepress);
    run ("tables", testTables);
    run ("chiptune", testChiptune);
    run ("edges", testEdges);
    run ("review", testReview);
    run ("third", testThird);
    run ("models", [&] { testModels (folder); });
    run ("modelswitch", testModelSwitch);
    run ("changes", testChanges);
    run ("sleep", testSleep);
#ifndef NEXUS_SP16
    run ("screen", [&] { testScreen (folder); });
    run ("hostwins", testHostWins);
#endif
    run ("playertext", testPlayerText);
    run ("latencytail", testLatencyTail);
    run ("queueflood", testQueueFlood);
    run ("unroutedlfo", testUnroutedLfo);
    run ("jitter", testPositionJitter);
    run ("jumpedge", testJumpEdge);
    entry->deinit();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
