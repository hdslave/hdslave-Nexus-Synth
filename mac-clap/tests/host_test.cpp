#include <clap/clap.h>
#include "state_rescan.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

extern "C"
{
typedef struct hdslave_desktop_debug_api
{
    uint32_t version;
    bool (*ui_open) (const clap_plugin_t* plugin);
    void (*ui_close) (const clap_plugin_t* plugin);
    const uint32_t* (*ui_render) (const clap_plugin_t* plugin, int w, int h, int scale, int* physW, int* physH);
    void (*ui_mouse) (const clap_plugin_t* plugin, int kind, float x, float y, int button, uint32_t mods, float delta, int clicks);
    int (*preset_count) (const clap_plugin_t* plugin);
    bool (*preset_load) (const clap_plugin_t* plugin, int index);
    double (*ms_per_full_render) (const clap_plugin_t* plugin, int w, int h, int scale);
    void (*panel_set) (const clap_plugin_t* plugin, clap_id id, double value);
} hdslave_desktop_debug_api_t;
}

namespace
{
constexpr uint64_t kHostCanary = 0x4844534C5544494Full;

struct StrictHostCtx
{
    uint64_t canary = kHostCanary;
    const clap_host_t* expectedHost = nullptr;
    int badHostCalls = 0;
    int paramRescans = 0;
    int flushRequests = 0;
    int presetLoadedCalls = 0;
    int stateDirtyCalls = 0;
    int callbackRequests = 0;
    clap_id openGesture = CLAP_INVALID_ID;
    uint32_t lastOutTime = 0;
    int bareParamValues = 0;
    int outParamValues = 0;
};

void checkHostPtr (const clap_host_t* h, const char* fn)
{
    if (!h || !h->host_data)
    {
        std::fprintf (stderr, "FAIL: %s called with null host/host_data!\n", fn);
        std::abort();
    }
    auto* ctx = static_cast<StrictHostCtx*> (h->host_data);
    if (ctx->canary != kHostCanary || h != ctx->expectedHost)
    {
        std::fprintf (stderr, "FAIL: %s called with WRONG clap_host pointer (proxy leak — causes FL Studio crash)!\n", fn);
        std::abort();
    }
}

void CLAP_ABI hParamsRescan (const clap_host_t* h, clap_param_rescan_flags)
{
    checkHostPtr (h, "host_params.rescan");
    ++static_cast<StrictHostCtx*> (h->host_data)->paramRescans;
}
void CLAP_ABI hParamsClear (const clap_host_t* h, clap_id, clap_param_clear_flags)
{
    checkHostPtr (h, "host_params.clear");
}
void CLAP_ABI hParamsFlush (const clap_host_t* h)
{
    checkHostPtr (h, "host_params.request_flush");
    ++static_cast<StrictHostCtx*> (h->host_data)->flushRequests;
}
const clap_host_params_t kHostParams { hParamsRescan, hParamsClear, hParamsFlush };

void CLAP_ABI hPresetError (const clap_host_t* h, uint32_t, const char* loc, const char* key, int32_t, const char*)
{
    checkHostPtr (h, "host_preset_load.on_error");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.on_error received NULL string!\n");
        std::abort();
    }
}
void CLAP_ABI hPresetLoaded (const clap_host_t* h, uint32_t, const char* loc, const char* key)
{
    checkHostPtr (h, "host_preset_load.loaded");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.loaded received NULL location/key (crashes FL Studio)!\n");
        std::abort();
    }
    ++static_cast<StrictHostCtx*> (h->host_data)->presetLoadedCalls;
}
const clap_host_preset_load_t kHostPresetLoad { hPresetError, hPresetLoaded };

void CLAP_ABI hStateDirty (const clap_host_t* h)
{
    checkHostPtr (h, "host_state.mark_dirty");
    ++static_cast<StrictHostCtx*> (h->host_data)->stateDirtyCalls;
}
const clap_host_state_t kHostState { hStateDirty };

const void* CLAP_ABI hostGetExtension (const clap_host_t* h, const char* id)
{
    checkHostPtr (h, "host.get_extension");
    if (!id) return nullptr;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &kHostParams;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &kHostPresetLoad;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &kHostState;
    return nullptr;
}
void CLAP_ABI hostRequestRestart (const clap_host_t* h) { checkHostPtr (h, "host.request_restart"); }
void CLAP_ABI hostRequestProcess (const clap_host_t* h) { checkHostPtr (h, "host.request_process"); }
void CLAP_ABI hostRequestCallback (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_callback");
    ++static_cast<StrictHostCtx*> (h->host_data)->callbackRequests;
}

uint32_t CLAP_ABI emptyInSize (const clap_input_events_t*) { return 0; }
const clap_event_header_t* CLAP_ABI emptyInGet (const clap_input_events_t*, uint32_t) { return nullptr; }
bool CLAP_ABI strictOutPush (const clap_output_events_t* list, const clap_event_header_t* h)
{
    auto* ctx = static_cast<StrictHostCtx*> (list->ctx);
    if (!ctx || !h) return false;
    if (h->time < ctx->lastOutTime)
    {
        std::fprintf (stderr, "FAIL: out_events non-monotonic time (%u < %u)!\n", h->time, ctx->lastOutTime);
        std::abort();
    }
    ctx->lastOutTime = h->time;
    if (h->space_id == CLAP_CORE_EVENT_SPACE_ID)
    {
        if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
            ctx->openGesture = reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id;
        else if (h->type == CLAP_EVENT_PARAM_GESTURE_END)
            ctx->openGesture = CLAP_INVALID_ID;
        else if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            ++ctx->outParamValues;
            const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (ctx->openGesture != pv->param_id)
            {
                ++ctx->bareParamValues;
                std::fprintf (stderr, "FAIL: bare CLAP_EVENT_PARAM_VALUE without gesture (id=%u)!\n", pv->param_id);
                std::abort();
            }
        }
    }
    return true;
}

