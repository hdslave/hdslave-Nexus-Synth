// The SP-16 edition's page and controls, tested through the built .clap as DriftOS drives it (org.sixteen.screen/2 and
// /1, clap.remote-controls, timer support, params, state): the encoder pages; a drag and a tap on every control of every
// bank, the matrices and the models, each changing that parameter alone in one balanced gesture; closing mid-drag; the
// selector; a state saved and loaded (also mid-drag); the redraw requests; notes of one key told apart by id; and the
// pictures: painted only inside the canvas, the dirty rectangles covering every changed pixel (the page built from them
// matches a full paint). Writes the panel's pictures (PNG) into the output folder, for the control guide.
//   sp16 Nexus-sp16.clap OUT_FOLDER
#include "../src/params.h"
#include "png.h"

#include <clap/clap.h>
#include <sixteen/screen-v1.h>
#include <sixteen/screen.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace nexus;
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

// --- The host -----------------------------------------------------------------------------------------------------------
int redraws = 0, flushes = 0, marks = 0, rescans = 0, callbacks = 0, timersLive = 0, timersMade = 0, suggestions = 0;
uint32_t timerPeriod = 0;
clap_id suggested = CLAP_INVALID_ID;
constexpr clap_id timerId = 42;
std::function<void()> onFlushRequest;

const void* hostExtension (const clap_host*, const char* id)
{
    static const clap_host_remote_controls remote { [] (const clap_host*) {}, [] (const clap_host*, clap_id page) { suggested = page, ++suggestions; } };
    static const clap_host_params params { [] (const clap_host*, clap_param_rescan_flags) { ++rescans; }, [] (const clap_host*, clap_id, clap_param_clear_flags) {},
                                           [] (const clap_host*) { ++flushes; if (onFlushRequest) onFlushRequest(); } };
    static const clap_host_state state { [] (const clap_host*) { ++marks; } };
    static const sixteen_host_screen_t display { sizeof (sixteen_host_screen_t), SIXTEEN_SCREEN_VERSION, [] (const void*) { ++redraws; } };
    static const clap_host_timer_support timers {
        [] (const clap_host*, uint32_t period, clap_id* t) { *t = timerId, timerPeriod = period, ++timersLive, ++timersMade; return true; },
        [] (const clap_host*, clap_id t) { CHECK (t == timerId); --timersLive; return true; },
    };
    if (std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS) == 0) return &remote;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &state;
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN_HOST) == 0) return &display;
    if (std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0) return &timers;
    CHECK (std::strncmp (id, "melodee.", 8) != 0); // another device's screen: not this build's business
    return nullptr;
}
const clap_host host { CLAP_VERSION, nullptr, "Nexus SP-16 test host", "tests", "", "1", hostExtension, [] (const clap_host*) {},
                       [] (const clap_host*) {}, [] (const clap_host*) { ++callbacks; } };

const clap_plugin_factory* factory = nullptr;

// The plug-in's output events: every value inside a gesture on its parameter, every gesture closed.
struct Output
{
    std::set<clap_id> open;
    std::vector<clap_id> values, begins, ends;
    bool broken = false;
    unsigned room = 100000;
    clap_output_events events { this, [] (const clap_output_events* out, const clap_event_header* e) {
        auto& o = *static_cast<Output*> (out->ctx);
        if (o.room == 0) return false;
        --o.room;
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
        if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto& v = *reinterpret_cast<const clap_event_param_value*> (e);
            if (! o.open.count (v.param_id)) o.broken = true;
            o.values.push_back (v.param_id);
        }
        else if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
        {
            const clap_id id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
            if (! o.open.insert (id).second) o.broken = true;
            o.begins.push_back (id);
        }
        else if (e->type == CLAP_EVENT_PARAM_GESTURE_END)
        {
            const clap_id id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
            if (! o.open.erase (id)) o.broken = true;
            o.ends.push_back (id);
        }
        return true;
    } };
    void clear() { values.clear(), begins.clear(), ends.clear(); }
};

struct Inputs
{
    std::vector<std::vector<uint8_t>> store;
    clap_input_events in { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Inputs*> (e->ctx)->store.size(); },
                           [] (const clap_input_events* e, uint32_t i) {
                               return reinterpret_cast<const clap_event_header*> (static_cast<const Inputs*> (e->ctx)->store[i].data());
                           } };
    template <typename T> void add (const T& e)
    {
        store.emplace_back (sizeof (T));
        std::memcpy (store.back().data(), &e, sizeof (T));
    }
    void param (clap_id id, double v, uint32_t time = 0)
    {
        clap_event_param_value e {};
        e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id, e.note_id = e.port_index = e.channel = e.key = -1, e.value = v;
        add (e);
    }
    void note (uint16_t type, int key, int32_t id = -1, double velocity = 0.8)
    {
        clap_event_note e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
        e.note_id = id, e.port_index = 0, e.channel = 0, e.key = (int16_t) key, e.velocity = velocity;
        add (e);
    }
    void expression (clap_id exprId, int key, int32_t id, double value)
    {
        clap_event_note_expression e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_EXPRESSION, 0 };
        e.expression_id = exprId, e.note_id = id, e.port_index = 0, e.channel = 0, e.key = (int16_t) key, e.value = value;
        add (e);
    }
};

struct Page
{
    clap_remote_controls_page info {};
    std::string group;
    int indexInGroup = 0, groupSize = 0;
};
const char* const groups[] = { "MODEL", "VOICE", "ENV", "LFO", "CYCLE", "MOD", "ASSIGN" };

