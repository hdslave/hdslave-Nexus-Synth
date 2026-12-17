// The SP-16 edition's cost: loads the unit binary as DriftOS plays it (44.1 kHz, 64-frame callbacks), plays one scene,
// and calls bench_begin() and bench_end() around each process call after a warm-up. Run under qemu-arm with
// tools/qemu-callback-count.c, which counts the guest instructions between the two (tools/bench-sp16.sh).
//   sp16-bench PLUGIN.clap SCENE [RATE]     (RATE: the host's sample rate, default 44100; at 48000 the resampler passes
//                                          the engine's samples as they are, which shows its share)
// Scenes:
//   model:N:V   model N (0..23) with V keys held (Gate, Poly, notes 8), struck before the window
//   strike:N    model N, eight keys struck together inside the window (the note-on callback)
//   worst       the MPC bench's worst case: 6-op FM, unison 8 on one key, every route and assign at 0.2, resonant filter
//   pad         the Wavetable Pad preset, a four-key chord
//   typical     the Saw Lead preset playing a line
//   silent      nothing playing
#include <clap/clap.h>

#include "../src/params.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

extern "C" __attribute__ ((noinline, noclone)) void bench_begin() { asm volatile ("" ::: "memory"); }
extern "C" __attribute__ ((noinline, noclone)) void bench_end() { asm volatile ("" ::: "memory"); }

namespace
{
struct Any { union { clap_event_header header; clap_event_midi midi; clap_event_param_value param; }; };
void param (std::vector<Any>& list, uint32_t id, double v)
{
    Any a {};
    a.param = { { sizeof (clap_event_param_value), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 }, id, nullptr, -1, -1, -1, -1, v };
    list.push_back (a);
}
void midi (std::vector<Any>& list, uint8_t s, uint8_t k, uint8_t v)
{
    Any a {};
    a.midi.header = { sizeof (clap_event_midi), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
    a.midi.data[0] = s, a.midi.data[1] = k, a.midi.data[2] = v;
    list.push_back (a);
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: sp16-bench PLUGIN.clap SCENE\n"); return 2; }
    void* library = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    const auto* entry = library ? static_cast<const clap_plugin_entry*> (dlsym (library, "clap_entry")) : nullptr;
    if (entry == nullptr || ! entry->init (argv[1])) { std::fprintf (stderr, "cannot load %s\n", argv[1]); return 1; }
    static const clap_host host { CLAP_VERSION, nullptr, "sp16-bench", "", "", "1", [] (const clap_host*, const char*) -> const void* { return nullptr; },
                                  [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };
    const auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const clap_plugin* plugin = factory->create_plugin (factory, &host, "com.hdslave.nexus");
    plugin->init (plugin);
    const std::string scene = argv[2];
    const auto* presets = static_cast<const clap_plugin_preset_load*> (plugin->get_extension (plugin, CLAP_EXT_PRESET_LOAD));
    if (scene == "pad") presets->from_location (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "wavetable-pad");
    if (scene == "typical") presets->from_location (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "saw-lead");
    constexpr uint32_t block = 64;
    const double rate = argc > 3 ? std::atof (argv[3]) : 44100.0;
    plugin->activate (plugin, rate, 1, block);
    plugin->start_processing (plugin);

    using namespace nexus::ParamId;
    static const uint8_t chord[] = { 36, 43, 48, 52, 55, 60, 64, 67 };
    std::vector<Any> first, strike;
    int strikeAt = -1;
    if (scene.rfind ("model:", 0) == 0)
    {
        int m = 0, voices = 1;
        std::sscanf (scene.c_str() + 6, "%d:%d", &m, &voices);
        param (first, model, m), param (first, notes, 8);
        for (int i = 0; i < voices && i < 8; ++i) midi (first, 0x90, chord[i], 100);
    }
    else if (scene.rfind ("strike:", 0) == 0)
    {
        param (first, model, std::atoi (scene.c_str() + 7)), param (first, notes, 8);
        for (int i = 0; i < 8; ++i) midi (strike, 0x90, chord[i], 100);
        strikeAt = 20;
    }
    else if (scene == "worst")
    {
        param (first, model, 2), param (first, notes, 1), param (first, unison, 8), param (first, detune, 0.3), param (first, resonance, 0.8),
            param (first, cutoff, 0.5), param (first, ampMode, nexus::Amp::drone);
        for (int s = 0; s < 4; ++s)
            for (int t = 0; t < 4; ++t) param (first, route (s, t), 0.2), param (first, assign (s, t), 0.2);
        param (first, velTimbre, 0.2), param (first, lfo1PerVoice, 1), param (first, lfo2PerVoice, 1);
        midi (first, 0x90, 48, 110);
    }
    else if (scene == "pad")
        for (int k : { 60, 64, 67, 71 }) midi (first, 0x90, (uint8_t) k, 100);
    else if (scene != "typical" && scene != "silent") { std::fprintf (stderr, "unknown scene %s\n", scene.c_str()); return 2; }

    clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
    std::vector<float> l (block), r (block);
    float* channels[2] = { l.data(), r.data() };
    clap_audio_buffer buffer { channels, nullptr, 2, 0, 0 };
    constexpr int warm = 48, measured = 344; // 0.5 s measured
    double energy = 0.0;
    for (int b = 0; b < warm + measured; ++b)
    {
        std::vector<Any> list;
        if (b == 0) list = first;
        if (b == warm + strikeAt) list = strike;
        if (scene == "typical" && b % 172 == 0)
        {
            static const uint8_t line[] = { 57, 60, 64, 69, 67, 64, 62, 60 };
            midi (list, 0x80, line[(b / 172 + 7) % 8], 0), midi (list, 0x90, line[(b / 172) % 8], 100);
        }
        clap_input_events in { &list, [] (const clap_input_events* e) { return (uint32_t) static_cast<std::vector<Any>*> (e->ctx)->size(); },
                               [] (const clap_input_events* e, uint32_t i) -> const clap_event_header* {
                                   return &(*static_cast<std::vector<Any>*> (e->ctx))[i].header;
                               } };
        clap_process p {};
        p.frames_count = block;
        p.steady_time = (int64_t) b * block;
        p.audio_outputs = &buffer;
        p.audio_outputs_count = 1;
        p.in_events = &in;
        p.out_events = &out;
        if (b >= warm) bench_begin();
        plugin->process (plugin, &p);
        if (b >= warm) bench_end();
        for (uint32_t i = 0; i < block; ++i) energy += (double) l[i] * l[i] + (double) r[i] * r[i];
    }
    std::printf ("%s rms %.4f\n", scene.c_str(), std::sqrt (energy / (2.0 * (warm + measured) * block)));
    plugin->stop_processing (plugin);
    plugin->deactivate (plugin);
    plugin->destroy (plugin);
    entry->deinit();
    return 0;
}