struct MemStream
{
    std::vector<uint8_t> data;
    size_t readPos = 0;

    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        const auto* b = static_cast<const uint8_t*> (buf);
        self->data.insert (self->data.end(), b, b + size);
        return int64_t (size);
    }

    static int64_t CLAP_ABI read (const clap_istream_t* s, void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        size_t avail = (self->readPos < self->data.size()) ? (self->data.size() - self->readPos) : 0;
        size_t n = avail < size ? avail : size_t (size);
        if (n > 0)
        {
            std::memcpy (buf, self->data.data() + self->readPos, n);
            self->readPos += n;
        }
        return int64_t (n);
    }
};

void writePpm (const std::string& path, const uint32_t* argb, int w, int h)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (!f) return;
    std::fprintf (f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row (size_t (w) * 3);
    for (int y = 0; y < h; ++y)
    {
        const uint32_t* src = argb + size_t (y) * size_t (w);
        for (int x = 0; x < w; ++x)
        {
            const uint32_t p = src[x];
            row[size_t (x) * 3 + 0] = uint8_t ((p >> 16) & 0xFFu);
            row[size_t (x) * 3 + 1] = uint8_t ((p >> 8) & 0xFFu);
            row[size_t (x) * 3 + 2] = uint8_t (p & 0xFFu);
        }
        std::fwrite (row.data(), 1, row.size(), f);
    }
    std::fclose (f);
}

std::string resolveBinaryPath (const std::string& clapPath, std::string& baseOut)
{
    size_t slash = clapPath.find_last_of ("/\\");
    std::string base = (slash == std::string::npos) ? clapPath : clapPath.substr (slash + 1);
    if (base.size() > 5 && base.substr (base.size() - 5) == ".clap")
        base = base.substr (0, base.size() - 5);
    baseOut = base;
#ifdef __APPLE__
    return clapPath + "/Contents/MacOS/" + base;
#else
    return clapPath;
#endif
}

// Two notes of one key told apart by id (0.1.10, as in tests/host.cpp's testThird): the older note's off or choke
// leaves the newer one playing, the newer one's ends the key, an off with id -1 ends the key. Each case is a fresh
// instance driven through the desktop wrapper at 48 kHz in 256-frame blocks; the level is read over the last 4,800
// frames of 24,000. Returns false, with the levels, when a case is wrong.
struct NoteIdCue
{
    uint32_t at;
    uint16_t type; // a CLAP event type
    int16_t key;
    int32_t id;
    clap_id param;
    double value;
};

struct CueList
{
    std::vector<const clap_event_header_t*> list;
    static uint32_t CLAP_ABI size (const clap_input_events_t* l) { return uint32_t (static_cast<CueList*> (l->ctx)->list.size()); }
    static const clap_event_header_t* CLAP_ABI get (const clap_input_events_t* l, uint32_t i)
    {
        return static_cast<CueList*> (l->ctx)->list[i];
    }
};