struct Instance
{
    const clap_plugin* p = nullptr;
    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const sixteen_plugin_screen_t* screen = nullptr;
    const sixteen_plugin_screen_v1_t* screen1 = nullptr;
    const clap_plugin_remote_controls* remote = nullptr;
    const clap_plugin_timer_support* timer = nullptr;
    Output out;
    Instance()
    {
        p = factory->create_plugin (factory, &host, "com.hdslave.nexus");
        CHECK (p != nullptr && p->init (p));
        params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
        screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        screen1 = static_cast<const sixteen_plugin_screen_v1_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN_V1));
        remote = static_cast<const clap_plugin_remote_controls*> (p->get_extension (p, CLAP_EXT_REMOTE_CONTROLS));
        timer = static_cast<const clap_plugin_timer_support*> (p->get_extension (p, CLAP_EXT_TIMER_SUPPORT));
        CHECK (params && state && screen && screen1 && remote && timer);
        CHECK (p->activate (p, 44100.0, 1, 64) && p->start_processing (p));
    }
    ~Instance()
    {
        p->stop_processing (p);
        p->deactivate (p);
        p->destroy (p);
    }
    double get (clap_id id)
    {
        double v = 0.0;
        CHECK (params->get_value (p, id, &v));
        return v;
    }
    std::vector<double> all()
    {
        std::vector<double> v (paramCount);
        for (int i = 0; i < paramCount; ++i) v[i] = get (paramTable[i].id);
        return v;
    }
    // The host sets a value (flush, as a host does between blocks).
    void set (clap_id id, double v)
    {
        Inputs in;
        in.param (id, v);
        params->flush (p, &in.in, &out.events);
    }
    // One 64-frame block.
    float block (Inputs* events = nullptr)
    {
        Inputs none;
        float l[64] {}, r[64] {};
        float* ch[2] = { l, r };
        clap_audio_buffer buffer { ch, nullptr, 2, 0, 0 };
        clap_process run {};
        run.frames_count = 64;
        run.audio_outputs = &buffer;
        run.audio_outputs_count = 1;
        run.in_events = events ? &events->in : &none.in;
        run.out_events = &out.events;
        CHECK (p->process (p, &run) != CLAP_PROCESS_ERROR);
        float peak = 0.0f;
        for (int i = 0; i < 64; ++i) peak = std::max ({ peak, std::fabs (l[i]), std::fabs (r[i]) });
        return peak;
    }
    void blocks (int n) { for (int i = 0; i < n; ++i) block(); }
    void notes (uint16_t type, std::initializer_list<int> keys)
    {
        Inputs in;
        for (int k : keys) in.note (type, k);
        block (&in);
    }
    bool touch (int phase, int x, int y) { return screen->touch (p, phase, x, y); }
    void tap (int x, int y)
    {
        CHECK (touch (SIXTEEN_TOUCH_DOWN, x, y));
        touch (SIXTEEN_TOUCH_UP, x, y);
        block();
    }
    void tick() { timer->on_timer (p, timerId); }

    std::vector<Page> pages()
    {
        std::vector<Page> list (remote->count (p));
        for (uint32_t i = 0; i < list.size(); ++i)
        {
            CHECK (remote->get (p, i, &list[i].info));
            list[i].group = list[i].info.section_name;
        }
        for (auto& pg : list)
            for (const auto& other : list)
                if (other.group == pg.group)
                {
                    if (&other == &pg) pg.indexInGroup = pg.groupSize;
                    ++pg.groupSize;
                }
        return list;
    }
};

// --- The page's places (the layout of src/sp16.h, kept here independently) -------------------------------------------
int groupOf (const std::string& name)
{
    for (int g = 0; g < 7; ++g)
        if (name == groups[g]) return g;
    return -1;
}
struct Point { int x, y; };
Point groupTab (int g) { return { 180 + 85 * g + 41, 22 }; }
Point bankTab (int i, int n)
{
    const int w = (596 - (n - 1) * 3) / n;
    return { 4 + i * (w + 3) + w / 2, 63 };
}
Point card (int slot) { return { 130 * slot + 65, 236 }; }
Point modelTile (int m) { return { 4 + (m % 8) * 97 + 46, 84 + (m / 8) * 34 + 15 }; }
Point cell (int row, int col) { return { 118 + col * 165 + 80, 104 + row * 20 + 9 }; }
Point rowLabel (int row) { return { 60, 104 + row * 20 + 9 }; }
Point colLabel (int col) { return { 118 + col * 165 + 80, 93 }; }

void show (Instance& a, const Page& page)
{
    const int g = groupOf (page.group);
    CHECK (g >= 0);
    const Point t = groupTab (g), b = bankTab (page.indexInGroup, page.groupSize);
    a.tap (t.x, t.y);
    a.tap (b.x, b.y);
    CHECK (suggested == page.info.page_id);
}

// --- Pictures -----------------------------------------------------------------------------------------------------------
constexpr uint32_t canary = 0x12345678u;
struct Surface
{
    int w, h, stride;
    std::vector<uint32_t> px; // one row more than the canvas, to see writes past it
    Surface (int width = 780, int height = 285) : w (width), h (height), stride (width + 7), px ((size_t) stride * (height + 1), canary) {}
    sixteen_screen_surface_t view (uint32_t now = 1000)
    {
        return { sizeof (sixteen_screen_surface_t), SIXTEEN_SCREEN_VERSION, px.data(), (uint16_t) w, (uint16_t) h, (uint16_t) stride, 0, now };
    }
    // Every canvas pixel painted (opaque), nothing outside it touched.
    bool sound() const
    {
        for (int y = 0; y <= h; ++y)
            for (int x = 0; x < stride; ++x)
            {
                const uint32_t v = px[(size_t) y * stride + x];
                const bool inside = x < w && y < h;
                if (inside ? (v >> 24) != 0xffu : v != canary) return false;
            }
        return true;
    }
    bool sameCanvas (const Surface& o) const
    {
        for (int y = 0; y < h; ++y)
            if (! std::equal (px.begin() + (long) y * stride, px.begin() + (long) y * stride + w, o.px.begin() + (long) y * o.stride)) return false;
        return true;
    }
};

// The host's view: renders without force, checks that every changed pixel is inside a reported rectangle and that the
// page so built matches a full paint of the same moment. Returns the number of rectangles.
uint32_t frame (Instance& a, Surface& s, bool* ok = nullptr)
{
    const auto before = s.px;
    auto v = s.view();
    sixteen_screen_rect_t rects[SIXTEEN_SCREEN_MAX_DIRTY] {};
    const uint32_t n = a.screen->render (a.p, &v, false, rects, SIXTEEN_SCREEN_MAX_DIRTY);
    bool good = n <= SIXTEEN_SCREEN_MAX_DIRTY && s.sound();
    for (uint32_t i = 0; i < n && good; ++i)
        good = rects[i].x >= 0 && rects[i].y >= 0 && rects[i].width > 0 && rects[i].height > 0 && rects[i].x + rects[i].width <= s.w
               && rects[i].y + rects[i].height <= s.h;
    for (int y = 0; y < s.h && good; ++y)
        for (int x = 0; x < s.w && good; ++x)
        {
            const size_t i = (size_t) y * s.stride + (size_t) x;
            if (s.px[i] == before[i]) continue;
            bool covered = false;
            for (uint32_t k = 0; k < n && ! covered; ++k)
                covered = x >= rects[k].x && y >= rects[k].y && x < rects[k].x + rects[k].width && y < rects[k].y + rects[k].height;
            good = covered;
        }
    // A full paint of the same moment, into a fresh surface.
    Surface whole (s.w, s.h);
    auto wv = whole.view();
    sixteen_screen_rect_t r {};
    good = good && a.screen->render (a.p, &wv, true, &r, 1) == 1 && r.x == 0 && r.y == 0 && r.width == s.w && r.height == s.h && whole.sound()
           && whole.sameCanvas (s);
    CHECK (good);
    if (ok) *ok = good;
    return n;
}

void picture (Instance& a, const std::string& file)
{
    Surface s;
    auto v = s.view();
    sixteen_screen_rect_t r {};
    CHECK (a.screen->render (a.p, &v, true, &r, 1) == 1 && s.sound());
    CHECK (writePng (file.c_str(), s.px.data(), s.w, s.h, s.stride, 1));
}

// --- Tests --------------------------------------------------------------------------------------------------------------
void run (const char* name, const std::function<void()>& test)
{
    const int before = failures;
    test();
    std::printf ("%-12s %s\n", name, failures == before ? "ok" : "FAILED");
}

// The encoder pages: valid, six controls each (slots 7 and 8 empty), no parameter twice in a page, every parameter in
// one, unique ids, and names a player can read.
void testPages()
{
    Instance a;
    const auto list = a.pages();
    CHECK (list.size() >= 7);
    std::set<clap_id> ids, covered;
    std::set<std::string> sections;
    for (const auto& pg : list)
    {
        CHECK (ids.insert (pg.info.page_id).second);
        CHECK (std::strlen (pg.info.page_name) > 0 && groupOf (pg.group) >= 0);
        sections.insert (pg.group);
        std::set<clap_id> inPage;
        int used = 0;
        for (int k = 0; k < CLAP_REMOTE_CONTROLS_COUNT; ++k)
        {
            const clap_id id = pg.info.param_ids[k];
            if (k >= 6) { CHECK (id == CLAP_INVALID_ID); continue; }
            if (id == CLAP_INVALID_ID) continue;
            ++used;
            CHECK (paramIndex (id) >= 0);
            CHECK (inPage.insert (id).second);
            covered.insert (id);
        }
        CHECK (used > 0);
        for (const char* banned : { "Plaits", "Mutable", "808", "NES" })
            CHECK (std::strstr (pg.info.page_name, banned) == nullptr && std::strstr (pg.info.section_name, banned) == nullptr);
    }
    CHECK (sections.size() == 7);
    CHECK ((int) covered.size() == paramCount);
    clap_remote_controls_page extra {};
    CHECK (! a.remote->get (a.p, (uint32_t) list.size(), &extra));
    // The version 1 knob bank and tab follow the page shown.
    a.screen->on_open (a.p, 780, 285);
    for (const auto& pg : list)
    {
        show (a, pg);
        uint32_t knobs[6];
        char tab[SIXTEEN_SCREEN_V1_TAB_NAME_SIZE];
        CHECK (a.screen1->knobs (a.p, knobs, tab));
        CHECK (std::equal (knobs, knobs + 6, pg.info.param_ids) && std::string (tab) == pg.info.page_name);
    }
    a.screen->on_close (a.p);
}

// One stroke on a control: the value moves during the drag and stays after, one gesture on that parameter alone, every
// other value as it was, the project marked once.
bool stroke (Instance& a, clap_id id, Point at, int dx, int dy)
{
    const Param& info = paramTable[paramIndex (id)];
    const bool increase = dx > 0 || dy < 0;
    a.set (id, increase ? info.min : info.max);
    a.block();
    a.out.clear();
    const auto before = a.all();
    const int marked = marks;
    bool ok = a.touch (SIXTEEN_TOUCH_DOWN, at.x, at.y);
    for (int k = 1; k <= 6; ++k)
    {
        ok = a.touch (SIXTEEN_TOUCH_MOVE, at.x + dx * k / 6, at.y + dy * k / 6) && ok;
        a.block();
    }
    const double moved = a.get (id);
    ok = ok && (increase ? moved > before[paramIndex (id)] : moved < before[paramIndex (id)]);
    ok = ok && a.out.open.size() == 1 && a.out.open.count (id);
    ok = a.touch (SIXTEEN_TOUCH_UP, at.x + dx, at.y + dy) && ok;
    a.block();
    const auto after = a.all();
    for (int i = 0; i < paramCount; ++i)
        if (paramTable[i].id != id) ok = ok && after[i] == before[i];
    ok = ok && after[paramIndex (id)] == moved && a.out.open.empty() && ! a.out.broken;
    ok = ok && a.out.begins.size() == 1 && a.out.begins[0] == id && a.out.ends.size() == 1 && a.out.ends[0] == id;
    ok = ok && ! a.out.values.empty() && std::all_of (a.out.values.begin(), a.out.values.end(), [&] (clap_id v) { return v == id; });
    ok = ok && marks == marked + 1;
    if (! ok) std::printf ("  stroke on %s (%d, %d) by (%d, %d) failed\n", info.name, at.x, at.y, dx, dy);
    return ok;
}

// A tap: a choice takes its next value (one gesture), a knob stays (no events at all).
bool tapControl (Instance& a, clap_id id, Point at)
{
    const Param& info = paramTable[paramIndex (id)];
    a.set (id, info.def);
    a.block();
    a.out.clear();
    const auto before = a.all();
    const int marked = marks;
    const bool down = a.touch (SIXTEEN_TOUCH_DOWN, at.x, at.y);
    a.touch (SIXTEEN_TOUCH_MOVE, at.x + 7, at.y - 9); // the panel's own drift under a still finger
    a.touch (SIXTEEN_TOUCH_UP, at.x + 7, at.y - 9);
    a.block();
    const auto after = a.all();
    bool ok = down && a.out.open.empty() && ! a.out.broken;
    if (info.kind == Kind::choice)
    {
        const double next = info.def >= info.max ? info.min : info.def + 1.0;
        ok = ok && after[paramIndex (id)] == next && a.out.begins.size() == 1 && a.out.ends.size() == 1 && marks == marked + 1;
        for (int i = 0; i < paramCount; ++i)
            if (paramTable[i].id != id) ok = ok && after[i] == before[i];
    }
    else
        ok = ok && after == before && a.out.begins.empty() && a.out.values.empty() && marks == marked;
    if (! ok) std::printf ("  tap on %s failed\n", info.name);
    return ok;
}