double noteIdLevel (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id, const std::vector<NoteIdCue>& cues)
{
    const clap_plugin_t* plug = factory->create_plugin (factory, host, id);
    if (!plug || !plug->init (plug)) return -1.0;
    double level = -1.0;
    if (plug->activate (plug, 48000.0, 1, 256) && plug->start_processing (plug))
    {
        std::vector<clap_event_note_t> notes (cues.size());
        std::vector<clap_event_param_value_t> values (cues.size());
        float outL[256] {}, outR[256] {};
        float* outPtrs[2] = { outL, outR };
        clap_audio_buffer_t outBuf { outPtrs, nullptr, 2, 0, 0 };
        StrictHostCtx sink {};
        clap_output_events_t outEv { &sink, strictOutPush };
        double sum = 0.0;
        for (uint32_t start = 0; start < 24000; start += 256)
        {
            CueList in;
            for (size_t c = 0; c < cues.size(); ++c)
            {
                const NoteIdCue& q = cues[c];
                if (q.at < start || q.at >= start + 256) continue;
                const uint32_t t = q.at - start;
                if (q.type == CLAP_EVENT_PARAM_VALUE)
                {
                    values[c] = {};
                    values[c].header = { sizeof (clap_event_param_value_t), t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                    values[c].param_id = q.param;
                    values[c].note_id = -1, values[c].port_index = -1, values[c].channel = -1, values[c].key = -1;
                    values[c].value = q.value;
                    in.list.push_back (&values[c].header);
                }
                else
                {
                    notes[c] = {};
                    notes[c].header = { sizeof (clap_event_note_t), t, CLAP_CORE_EVENT_SPACE_ID, q.type, 0 };
                    notes[c].note_id = q.id, notes[c].port_index = 0, notes[c].channel = 0, notes[c].key = q.key;
                    notes[c].velocity = 1.0;
                    in.list.push_back (&notes[c].header);
                }
            }
            clap_input_events_t inEv { &in, CueList::size, CueList::get };
            sink.lastOutTime = 0;
            clap_process_t proc {};
            proc.steady_time = int64_t (start);
            proc.frames_count = 256;
            proc.audio_outputs = &outBuf;
            proc.audio_outputs_count = 1;
            proc.in_events = &inEv;
            proc.out_events = &outEv;
            plug->process (plug, &proc);
            if (start >= 19200)
                for (int i = 0; i < 256 && start + uint32_t (i) < 24000; ++i)
                    sum += double (outL[i]) * outL[i];
        }
        level = std::sqrt (sum / 4800.0);
        plug->stop_processing (plug);
        plug->deactivate (plug);
    }
    plug->destroy (plug);
    return level;
}

bool testNoteIds (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id, const clap_plugin_t* probe)
{
    const auto* params = static_cast<const clap_plugin_params_t*> (probe->get_extension (probe, CLAP_EXT_PARAMS));
    auto find = [&] (const char* name) -> clap_id {
        for (uint32_t i = 0; params && i < params->count (probe); ++i)
        {
            clap_param_info_t info {};
            if (params->get_info (probe, i, &info) && std::strcmp (info.name, name) == 0) return info.id;
        }
        return CLAP_INVALID_ID;
    };
    // The MPC test's plain sine: FM 2-Op (model 10), no timbre, drone, Env 1 with no attack, full sustain, no release.
    const std::vector<std::pair<const char*, double>> patch = { { "Model", 10 }, { "Timbre", 0 }, { "Morph", 0.5 }, { "Amp", 3 },
                                                                { "Env1 Sustain", 1 }, { "Env1 Attack", 0 }, { "Env1 Release", 0 } };
    std::vector<NoteIdCue> base;
    for (const auto& [name, value] : patch)
    {
        const clap_id pid = find (name);
        if (pid == CLAP_INVALID_ID)
        {
            std::fprintf (stderr, "FAIL: note-id test: no parameter named %s\n", name);
            return false;
        }
        base.push_back ({ 0, CLAP_EVENT_PARAM_VALUE, -1, -1, pid, value });
    }
    base.push_back ({ 0, CLAP_EVENT_NOTE_ON, 60, 10, CLAP_INVALID_ID, 0 });
    base.push_back ({ 480, CLAP_EVENT_NOTE_ON, 60, 11, CLAP_INVALID_ID, 0 });
    auto level = [&] (std::vector<NoteIdCue> ends) {
        std::vector<NoteIdCue> c = base;
        c.insert (c.end(), ends.begin(), ends.end());
        return noteIdLevel (factory, host, id, c);
    };
    const double older = level ({ { 960, CLAP_EVENT_NOTE_OFF, 60, 10, CLAP_INVALID_ID, 0 } });
    const double both = level ({ { 960, CLAP_EVENT_NOTE_OFF, 60, 10, CLAP_INVALID_ID, 0 }, { 1440, CLAP_EVENT_NOTE_OFF, 60, 11, CLAP_INVALID_ID, 0 } });
    const double plain = level ({ { 960, CLAP_EVENT_NOTE_OFF, 60, -1, CLAP_INVALID_ID, 0 } });
    const double olderChoke = level ({ { 960, CLAP_EVENT_NOTE_CHOKE, 60, 10, CLAP_INVALID_ID, 0 } });
    const double newerChoke = level ({ { 960, CLAP_EVENT_NOTE_CHOKE, 60, 11, CLAP_INVALID_ID, 0 } });
    if (older > 0.01 && both >= 0.0 && both < 1e-4 && plain >= 0.0 && plain < 1e-4 && olderChoke > 0.01 && newerChoke >= 0.0
        && newerChoke < 1e-4)
        return true;
    std::fprintf (stderr, "FAIL: note ids: older off %.6f, both offs %.6f, off id -1 %.6f, older choke %.6f, newer choke %.6f\n",
                  older, both, plain, olderChoke, newerChoke);
    return false;
}

// The host's own value stands. A panel edit, or a mapped controller, and a value the host sets later in the same block for
// that parameter: the plug-in ends on the host's, so the host must not be told the older one (its knob and readout would
// stay on it). A value set no later than the edit, or another parameter's, leaves the report as it was.
bool testHostValueStands (const clap_plugin_factory_t* factory, const char* pluginId)
{
    bool ok = true;
    auto check = [&] (bool c, const char* what) {
        if (!c) std::fprintf (stderr, "FAIL: the host's value stands: %s\n", what), ok = false;
    };
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;
    const clap_plugin_t* plug = factory->create_plugin (factory, &host, pluginId);
    if (!plug || !plug->init (plug)) return false;
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    if (!params || !state || !dbg || dbg->version < 2 || !plug->activate (plug, 48000.0, 1, 512) || !plug->start_processing (plug)) return false;

    // One block: the host's events in, what it is told out.
    union Any { clap_event_header_t header; clap_event_param_value_t param; clap_event_midi_t midi; };
    std::vector<Any> events;
    struct Told
    {
        std::vector<std::pair<clap_id, double>> values;
        int open = 0;
        bool unpaired = false;
        static bool CLAP_ABI push (const clap_output_events_t* l, const clap_event_header_t* h)
        {
            auto* t = static_cast<Told*> (l->ctx);
            if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
            if (h->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* v = reinterpret_cast<const clap_event_param_value_t*> (h);
                t->values.push_back ({ v->param_id, v->value });
            }
            t->open += (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) - (h->type == CLAP_EVENT_PARAM_GESTURE_END);
            t->unpaired |= t->open < 0 || t->open > 1;
            return true;
        }
    } told;
    auto param = [&] (uint32_t time, clap_id id, double v) {
        Any a;
        std::memset (&a, 0, sizeof (a));
        a.param.header = { sizeof (clap_event_param_value_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        a.param.param_id = id;
        a.param.note_id = a.param.port_index = a.param.channel = a.param.key = -1;
        a.param.value = v;
        events.push_back (a);
    };
    constexpr uint8_t cc = 20; // no plug-in here has a use of its own for it
    auto controller = [&] (uint32_t time, uint8_t v) {
        Any a;
        std::memset (&a, 0, sizeof (a));
        a.midi.header = { sizeof (clap_event_midi_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        a.midi.data[0] = 0xb0, a.midi.data[1] = cc, a.midi.data[2] = v;
        events.push_back (a);
    };
    auto block = [&] {
        float l[256] {}, r[256] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
        const clap_input_events_t in { &events,
            [] (const clap_input_events_t* e) { return (uint32_t) static_cast<const std::vector<Any>*> (e->ctx)->size(); },
            [] (const clap_input_events_t* e, uint32_t i) { return &(*static_cast<const std::vector<Any>*> (e->ctx))[i].header; } };
        const clap_output_events_t out { &told, Told::push };
        told.values.clear();
        clap_process_t proc {};
        proc.frames_count = 256;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = &in;
        proc.out_events = &out;
        plug->process (plug, &proc);
        events.clear();
        check (told.open == 0 && !told.unpaired, "a gesture left open");
    };
    auto value = [&] (clap_id id) { double v = -1.0; params->get_value (plug, id, &v); return v; };
    auto toldOf = [&] (clap_id id) { int n = 0; for (const auto& v : told.values) n += v.first == id; return n; };

    // Two continuous parameters: `a`, which the panel edits, and `b`.
    std::vector<clap_param_info_t> knobs;
    for (uint32_t i = 0; i < params->count (plug); ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info) && (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0
            && (info.flags & (CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_READONLY | CLAP_PARAM_IS_HIDDEN)) == 0)
            knobs.push_back (info);
    }
    if (knobs.size() < 2) return false;
    const clap_param_info_t a = knobs[0], b = knobs[1];
    bool high = false;
    auto edit = [&] { high = !high; dbg->panel_set (plug, a.id, high ? a.max_value : a.min_value); };
    auto mid = [&] (const clap_param_info_t& p, double at) { return p.min_value + at * (p.max_value - p.min_value); };
    auto is = [&] (const clap_param_info_t& p, double v) { return std::fabs (value (p.id) - v) <= 1.0e-6 * (p.max_value - p.min_value); };
    auto lastIsValue = [&] { return !told.values.empty() && std::fabs (told.values.back().second - value (a.id)) <= 1.0e-6 * (a.max_value - a.min_value); };

    edit();
    param (100, a.id, mid (a, 0.4));
    block();
    check (is (a, mid (a, 0.4)) && toldOf (a.id) == 0, "a panel edit, then the host's value in the block");
    edit();
    param (100, b.id, mid (b, 0.4));
    block();
    check (is (b, mid (b, 0.4)) && toldOf (a.id) > 0 && lastIsValue(), "a panel edit, and the host's value of another parameter");
    edit();
    param (0, a.id, mid (a, 0.4));
    block();
    check (toldOf (a.id) == 0 ? is (a, mid (a, 0.4)) : lastIsValue(), "a panel edit, and the host's value on the first frame");

    // A controller mapped to `a`, as a saved project holds it: the last 128 words of the desktop state.
    MemStream saved;
    clap_ostream_t os { &saved, MemStream::write };
    check (state->save (plug, &os) && saved.data.size() > 512, "state save");
    if (saved.data.size() <= 512) return false;
    const uint32_t target = a.id;
    std::memcpy (saved.data.data() + saved.data.size() - 512 + 4 * cc, &target, 4);
    clap_istream_t is2 { &saved, MemStream::read };
    check (state->load (plug, &is2), "state load");
    block();
    controller (10, 127);
    param (100, a.id, mid (a, 0.4));
    block();
    check (is (a, mid (a, 0.4)) && toldOf (a.id) == 0, "a controller, then the host's value in the block");
    param (100, a.id, mid (a, 0.4));
    controller (200, 127);
    block();
    check (is (a, a.max_value) && toldOf (a.id) == 1 && lastIsValue(), "the host's value, then a controller in the block");
    controller (10, 0);
    param (100, b.id, mid (b, 0.6));
    block();
    check (is (a, a.min_value) && toldOf (a.id) == 1 && lastIsValue(), "a controller, and the host's value of another parameter");

    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    if (ok) std::printf ("ok    the host is not told an older panel or controller value over its own\n");
    return ok;
}

// The fixes to the vendored models' table lookups (third_party/eurorack/NOTES.md) are in this build too: it compiles the
// same sources. Without them Wave Terrain steps by half of full scale, and Wavetable and Waveshaping end this process.
// A pressure that is not a number, which would reach the same lookups, is no pressure.
bool testModelLookups (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id)
{
    enum : clap_id { model = 0, frequency = 1, harmonics = 2, timbre = 3, morph = 4, auxMix = 8, lfo1Shape = 37, lfo1Rate = 38,
                     lfo1ToPitch = 62, lfo1ToHarm = 64, lfo1ToMorph = 68, source1 = 94, dest1 = 98, s1ToD1 = 102 };
    auto play = [&] (const std::vector<std::pair<clap_id, double>>& patch, const std::vector<int>& keys, double seconds, uint32_t every, bool pressure) {
        std::vector<float> left;
        const clap_plugin_t* plug = factory->create_plugin (factory, host, id);
        if (!plug || !plug->init (plug) || !plug->activate (plug, 48000.0, 1, 512) || !plug->start_processing (plug)) return left;
        float l[512] {}, r[512] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
        StrictHostCtx sink {};
        clap_output_events_t out { &sink, strictOutPush };
        uint32_t x = 1;
        int last = -1;
        for (uint32_t block = 0; block * 512.0 < seconds * 48000.0; ++block)
        {
            std::vector<clap_event_param_value_t> values;
            std::vector<clap_event_note_t> notes;
            clap_event_note_expression_t bad {};
            auto note = [&] (uint16_t type, int key) {
                clap_event_note_t n {};
                n.header = { sizeof (n), 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
                n.note_id = -1, n.key = int16_t (key), n.velocity = 0.8;
                notes.push_back (n);
            };
            if (block == 0)
                for (const auto& [param, value] : patch)
                {
                    clap_event_param_value_t v {};
                    v.header = { sizeof (v), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
                    v.param_id = param, v.note_id = v.port_index = v.channel = v.key = -1, v.value = value;
                    values.push_back (v);
                }
            if (every == 0 && block == 0)
                for (int key : keys) note (CLAP_EVENT_NOTE_ON, key);
            else if (every != 0 && block % every == 0) // a new note each `every` blocks, over five octaves
            {
                if (last >= 0) note (CLAP_EVENT_NOTE_OFF, last);
                x = x * 1664525u + 1013904223u;
                note (CLAP_EVENT_NOTE_ON, last = 36 + int ((x >> 16) % 64u));
            }
            CueList in;
            for (const auto& v : values) in.list.push_back (&v.header);
            for (const auto& n : notes) in.list.push_back (&n.header);
            if (pressure && block == 10)
            {
                bad.header = { sizeof (bad), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_EXPRESSION, 0 };
                bad.expression_id = CLAP_NOTE_EXPRESSION_PRESSURE, bad.note_id = -1, bad.key = int16_t (keys[0]), bad.value = std::nan ("");
                in.list.push_back (&bad.header);
            }
            clap_input_events_t inEv { &in, CueList::size, CueList::get };
            sink.lastOutTime = 0;
            clap_process_t proc {};
            proc.steady_time = int64_t (block) * 512;
            proc.frames_count = 512;
            proc.audio_outputs = &buffer;
            proc.audio_outputs_count = 1;
            proc.in_events = &inEv;
            proc.out_events = &out;
            plug->process (plug, &proc);
            left.insert (left.end(), l, l + 512);
        }
        plug->stop_processing (plug);
        plug->deactivate (plug);
        plug->destroy (plug);
        return left;
    };
    auto rate = [] (double hz) { return std::cbrt (hz / 40.0); };
    auto sounds = [] (const std::vector<float>& x) {
        double sum = 0.0;
        for (float v : x) sum += double (v) * v;
        return !x.empty() && std::isfinite (sum) && std::sqrt (sum / double (x.size())) > 1e-3;
    };
    int wrong = 0;
    auto check = [&] (bool c, const char* what) {
        if (!c) std::fprintf (stderr, "FAIL: model lookups: %s\n", what), ++wrong;
        std::fflush (stderr);
    };
    for (double hz : { 3.0, 8.64, 20.0 })
    {
        const auto x = play ({ { model, 5 }, { timbre, 1 }, { morph, 0.5 }, { harmonics, 0.7 }, { lfo1Shape, 2 }, { lfo1Rate, rate (hz) }, { lfo1ToPitch, 1 } },
                             { 60, 72, 84, 96 }, 6.0, 0, false);
        double step = 0.0;
        for (size_t i = 1; i < x.size(); ++i) step = std::max (step, double (std::fabs (x[i] - x[i - 1])));
        check (sounds (x) && step < 0.4, "Wave Terrain steps as its path leaves the terrain");
    }
    const std::vector<std::pair<clap_id, double>> pressed { { model, 8 }, { source1, 8 }, { dest1, 3 }, { s1ToD1, 1 } };
    check (sounds (play (pressed, { 60 }, 0.5, 0, true)) && play (pressed, { 60 }, 0.5, 0, true) == play (pressed, { 60 }, 0.5, 0, false),
           "a pressure that is not a number changes the sound");
    check (sounds (play ({ { model, 13 }, { harmonics, 0.5 }, { timbre, 1 }, { morph, 1 }, { lfo1Rate, rate (8.64) }, { lfo1ToHarm, 1 }, { lfo1ToMorph, 1 } },
                         {}, 40.0, 24, false)), "Wavetable at the last row and column");
    for (int shape : { 2, 3, 4 })
        check (sounds (play ({ { model, 9 }, { harmonics, 1 }, { timbre, 1 }, { frequency, -48 }, { lfo1Shape, double (shape) }, { lfo1Rate, rate (20.0) }, { lfo1ToMorph, 1 } },
                             { 0, 12, 24, 36 }, 4.0, 0, false)), "Waveshaping at a few hertz, MORPH moving fast");
    if (wrong == 0) std::printf ("ok    the models stay inside their tables\n");
    return wrong == 0;
}

// What the next two tests play: values, notes (id: the key) and controllers (id: the number), each at its frame.
struct PlayCue { uint32_t time; uint16_t type; clap_id id; double value; };

// The left channel of `frames` samples at 48 kHz: the preset `from` (or none), the cues, and at `at` the preset `to` (or none).
std::vector<float> playCues (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id, const std::vector<PlayCue>& cues, uint32_t frames,
                             uint32_t size = 512, const char* from = nullptr, const char* to = nullptr, uint32_t at = 0)
{
    std::vector<float> left;
    const clap_plugin_t* plug = factory->create_plugin (factory, host, id);
    if (!plug || !plug->init (plug)) return left;
    const auto* presets = static_cast<const clap_plugin_preset_load_t*> (plug->get_extension (plug, CLAP_EXT_PRESET_LOAD));
    auto load = [&] (const char* key) { return presets && presets->from_location (plug, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key); };
    if ((from && !load (from)) || !plug->activate (plug, 48000.0, 1, 512) || !plug->start_processing (plug)) return left;
    union Any { clap_event_header_t header; clap_event_param_value_t param; clap_event_note_t note; clap_event_midi_t midi; };
    float l[512] {}, r[512] {};
    float* outs[2] = { l, r };
    clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
    StrictHostCtx sink {};
    const clap_output_events_t out { &sink, strictOutPush };
    for (uint32_t start = 0; start < frames;)
    {
        if (to && start == at && !load (to)) return {};
        const uint32_t count = std::min (size, (to && start < at ? at : frames) - start);
        std::vector<Any> events;
        for (const auto& c : cues)
        {
            if (c.time < start || c.time >= start + count) continue;
            Any a;
            std::memset (&a, 0, sizeof (a));
            const uint32_t bytes = c.type == CLAP_EVENT_PARAM_VALUE ? sizeof (a.param) : c.type == CLAP_EVENT_MIDI ? sizeof (a.midi) : sizeof (a.note);
            a.header = { bytes, c.time - start, CLAP_CORE_EVENT_SPACE_ID, c.type, 0 };
            if (c.type == CLAP_EVENT_PARAM_VALUE)
                a.param.param_id = c.id, a.param.note_id = a.param.port_index = a.param.channel = a.param.key = -1, a.param.value = c.value;
            else if (c.type == CLAP_EVENT_MIDI)
                a.midi.data[0] = 0xb0, a.midi.data[1] = uint8_t (c.id), a.midi.data[2] = uint8_t (c.value);
            else
                a.note.note_id = -1, a.note.key = int16_t (c.id), a.note.velocity = c.value;
            events.push_back (a);
        }
        const clap_input_events_t in { &events,
            [] (const clap_input_events_t* e) { return (uint32_t) static_cast<const std::vector<Any>*> (e->ctx)->size(); },
            [] (const clap_input_events_t* e, uint32_t i) { return &(*static_cast<const std::vector<Any>*> (e->ctx))[i].header; } };
        sink.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = int64_t (start);
        proc.frames_count = count;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = &in;
        proc.out_events = &out;
        plug->process (plug, &proc);
        left.insert (left.end(), l, l + count);
        start += count;
    }
    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    return left;
}

// A new model, preset, filter mode or amp mode under held keys: the output goes over smoothly. It cut from the old sound to
// the new within a sample, a click. The largest step in the 600 samples after the change is held against the sound's own.
bool testSoundChanges (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id)
{
    enum : clap_id { model = 0, ampMode = 9, filterMode = 22, cutoff = 23, resonance = 24 };
    constexpr uint16_t value = CLAP_EVENT_PARAM_VALUE, on = CLAP_EVENT_NOTE_ON, off = CLAP_EVENT_NOTE_OFF;
    constexpr uint32_t at = 38400;
    int wrong = 0, count = 0;
    auto check = [&] (bool c, const std::string& what) {
        ++count;
        if (!c) std::fprintf (stderr, "FAIL: a change under held keys: %s\n", what.c_str()), ++wrong;
    };
    auto clicks = [&] (const std::string& name, const char* from, const char* to, std::vector<PlayCue> cues, const std::vector<int>& keys) {
        for (int key : keys) cues.push_back ({ 128, on, clap_id (key), 0.8 });
        const auto x = playCues (factory, host, id, cues, at + 9600, 512, from, to, at);
        auto step = [&] (size_t b, size_t e) { double d = 0.0; for (size_t i = b + 1; i < e; ++i) d = std::max (d, double (std::fabs (x[i] - x[i - 1]))); return d; };
        if (x.size() != at + 9600) { check (false, name + ": not played"); return; }
        const double change = step (at - 1, at + 600), own = std::max (step (0, at), step (at + 600, x.size()));
        check (own > 0.0 && (change <= 0.02 || change <= 2.6 * own), name + ": a step of " + std::to_string (change / std::max (own, 1e-9)) + " times the sound's own");
    };
    for (int m = 0; m < 24; ++m)
        for (int further : { 5, 11 })
            clicks ("model " + std::to_string (m) + " to " + std::to_string ((m + further) % 24), nullptr, nullptr,
                    { { 0, value, model, double (m) }, { at, value, model, double ((m + further) % 24) } }, { 48, 55, 64 });
    for (const char* from : { "filter-bass", "drawbar-organ" })
    {
        for (const char* to : { "fm-bells", "wavetable-pad", "saw-lead" }) clicks (std::string (from) + " to " + to, from, to, {}, { 48 });
        for (int key : { 36, 43 })
            for (int mode = 0; mode < 4; ++mode)
            {
                const std::string name = std::string (from) + ", key " + std::to_string (key);
                if (mode < 3) clicks (name + ", filter " + std::to_string (mode), from, nullptr, { { at, value, filterMode, double (mode) } }, { key });
                clicks (name + ", amp " + std::to_string (mode), from, nullptr, { { at, value, ampMode, double (mode) } }, { key });
            }
    }
    // The same at any block size, with changes on one frame and before the last one is through.
    const std::vector<PlayCue> busy { { 0, value, model, 6 }, { 0, value, cutoff, 0.5 }, { 0, value, resonance, 0.6 }, { 100, on, 48, 0.8 }, { 100, on, 55, 0.8 },
        { 9001, value, model, 13 }, { 9001, value, filterMode, 1 }, { 9040, value, model, 8 }, { 9100, value, filterMode, 2 }, { 9101, value, ampMode, 3 },
        { 14000, value, model, 2 }, { 14003, on, 60, 0.8 }, { 20000, value, model, 21 }, { 20001, off, 48, 0 }, { 20001, off, 55, 0 }, { 20001, off, 60, 0 } };
    const auto whole = playCues (factory, host, id, busy, 24000);
    for (uint32_t size : { 1u, 37u }) check (whole.size() == 24000 && playCues (factory, host, id, busy, 24000, size) == whole, "another sound at another block size");
    // Nothing of the old sound stays behind: a change under a sounding voice, All Sound Off, and silence follows.
    const auto stopped = playCues (factory, host, id, { { 0, value, model, 8 }, { 0, on, 48, 0.8 }, { 9600, value, model, 21 }, { 9650, CLAP_EVENT_MIDI, 120, 0 } }, 24000);
    check (stopped.size() == 24000 && std::any_of (stopped.begin() + 4800, stopped.begin() + 9600, [] (float x) { return std::fabs (x) > 0.01f; })
               && std::all_of (stopped.begin() + 12000, stopped.end(), [] (float x) { return x == 0.0f; }), "something stays after All Sound Off");
    if (wrong == 0) std::printf ("ok    models, presets, filter and amp modes change under held keys without a click (%d checks)\n", count);
    return wrong == 0;
}

// A key let go and pressed again in the frame of its strike is down: on, off, on holds the note until its next off, in every
// voice mode and under the pedal. On, on, off and on, off end it.
bool testRepress (const clap_plugin_factory_t* factory, const clap_host_t* host, const char* id)
{
    enum : clap_id { model = 0, lpgDecay = 11, voiceMode = 13, env1Release = 30 };
    constexpr uint16_t value = CLAP_EVENT_PARAM_VALUE;
    const PlayCue on { 0, CLAP_EVENT_NOTE_ON, 60, 1.0 }, off { 0, CLAP_EVENT_NOTE_OFF, 60, 0.0 }, end { 24000, CLAP_EVENT_NOTE_OFF, 60, 0.0 };
    const PlayCue down { 0, CLAP_EVENT_MIDI, 64, 127 }, up { 12000, CLAP_EVENT_MIDI, 64, 0 };
    int wrong = 0;
    for (int mode = 0; mode < 3; ++mode)
    {
        auto play = [&] (std::vector<PlayCue> cues) {
            cues.insert (cues.begin(), { { 0, value, model, 10 }, { 0, value, voiceMode, double (mode) }, { 0, value, env1Release, 0 }, { 0, value, lpgDecay, 0 } });
            return playCues (factory, host, id, cues, 48000);
        };
        auto check = [&] (bool c, const char* what) { if (!c) std::fprintf (stderr, "FAIL: a key pressed again, voice mode %d: %s\n", mode, what), ++wrong; };
        auto level = [] (const std::vector<float>& x, size_t b, size_t e) { double sum = 0.0; for (size_t i = b; i < e && i < x.size(); ++i) sum += double (x[i]) * x[i]; return std::sqrt (sum / double (e - b)); };
        const auto held = play ({ on, end }), tap = play ({ on, off });
        check (level (held, 12000, 24000) > 0.02 && level (held, 36000, 48000) < 1e-4, "a held note");
        check (level (tap, 0, 2400) > 1e-3 && level (tap, 12000, 24000) < 1e-3, "a tap");
        check (play ({ on, off, on, end }) == held, "on, off, on does not hold");
        check (play ({ on, off, on, off, on, end }) == held, "twice again does not hold");
        check (play ({ down, on, off, on, up, end }) == held, "not held once the pedal lifts");
        check (play ({ on, on, off }) == tap && play ({ on, off, on, off }) == tap, "the last off does not end it");
    }
    if (wrong == 0) std::printf ("ok    a key let go and pressed again in one frame is held\n");
    return wrong == 0;
}

bool testOnePlugin (const std::string& clapPath, const std::string& snapDir)
{
    std::string baseName;
    const std::string binPath = resolveBinaryPath (clapPath, baseName);

#ifdef _WIN32
    HMODULE lib = LoadLibraryA (binPath.c_str());
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: LoadLibrary(%s) failed\n", binPath.c_str());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (lib, "clap_entry"));
#else
    void* lib = dlopen (binPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: dlopen(%s): %s\n", binPath.c_str(), dlerror());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (dlsym (lib, "clap_entry"));
#endif

    if (!entry || !entry->init (clapPath.c_str()))
    {
        std::fprintf (stderr, "FAIL: entry missing or init failed for %s\n", binPath.c_str());
        return false;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    if (!factory || factory->get_plugin_count (factory) == 0)
    {
        std::fprintf (stderr, "FAIL: no plugins in factory for %s\n", clapPath.c_str());
        return false;
    }

    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    if (!staterescan::stateLoadRescanCheck (factory, desc->id))
    {
        std::fprintf (stderr, "FAIL: %s: the state-load checks above failed\n", desc->id);
        return false;
    }
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;

    const clap_plugin_t* plug = factory->create_plugin (factory, &host, desc->id);
    if (!plug || !plug->init (plug))
    {
        std::fprintf (stderr, "FAIL: create/init failed for %s\n", desc->id);
        return false;
    }

    // 1. Verify CLAP_EXT_GUI
    const auto* gui = static_cast<const clap_plugin_gui_t*> (plug->get_extension (plug, CLAP_EXT_GUI));
    const char* api = nullptr;
    bool floating = true;
    uint32_t gw = 0, gh = 0;
    if (!gui || !gui->get_preferred_api (plug, &api, &floating) || floating || !api || !gui->get_size (plug, &gw, &gh) || gw < 1000 || gh < 640)
    {
        std::fprintf (stderr, "FAIL: invalid GUI config for %s (%ux%u)\n", desc->id, gw, gh);
        return false;
    }

    // 2. Verify CLAP_EXT_PARAMS
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    if (!params) return false;
    const uint32_t pCount = params->count (plug);
    std::set<std::string> modules;
    bool expectedParam = std::strcmp (desc->id, "com.hdslave.nexus") != 0;
    for (uint32_t i = 0; i < pCount; ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info))
        {
            modules.insert (info.module);
            if (std::strcmp (info.name, "Velocity to Timbre") == 0)
            {
                double current = -1.0;
                expectedParam = info.min_value == -1.0 && info.max_value == 1.0 && info.default_value == 0.0
                    && (info.flags & CLAP_PARAM_IS_AUTOMATABLE) && params->get_value (plug, info.id, &current) && current == 0.0;
            }
        }
    }
    if (!expectedParam)
    {
        std::fprintf (stderr, "FAIL: missing or incorrect Velocity to Timbre parameter\n");
        return false;
    }

    // 3. Verify CLAP_EXT_STATE round-trip
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    MemStream ms;
    clap_ostream_t os { &ms, MemStream::write };
    if (!state || !state->save (plug, &os) || ms.data.size() < 12 || std::memcmp (ms.data.data(), "HDSD", 4) != 0)
    {
        std::fprintf (stderr, "FAIL: state save envelope invalid for %s\n", desc->id);
        return false;
    }
    clap_istream_t is { &ms, MemStream::read };
    if (!state->load (plug, &is))
    {
        std::fprintf (stderr, "FAIL: state load failed for %s\n", desc->id);
        return false;
    }

    // 4. Notes of one key kept apart by id, then audio processing
    if (!testNoteIds (factory, &host, desc->id, plug))
        return false;
    const bool hostStands = testHostValueStands (factory, desc->id);
    const bool changesClean = testSoundChanges (factory, &host, desc->id), repressHolds = testRepress (factory, &host, desc->id);
    if (!testModelLookups (factory, &host, desc->id) || !hostStands || !changesClean || !repressHolds)
        return false;
    if (!plug->activate (plug, 48000.0, 32, 512) || !plug->start_processing (plug))
        return false;

    float inL[256] {}, inR[256] {}, outL[256] {}, outR[256] {};
    float* inPtrs[2] = { inL, inR };
    float* outPtrs[2] = { outL, outR };
    clap_audio_buffer_t inBuf { inPtrs, nullptr, 2, 0, 0 };
    clap_audio_buffer_t outBuf { outPtrs, nullptr, 2, 0, 0 };
    clap_input_events_t inEv { nullptr, emptyInSize, emptyInGet };
    clap_output_events_t outEv { &ctx, strictOutPush };

    for (int blk = 0; blk < 4; ++blk)
    {
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = blk * 256;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        for (int i = 0; i < 256; ++i)
        {
            if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                return false;
        }
    }

    // 5. Strict Preset Load stress test (exercises proxy host trampolines + deferred on_main_thread!) + UI render
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    int pPresets = 0;
    double renderMs = 0.0;
    if (dbg)
    {
        if (!dbg->ui_open (plug)) return false;
        pPresets = dbg->preset_count (plug);
        clap_event_note_t testNote {};
        testNote.header = { sizeof (testNote), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
        testNote.note_id = -1;
        testNote.port_index = 0;
        testNote.channel = 0;
        testNote.key = 48;
        testNote.velocity = 0.85;
        auto oneNoteSize = [] (const clap_input_events_t*) -> uint32_t { return 1; };
        auto oneNoteGet = [] (const clap_input_events_t* l, uint32_t) -> const clap_event_header_t* {
            return static_cast<const clap_event_header_t*> (l->ctx);
        };
        clap_input_events_t noteIn { &testNote.header, oneNoteSize, oneNoteGet };

        for (int pi = 0; pi < pPresets; ++pi)
        {
            if (!dbg->preset_load (plug, pi))
            {
                std::fprintf (stderr, "FAIL: preset_load(%d) failed for %s\n", pi, desc->id);
                return false;
            }
            if (plug->on_main_thread) plug->on_main_thread (plug);

            // Render 6 blocks with a note-on + subtle audio input to catch any NaN/Inf in every single preset!
            for (int blk = 0; blk < 6; ++blk)
            {
                for (int i = 0; i < 256; ++i) inL[i] = inR[i] = 0.1f * std::sin (float (i) * 0.05f);
                ctx.lastOutTime = 0;
                clap_process_t proc {};
                proc.steady_time = (pi * 6 + blk) * 256;
                proc.frames_count = 256;
                proc.audio_inputs = &inBuf;
                proc.audio_inputs_count = 1;
                proc.audio_outputs = &outBuf;
                proc.audio_outputs_count = 1;
                proc.in_events = (blk == 0) ? &noteIn : &inEv;
                proc.out_events = &outEv;
                plug->process (plug, &proc);
                for (int i = 0; i < 256; ++i)
                {
                    if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                    {
                        std::fprintf (stderr, "FAIL: non-finite audio on preset %d in %s\n", pi, desc->id);
                        return false;
                    }
                }
            }
        }
        if (pPresets > 0)
        {
            dbg->preset_load (plug, 0);
            if (plug->on_main_thread) plug->on_main_thread (plug);
        }

        // Exercise live screen click/drag + process block to prove SafeOutputEvents brackets every tellHost push
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 1, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 200, 200, 0, 0, 0, 1);
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = 1024;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        if (plug->on_main_thread) plug->on_main_thread (plug);

        int pw = 0, ph = 0;
        const uint32_t* px = dbg->ui_render (plug, int (gw), int (gh), 1, &pw, &ph);
        if (!px || pw != int (gw) || ph != int (gh))
        {
            std::fprintf (stderr, "FAIL: ui_render failed for %s\n", desc->id);
            return false;
        }
        renderMs = dbg->ms_per_full_render (plug, int (gw), int (gh), 1);

        if (!snapDir.empty())
            writePpm (snapDir + "/" + baseName + ".ppm", px, pw, ph);

        dbg->ui_close (plug);
    }

    std::printf ("PASS  %-22s  gui=%s (%ux%u)  params=%3u  mods=%2zu  presets=%2d  render=%.1fms  rescans=%d\n",
                 desc->name, api, gw, gh, pCount, modules.size(), pPresets, renderMs, ctx.paramRescans);

    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    entry->deinit();

#ifdef _WIN32
    FreeLibrary (lib);
#else
    dlclose (lib);
#endif
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    std::string snapDir;
    std::vector<std::string> plugins;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--snap") == 0 && i + 1 < argc)
            snapDir = argv[++i];
        else
            plugins.push_back (argv[i]);
    }
    if (plugins.empty())
    {
        std::fprintf (stderr, "Usage: %s [--snap <dir>] <plugin1.clap> ...\n", argv[0]);
        return 1;
    }
    int failures = 0;
    for (const auto& p : plugins)
    {
        if (!testOnePlugin (p, snapDir))
            ++failures;
    }
    if (failures > 0)
    {
        std::fprintf (stderr, "%d plugin(s) failed.\n", failures);
        return 1;
    }
    std::printf ("All %zu plugins passed strict host, preset & UI tests!\n", plugins.size());
    return 0;
}