// Every control of every bank: dragged up, down, across both ways, and tapped.
void testDrags()
{
    Instance a;
    a.screen->on_open (a.p, 780, 285);
    std::set<clap_id> dragged;
    for (const auto& pg : a.pages())
    {
        show (a, pg);
        for (int slot = 0; slot < 6; ++slot)
        {
            const clap_id id = pg.info.param_ids[slot];
            if (id == CLAP_INVALID_ID)
            {
                const int before = marks;
                const auto values = a.all();
                a.touch (SIXTEEN_TOUCH_DOWN, card (slot).x, card (slot).y);
                a.touch (SIXTEEN_TOUCH_MOVE, card (slot).x, card (slot).y - 60);
                a.touch (SIXTEEN_TOUCH_UP, card (slot).x, card (slot).y - 60);
                a.block();
                CHECK (a.all() == values && marks == before); // an empty place does nothing
                continue;
            }
            CHECK (stroke (a, id, card (slot), 0, -60));
            CHECK (stroke (a, id, card (slot), 0, 60));
            CHECK (stroke (a, id, card (slot), 60, 0));
            CHECK (stroke (a, id, card (slot), -60, 0));
            CHECK (tapControl (a, id, card (slot)));
            dragged.insert (id);
        }
    }
    CHECK ((int) dragged.size() == paramCount);

    // The matrices: a cell drags its amount and a tap switches its route; ASSIGN's names drag or step their choices.
    for (const auto& pg : a.pages())
    {
        const bool mod = pg.group == "MOD", assign = pg.group == "ASSIGN";
        if ((! mod && ! assign) || pg.indexInGroup != 0) continue;
        show (a, pg);
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
            {
                const clap_id id = mod ? ParamId::route (row, col) : ParamId::assign (row, col);
                CHECK (stroke (a, id, cell (row, col), 0, -40));
                CHECK (stroke (a, id, cell (row, col), -60, 0));
                a.set (id + 1, 1);
                a.block();
                a.out.clear();
                const auto before = a.all();
                a.tap (cell (row, col).x, cell (row, col).y);
                auto after = a.all();
                CHECK (after[paramIndex (id + 1)] == 0 && a.out.begins.size() == 1 && a.out.begins[0] == id + 1 && a.out.open.empty());
                after[paramIndex (id + 1)] = before[paramIndex (id + 1)];
                CHECK (after == before);
                a.tap (cell (row, col).x, cell (row, col).y);
                CHECK (a.get (id + 1) == 1);
            }
        if (assign)
            for (int i = 0; i < 4; ++i)
            {
                CHECK (stroke (a, ParamId::assignSource0 + (clap_id) i, rowLabel (i), 0, -60));
                CHECK (tapControl (a, ParamId::assignSource0 + (clap_id) i, rowLabel (i)));
                CHECK (stroke (a, ParamId::assignTarget0 + (clap_id) i, colLabel (i), 60, 0));
                CHECK (tapControl (a, ParamId::assignTarget0 + (clap_id) i, colLabel (i)));
            }
        else
            for (int i = 0; i < 4; ++i)
            {
                // MOD's row names choose the source's page.
                a.tap (rowLabel (i).x, rowLabel (i).y);
                const auto list = a.pages();
                CHECK (std::any_of (list.begin(), list.end(), [&] (const Page& q) { return q.info.page_id == suggested && q.group == "MOD" && q.indexInGroup == i; }));
            }
    }

    // The models: a tap on one chooses it, in one gesture.
    show (a, a.pages()[0]);
    for (int m = 0; m < modelCount; ++m)
    {
        a.set (ParamId::model, (m + 5) % modelCount);
        a.block();
        a.out.clear();
        const int marked = marks;
        a.tap (modelTile (m).x, modelTile (m).y);
        CHECK (a.out.begins.size() == 1 && a.out.begins[0] == ParamId::model && a.out.ends.size() == 1 && marks == marked + 1);
        CHECK (a.get (ParamId::model) == m && a.out.open.empty() && ! a.out.broken);
        a.tap (modelTile (m).x, modelTile (m).y); // the model shown already: nothing to send
        CHECK (a.out.begins.size() == 1 && marks == marked + 1);
    }
    a.screen->on_close (a.p);
}

// The panel drifts under a still finger: a tap on a choice or a route still counts up to 25 pixels from where it landed,
// and past that a drag starts without a jump. A tap on any tab, bank or picture asks for its encoder page, the one
// shown already too.
void testTapDrift()
{
    Instance a;
    a.screen->on_open (a.p, 780, 285);
    const auto list = a.pages();
    const auto drift = [&] (Point at, int dx, int dy) {
        a.out.clear();
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, at.x, at.y));
        a.touch (SIXTEEN_TOUCH_MOVE, at.x + dx / 2, at.y + dy / 2);
        a.touch (SIXTEEN_TOUCH_MOVE, at.x + dx, at.y + dy);
        a.touch (SIXTEEN_TOUCH_UP, at.x + dx, at.y + dy);
        a.block();
        CHECK (a.out.open.empty() && ! a.out.broken);
    };
    const Point drifts[] = { { 19, 0 }, { 0, -22 }, { 25, 25 }, { -25, -25 } };
    for (const auto& pg : list)
    {
        if (pg.group != "MOD" && pg.group != "LFO") continue;
        if (pg.indexInGroup != 0) continue;
        show (a, pg);
        for (int slot = 0; slot < 6; ++slot)
        {
            const clap_id id = pg.info.param_ids[slot];
            if (id == CLAP_INVALID_ID || paramTable[paramIndex (id)].kind != Kind::choice) continue;
            const Param& info = paramTable[paramIndex (id)];
            for (const Point d : drifts)
            {
                const double before = a.get (id);
                drift (card (slot), d.x, d.y);
                CHECK (a.get (id) == (before >= info.max ? info.min : before + 1.0) && a.out.begins.size() == 1);
            }
            a.set (id, info.min);
            a.block();
            drift (card (slot), 30, 0);
            CHECK (a.get (id) == info.min && a.out.begins.empty()); // a drag, not a step long yet
            drift (card (slot), 42, 0);
            CHECK (a.get (id) == info.min + 1);
        }
        if (pg.group == "MOD")
            for (const Point d : drifts)
            {
                const clap_id route = ParamId::route (1, 2);
                const double amount = a.get (route), on = a.get (route + 1);
                drift (cell (1, 2), d.x, d.y);
                CHECK (a.get (route) == amount && a.get (route + 1) == 1.0 - on);
            }
    }
    for (int g = 0; g < 7; ++g)
        for (int again = 0; again < 2; ++again)
        {
            const int before = suggestions;
            a.tap (groupTab (g).x, groupTab (g).y);
            CHECK (suggestions == before + 1);
            a.tap (bankTab (0, 1).x, bankTab (0, 1).y); // the middle bank, whichever it is
            CHECK (suggestions == before + 2);
        }
    a.screen->on_close (a.p);
}

// Closing the page with a finger down ends the gesture (no touch-up follows on_close); a touch after it is refused.
void testCloseMidDrag()
{
    Instance a;
    a.screen->on_open (a.p, 780, 285);
    CHECK (timersLive == 1 && timerPeriod > 0);
    const Point at = card (2); // HARM on MODEL
    a.out.clear();
    const int marked = marks;
    CHECK (a.touch (SIXTEEN_TOUCH_DOWN, at.x, at.y));
    CHECK (a.touch (SIXTEEN_TOUCH_MOVE, at.x, at.y - 30) && a.touch (SIXTEEN_TOUCH_MOVE, at.x, at.y - 70));
    a.block();
    CHECK (a.out.open.size() == 1 && a.out.open.count (ParamId::harmonics));
    a.screen->on_close (a.p);
    a.block();
    CHECK (a.out.open.empty() && ! a.out.broken && a.out.ends.size() == 1 && marks == marked + 1);
    CHECK (timersLive == 0);
    CHECK (! a.touch (SIXTEEN_TOUCH_UP, at.x, at.y - 70));
    a.block();
    CHECK (a.out.ends.size() == 1);
    // A state or preset loaded mid-drag ends the gesture too (unmarked), and the drag goes no further.
    a.screen->on_open (a.p, 780, 285);
    CHECK (a.touch (SIXTEEN_TOUCH_DOWN, at.x, at.y) && a.touch (SIXTEEN_TOUCH_MOVE, at.x, at.y - 70));
    a.block();
    CHECK (a.out.open.size() == 1);
    const int marked2 = marks;
    const auto* presets = static_cast<const clap_plugin_preset_load*> (a.p->get_extension (a.p, CLAP_EXT_PRESET_LOAD));
    CHECK (presets && presets->from_location (a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "saw-lead"));
    a.block();
    CHECK (a.out.open.empty() && ! a.out.broken && marks == marked2);
    const double loaded = a.get (ParamId::harmonics);
    a.touch (SIXTEEN_TOUCH_MOVE, at.x, at.y - 120);
    a.touch (SIXTEEN_TOUCH_UP, at.x, at.y - 120);
    a.block();
    CHECK (a.get (ParamId::harmonics) == loaded && a.out.open.empty());
    a.screen->on_close (a.p);
    CHECK (timersLive == 0 && timersMade >= 2);
}

// The selector: a turn steps the model (one gesture each, wrapping), a push steps the tabs and names the new page.
void testSelector()
{
    Instance a;
    a.screen->on_open (a.p, 780, 285);
    const auto list = a.pages();
    a.set (ParamId::model, 23);
    a.block();
    a.out.clear();
    const int marked = marks;
    CHECK (a.screen->selector_turn (a.p, 1));
    a.block();
    CHECK (a.get (ParamId::model) == 0 && a.out.begins.size() == 1 && a.out.ends.size() == 1 && marks == marked + 1 && ! a.out.broken);
    CHECK (a.screen->selector_turn (a.p, -3));
    a.block();
    CHECK (a.get (ParamId::model) == 21);
    CHECK (! a.screen->selector_turn (a.p, 0));
    std::set<std::string> seen;
    for (int i = 0; i < 7; ++i)
    {
        const int before = suggestions;
        CHECK (a.screen->selector_push (a.p) && suggestions == before + 1);
        for (const auto& pg : list)
            if (pg.info.page_id == suggested) seen.insert (pg.group);
    }
    CHECK (seen.size() == 7);
    a.screen->on_close (a.p);
}

// A state saved after page edits loads into another instance value for value.
void testState()
{
    std::vector<uint8_t> blob;
    std::vector<double> saved;
    {
        Instance a;
        a.screen->on_open (a.p, 780, 285);
        const auto list = a.pages();
        for (size_t i = 0; i < list.size(); i += 3)
        {
            show (a, list[i]);
            for (int slot = 0; slot < 6; ++slot)
                if (list[i].info.param_ids[slot] != CLAP_INVALID_ID)
                {
                    a.touch (SIXTEEN_TOUCH_DOWN, card (slot).x, card (slot).y);
                    a.touch (SIXTEEN_TOUCH_MOVE, card (slot).x + 37 + slot * 5, card (slot).y);
                    a.touch (SIXTEEN_TOUCH_UP, card (slot).x + 37 + slot * 5, card (slot).y);
                    a.block();
                }
        }
        a.screen->on_close (a.p);
        saved = a.all();
        clap_ostream os { &blob, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
                             auto* v = static_cast<std::vector<uint8_t>*> (s->ctx);
                             v->insert (v->end(), (const uint8_t*) d, (const uint8_t*) d + n);
                             return (int64_t) n;
                         } };
        CHECK (a.state->save (a.p, &os));
    }
    int differs = 0;
    for (int i = 0; i < paramCount; ++i) differs += saved[i] != paramTable[i].def;
    CHECK (differs >= 20);
    Instance b;
    struct Reader { const std::vector<uint8_t>* data; size_t at; } reader { &blob, 0 };
    clap_istream is { &reader, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
                         auto& r = *static_cast<Reader*> (s->ctx);
                         const size_t k = std::min<size_t> ((size_t) n, r.data->size() - r.at);
                         std::memcpy (d, r.data->data() + r.at, k);
                         r.at += k;
                         return (int64_t) k;
                     } };
    const int before = rescans;
    CHECK (b.state->load (b.p, &is));
    CHECK (b.all() == saved && rescans > before);
}

// Pictures and redraws: a first full paint, nothing painted (and nothing asked) while nothing changes, the dirty
// rectangles covering every change, the timer asking only when pixels would change, the pictures of every tab.
void testPictures (const std::string& folder)
{
    Instance a;
    const int asked0 = redraws;
    a.screen->on_open (a.p, 780, 285);
    CHECK (redraws == asked0 + 1);
    Surface s;
    {
        auto v = s.view();
        sixteen_screen_rect_t r[SIXTEEN_SCREEN_MAX_DIRTY] {};
        CHECK (a.screen->render (a.p, &v, true, nullptr, 4) == 0 && a.screen->render (a.p, &v, true, r, 0) == 0);
        CHECK (std::all_of (s.px.begin(), s.px.end(), [] (uint32_t p) { return p == canary; }));
        CHECK (a.screen->render (a.p, &v, true, r, SIXTEEN_SCREEN_MAX_DIRTY) == 1 && r[0].width == 780 && r[0].height == 285 && s.sound());
    }
    CHECK (frame (a, s) == 0); // unchanged
    for (int i = 0; i < 5; ++i) a.tick();
    CHECK (redraws == asked0 + 1); // silent and unchanged: the timer asks for nothing
    // A value the host sets: one request at the next tick, then the cards and pictures that show it.
    a.set (ParamId::harmonics, 0.9);
    a.block();
    a.tick();
    CHECK (redraws == asked0 + 2);
    CHECK (frame (a, s) >= 1 && frame (a, s) == 0);
    a.tick();
    CHECK (redraws == asked0 + 2);
    // Every tab and bank, through touch: asked for at once (not at the next tick), each frame checked.
    const auto list = a.pages();
    for (const auto& pg : list)
    {
        const int before = redraws;
        show (a, pg);
        const uint32_t n = frame (a, s);
        if (&pg != &list[0]) CHECK (redraws > before && n >= 1);
        CHECK (frame (a, s) == 0);
    }
    // Playing: the voices, scope and live marks move; the timer asks while they do, and every frame is checked.
    a.notes (CLAP_EVENT_NOTE_ON, { 48, 55, 60, 64 });
    a.set (ParamId::route (0, 2), 0.6);
    int asked = 0, painted = 0;
    for (const auto& pg : a.pages())
    {
        show (a, pg);
        for (int k = 0; k < 3; ++k)
        {
            a.blocks (28);
            const int before = redraws;
            a.tick();
            asked += redraws > before;
            painted += frame (a, s) > 0;
        }
    }
    CHECK (asked >= 20 && painted >= asked - 2);
    a.notes (CLAP_EVENT_NOTE_OFF, { 48, 55, 60, 64 });
    for (int k = 0; k < 400 && a.block() > 0.0f; ++k) {}
    a.blocks (2000);
    a.tick();
    frame (a, s);
    for (int i = 0; i < 4; ++i) a.tick();
    const int settled = redraws;
    a.tick();
    CHECK (redraws == settled && frame (a, s) == 0);
    a.screen->on_close (a.p);

    // The pictures for the guide: each tab while a chord plays (the Wavetable Pad).
    Instance b;
    const auto* presets = static_cast<const clap_plugin_preset_load*> (b.p->get_extension (b.p, CLAP_EXT_PRESET_LOAD));
    CHECK (presets && presets->from_location (b.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "wavetable-pad"));
    b.set (ParamId::route (0, 2), 0.4), b.set (ParamId::route (2, 1), -0.3), b.set (ParamId::assign (0, 0), 0.4), b.set (ParamId::assign (1, 2), -0.3);
    b.screen->on_open (b.p, 780, 285);
    b.notes (CLAP_EVENT_NOTE_ON, { 60, 64, 67, 71 });
    static const char* const names[][2] = { { "MODEL", "model" }, { "MODEL", "lpg" }, { "VOICE", "voice" }, { "ENV", "env" },
                                            { "LFO", "lfo" },     { "CYCLE", "cycle" }, { "MOD", "mod" },  { "ASSIGN", "assign" } };
    for (const auto& n : names)
    {
        const auto list = b.pages();
        const bool second = std::string (n[1]) == "lpg";
        for (const auto& pg : list)
            if (pg.group == n[0] && pg.indexInGroup == (second ? 1 : 0)) show (b, pg);
        for (int k = 0; k < 12; ++k) b.blocks (28), b.tick();
        picture (b, folder + "/panel-" + n[1] + ".png");
    }
    b.screen->on_close (b.p);
}

// A smaller canvas (a host may clamp it): painted whole and scaled, nothing outside it, touches scaled to the page.
void testSmallCanvas()
{
    Instance a;
    a.screen->on_open (a.p, 640, 240);
    Surface s (640, 240);
    auto v = s.view();
    sixteen_screen_rect_t r[SIXTEEN_SCREEN_MAX_DIRTY] {};
    CHECK (a.screen->render (a.p, &v, true, r, SIXTEEN_SCREEN_MAX_DIRTY) == 1 && r[0].width == 640 && r[0].height == 240 && s.sound());
    CHECK (a.screen->render (a.p, &v, false, r, SIXTEEN_SCREEN_MAX_DIRTY) == 0);
    // AUX's card (the sixth), at 640 / 780 of its place: unscaled, the touch would land on MORPH's.
    a.set (ParamId::auxMix, 0.5);
    a.block();
    auto before = a.all();
    const int x = card (5).x * 640 / 780, y = card (5).y * 240 / 285;
    CHECK (a.touch (SIXTEEN_TOUCH_DOWN, x, y) && a.touch (SIXTEEN_TOUCH_MOVE, x, y - 60) && a.touch (SIXTEEN_TOUCH_UP, x, y - 60));
    a.block();
    auto after = a.all();
    CHECK (after[paramIndex (ParamId::auxMix)] > 0.5);
    after[paramIndex (ParamId::auxMix)] = before[paramIndex (ParamId::auxMix)];
    CHECK (after == before);
    CHECK (a.screen->render (a.p, &v, false, r, SIXTEEN_SCREEN_MAX_DIRTY) == 1 && s.sound());
    a.screen->on_close (a.p);
}

// Two notes of one key told apart by id (the SP-16 standard, 4.4): the older note's off leaves the newer one playing;
// the newer one's off ends it. With id -1 (as hdslaveOS and MIDI send them), an off ends the key's note as before.
void testNoteIds()
{
    auto play = [] (std::initializer_list<std::pair<uint16_t, int32_t>> events) {
        Instance a;
        Inputs in;
        for (const auto& e : events) in.note (e.first, 60, e.second);
        a.block (&in);
        float late = 0.0f; // the peak from 2.9 to 3.0 s
        for (int b = 0; b < 2100; ++b)
        {
            const float peak = a.block();
            if (b >= 2000) late = std::max (late, peak);
        }
        return late;
    };
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_OFF, 10 } }) > 0.01f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_OFF, 10 }, { CLAP_EVENT_NOTE_OFF, 11 } }) < 1e-4f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_OFF, -1 } }) < 1e-4f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, -1 }, { CLAP_EVENT_NOTE_ON, -1 }, { CLAP_EVENT_NOTE_OFF, -1 } }) < 1e-4f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_CHOKE, 10 } }) > 0.01f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_CHOKE, 11 } }) < 1e-4f);
    // The newer note's off first: the older one holds the key until its own. A choked older note holds nothing.
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_OFF, 11 } }) > 0.01f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_OFF, 11 }, { CLAP_EVENT_NOTE_OFF, 10 } }) < 1e-4f);
    CHECK (play ({ { CLAP_EVENT_NOTE_ON, 10 }, { CLAP_EVENT_NOTE_ON, 11 }, { CLAP_EVENT_NOTE_CHOKE, 10 }, { CLAP_EVENT_NOTE_OFF, 11 } }) < 1e-4f);
    // NOTE_ON with velocity 0.0 respects note_id just like NOTE_OFF.
    {
        Instance a;
        Inputs in;
        in.note (CLAP_EVENT_NOTE_ON, 60, 10, 0.8);
        in.note (CLAP_EVENT_NOTE_ON, 60, 11, 0.8);
        in.note (CLAP_EVENT_NOTE_ON, 60, 10, 0.0);
        a.block (&in);
        float late = 0.0f;
        for (int b = 0; b < 2100; ++b)
        {
            const float peak = a.block();
            if (b >= 2000) late = std::max (late, peak);
        }
        CHECK (late > 0.01f);
    }
}

void testRegressions()
{
    // 1. Same-block screen edit vs host PARAM_VALUE at frame t > 0: cancelled edit must not leak into frames 0..t-1,
    //    and a full output queue must not let p.engine diverge from out_events.
    {
        Instance a;
        a.screen->on_open (a.p, 780, 285);
        a.tap (groupTab (2).x, groupTab (2).y); // ENV tab, ENV 1 bank: card(5) is volume
        a.set (ParamId::model, 8);
        a.set (ParamId::ampMode, Amp::drone);
        a.set (ParamId::volume, 0.0);
        a.notes (CLAP_EVENT_NOTE_ON, { 60 });
        a.blocks (20);
        a.out.clear();

        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (5).x, card (5).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (5).x, card (5).y - 120));
        Inputs in;
        in.param (ParamId::volume, 0.0, 48);
        const float cancelledPeak = a.block (&in);
        CHECK (cancelledPeak == 0.0f);
        CHECK (a.out.values.empty());
        CHECK (a.get (ParamId::volume) == 0.0);
        CHECK (a.touch (SIXTEEN_TOUCH_UP, card (5).x, card (5).y - 120));
        a.block();

        // Output queue full: room for GESTURE_BEGIN only, not PARAM_VALUE -> engine stays silent until host accepts VALUE.
        a.set (ParamId::volume, 0.0);
        a.block();
        a.out.clear();
        a.out.room = 1;
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (5).x, card (5).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (5).x, card (5).y - 120));
        CHECK (a.block() == 0.0f);
        CHECK (a.out.values.empty());
        a.out.room = 100000;
        const float syncedPeak = a.block();
        CHECK (syncedPeak > 0.01f && ! a.out.values.empty());
        CHECK (a.touch (SIXTEEN_TOUCH_UP, card (5).x, card (5).y - 120));
        a.block();
        a.screen->on_close (a.p);
    }

    // 2. setAll() bumps edits.generation before finishEdit/flush and before writing p.values[]; !p.active edits apply.
    {
        Instance a;
        a.screen->on_open (a.p, 780, 285);
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (2).x, card (2).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 80));
        a.block();
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 120));
        a.out.clear();
        onFlushRequest = [&] {
            Inputs none;
            a.params->flush (a.p, &none.in, &a.out.events);
        };
        const auto* presets = static_cast<const clap_plugin_preset_load*> (a.p->get_extension (a.p, CLAP_EXT_PRESET_LOAD));
        CHECK (presets && presets->from_location (a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "saw-lead"));
        onFlushRequest = nullptr;
        CHECK (a.out.values.empty() && a.out.open.empty() && ! a.out.broken);
        a.screen->on_close (a.p);

        // Inactive screen edit updates values/engine immediately.
        Instance b;
        b.screen->on_open (b.p, 780, 285);
        b.p->stop_processing (b.p);
        b.p->deactivate (b.p);
        CHECK (b.touch (SIXTEEN_TOUCH_DOWN, card (2).x, card (2).y));
        CHECK (b.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 100));
        CHECK (b.touch (SIXTEEN_TOUCH_UP, card (2).x, card (2).y - 100));
        CHECK (b.get (ParamId::harmonics) > 0.7);
        CHECK (b.p->activate (b.p, 44100.0, 1, 64) && b.p->start_processing (b.p));
        b.screen->on_close (b.p);
    }

    // 3. paramsFlush() calls askRedraw(p) when host parameters change.
    {
        Instance a;
        a.screen->on_open (a.p, 780, 285);
        Surface s;
        frame (a, s);
        const int r0 = redraws;
        a.set (ParamId::harmonics, 0.85);
        CHECK (redraws == r0 + 1);
        a.screen->on_close (a.p);
    }

    // 4. deactivate() and reset() clear Telemetry and deactivate() requests a redraw.
    {
        Instance ref;
        ref.screen->on_open (ref.p, 780, 285);
        ref.tap (groupTab (1).x, groupTab (1).y); // VOICE tab
        Surface refSurf;
        frame (ref, refSurf);
        ref.screen->on_close (ref.p);

        Instance b;
        b.screen->on_open (b.p, 780, 285);
        b.tap (groupTab (1).x, groupTab (1).y);
        Surface s;
        frame (b, s);
        b.notes (CLAP_EVENT_NOTE_ON, { 48, 55, 60, 64 });
        b.blocks (20);
        b.tick();
        frame (b, s);
        CHECK (! s.sameCanvas (refSurf));

        const int r0 = redraws;
        b.p->stop_processing (b.p);
        b.p->deactivate (b.p);
        CHECK (redraws == r0 + 1);
        b.tick();
        frame (b, s);
        CHECK (s.sameCanvas (refSurf));

        CHECK (b.p->activate (b.p, 44100.0, 1, 64) && b.p->start_processing (b.p));
        b.notes (CLAP_EVENT_NOTE_ON, { 48, 55, 60, 64 });
        b.blocks (20);
        b.tick();
        frame (b, s);
        CHECK (! s.sameCanvas (refSurf));

        b.p->reset (b.p);
        b.tick();
        frame (b, s);
        CHECK (s.sameCanvas (refSurf));
        b.screen->on_close (b.p);
    }

    // 5. CLAP_EVENT_NOTE_EXPRESSION channel-wide PRESSURE (key == -1) & NaN guard.
    {
        Instance a;
        a.set (ParamId::model, 8);
        a.set (ParamId::ampMode, Amp::drone);
        a.set (ParamId::cutoff, 0.0);
        a.set (ParamId::assignSource0, Source::aftertouch);
        a.set (ParamId::assignTarget0, Target::cutoff);
        a.set (ParamId::assign (0, 0), 1.0);
        a.set (ParamId::assign (0, 0) + 1, 1.0);
        a.notes (CLAP_EVENT_NOTE_ON, { 60 });
        float lowPeak = 0.0f;
        for (int i = 0; i < 20; ++i) lowPeak = std::max (lowPeak, a.block());

        Inputs expr;
        expr.expression (CLAP_NOTE_EXPRESSION_PRESSURE, -1, -1, 1.0);
        a.block (&expr);
        float highPeak = 0.0f;
        for (int i = 0; i < 20; ++i) highPeak = std::max (highPeak, a.block());
        CHECK (highPeak > lowPeak * 1.5f);

        Inputs nanExpr;
        nanExpr.expression (CLAP_NOTE_EXPRESSION_PRESSURE, -1, -1, std::numeric_limits<double>::quiet_NaN());
        a.block (&nanExpr);
        for (int i = 0; i < 10; ++i) CHECK (std::isfinite (a.block()));
    }

    // 6. turnSelector / pushSelector require visible and finishEdit on active drag.
    {
        Instance a;
        CHECK (! a.screen->selector_turn (a.p, 1));
        CHECK (! a.screen->selector_push (a.p));
        a.screen->on_open (a.p, 780, 285);
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (2).x, card (2).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 60));
        a.block();
        CHECK (a.out.open.size() == 1);
        CHECK (a.screen->selector_turn (a.p, 1));
        a.block();
        CHECK (a.out.open.empty() && ! a.out.broken);
        const double h0 = a.get (ParamId::harmonics);
        a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 140);
        a.touch (SIXTEEN_TOUCH_UP, card (2).x, card (2).y - 140);
        a.block();
        CHECK (a.get (ParamId::harmonics) == h0);
        a.screen->on_close (a.p);
        CHECK (! a.screen->selector_turn (a.p, 1));
        CHECK (! a.screen->selector_push (a.p));
    }

    // 7 & 8. Reject out-of-bounds DOWN, do not clamp MOVE/UP travel past edges, refresh on Hit::nothing clearing highlight.
    {
        Instance a;
        a.screen->on_open (a.p, 780, 285);
        CHECK (! a.touch (SIXTEEN_TOUCH_DOWN, -1, 236));
        CHECK (! a.touch (SIXTEEN_TOUCH_DOWN, 780, 236));
        CHECK (! a.touch (SIXTEEN_TOUCH_DOWN, 180, -1));
        CHECK (! a.touch (SIXTEEN_TOUCH_DOWN, 180, 285));

        a.set (ParamId::harmonics, 0.0);
        a.block();
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (2).x, card (2).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, -40));
        CHECK (a.touch (SIXTEEN_TOUCH_UP, card (2).x, -40));
        a.block();
        CHECK (a.get (ParamId::harmonics) == 1.0f);

        // Stuck drag highlight cleared by DOWN on Hit::nothing refreshes screen.
        Surface s;
        frame (a, s);
        CHECK (a.touch (SIXTEEN_TOUCH_DOWN, card (2).x, card (2).y));
        CHECK (a.touch (SIXTEEN_TOUCH_MOVE, card (2).x, card (2).y - 40));
        frame (a, s);
        const int r0 = redraws;
        CHECK (! a.touch (SIXTEEN_TOUCH_DOWN, 10, 22));
        CHECK (redraws == r0 + 1);
        a.screen->on_close (a.p);
    }
}

// Version 1 (fixed 780 x 285, render every frame): true only when pixels change; the same touches.
void testVersion1()
{
    Instance a;
    a.screen1->on_open (a.p);
    CHECK (timersLive == 1);
    Surface s;
    sixteen_screen_surface_v1_t v { s.px.data(), (uint16_t) s.w, (uint16_t) s.h, (uint16_t) s.stride, 1000 };
    CHECK (a.screen1->render (a.p, &v, true) && s.sound());
    const auto before = s.px;
    CHECK (! a.screen1->render (a.p, &v, false) && s.px == before);
    CHECK (a.screen1->touch (a.p, SIXTEEN_TOUCH_V1_DOWN, groupTab (2).x, groupTab (2).y));
    a.screen1->touch (a.p, SIXTEEN_TOUCH_V1_UP, groupTab (2).x, groupTab (2).y);
    CHECK (a.screen1->render (a.p, &v, false) && s.sound());
    a.screen1->on_close (a.p);
    CHECK (timersLive == 0);
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: sp16 Nexus-sp16.clap OUT_FOLDER\n"); return 2; }
    void* library = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    const auto* entry = library ? static_cast<const clap_plugin_entry*> (dlsym (library, "clap_entry")) : nullptr;
    if (entry == nullptr || ! entry->init (argv[1])) { std::printf ("FAIL cannot load %s\n", argv[1]); return 1; }
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const auto* d = factory->get_plugin_descriptor (factory, 0);
    CHECK (d && std::strcmp (d->id, "com.hdslave.nexus") == 0 && std::strstr (d->version, "-sp16.") != nullptr);
    {
        // Nothing of the MPC's page or pads in the library.
        std::string bytes;
        if (FILE* f = std::fopen (argv[1], "rb"))
        {
            char buffer[65536];
            for (size_t n; (n = std::fread (buffer, 1, sizeof (buffer), f)) > 0;) bytes.append (buffer, n);
            std::fclose (f);
        }
        CHECK (bytes.size() > 100000);
        for (const char* text : { "melodee.screen", "sample.screen", "pad_layout" }) CHECK (bytes.find (text) == std::string::npos);
    }
    const std::string folder = argv[2];
    run ("pages", testPages);
    run ("drags", testDrags);
    run ("drift", testTapDrift);
    run ("close", testCloseMidDrag);
    run ("selector", testSelector);
    run ("state", testState);
    run ("pictures", [&] { testPictures (folder); });
    run ("small", testSmallCanvas);
    run ("version1", testVersion1);
    run ("noteids", testNoteIds);
    run ("regressions", testRegressions);
    entry->deinit();
    std::printf ("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
