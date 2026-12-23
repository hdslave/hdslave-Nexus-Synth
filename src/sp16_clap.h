// The SP-16 edition's CLAP side of its page (sp16.h): org.sixteen.screen/2 (and /1 for older hosts), the encoders'
// remote-controls pages, the redraw timer, and edits from the touch screen and the selector. Included by nexus.cpp
// after Plugin, only with NEXUS_SP16.
//
// Edits: the main thread changes a value at once (values[], picked up by the next process), and queues the gesture's
// begin, its values and its end for the audio thread, which hands them to the host as output events (from process, or
// from flush when the host asks). A state or preset loaded in between drops the values still queued; a value the host
// itself sends in the same block wins over a queued one. A finished edit marks the project dirty.
#pragma once

void initEditor (Plugin& p)
{
    auto ext = [&] (const char* id) { return p.host->get_extension (p.host, id); };
    auto& ed = p.editor;
    const auto* d = static_cast<const sixteen_host_screen_t*> (ext (SIXTEEN_EXT_SCREEN_HOST));
    if (d != nullptr && d->struct_size >= sizeof (*d) && d->version >= SIXTEEN_SCREEN_VERSION && d->request_redraw != nullptr) ed.display = d;
    ed.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS));
    if (ed.remote == nullptr) ed.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    ed.timers = static_cast<const clap_host_timer_support*> (ext (CLAP_EXT_TIMER_SUPPORT));
    ed.state = static_cast<const clap_host_state*> (ext (CLAP_EXT_STATE));
}

// Any thread: the page wants a new frame (one request until the host renders).
void askRedraw (Plugin& p)
{
    auto& ed = p.editor;
    if (ed.display == nullptr || ! ed.visible.load (std::memory_order_acquire)) return;
    std::atomic_thread_fence (std::memory_order_seq_cst);
    if (! ed.asked.exchange (true, std::memory_order_acq_rel)) ed.display->request_redraw (p.host);
}

// Main thread, after a touch or the selector: a new frame at once if the page now looks different (not at the next tick).
void refresh (Plugin& p)
{
    if (p.editor.visible.load (std::memory_order_acquire) && p.panel.stale()) askRedraw (p);
}

void wakeEditor (Plugin& p)
{
    if (p.hostParams != nullptr && p.hostParams->request_flush != nullptr) p.hostParams->request_flush (p.host);
    if (p.active && p.host->request_process != nullptr) p.host->request_process (p.host);
}

// Ends the gesture open now, if any; mark: tell the host the project changed (not when a load replaced the values).
void endGesture (Plugin& p, bool mark = true)
{
    auto& ed = p.editor;
    auto& q = ed.edits;
    if (q.open == CLAP_INVALID_ID) return;
    q.push (q.open, CLAP_EVENT_PARAM_GESTURE_END);
    q.open = CLAP_INVALID_ID;
    if (mark && q.changed && ed.state != nullptr && ed.state->mark_dirty != nullptr) ed.state->mark_dirty (p.host);
    q.changed = false;
    wakeEditor (p);
}

// The finger lets go (or the page closes, or a load replaces the values): its gesture ends.
void finishEdit (Plugin& p, bool mark = true)
{
    p.editor.finger.down = false;
    p.panel.dragSlot = p.panel.dragCell = p.panel.dragLabel = -1;
    endGesture (p, mark);
}

// Sets a value from the page, in a gesture on its parameter (opened at its first change). final: the gesture's last
// value, sent even when the queue is short (it always keeps room for the end).
void editTo (Plugin& p, clap_id id, float v, bool final)
{
    using namespace nexus;
    const int index = paramIndex (id);
    if (index < 0) return;
    auto& q = p.editor.edits;
    v = clampParam (paramTable[index], v);
    if (q.open != id)
    {
        if (v == p.values[index].load (std::memory_order_relaxed)) return;
        endGesture (p);
        if (q.room() < (final ? 3u : 4u)) return;
        q.push (id, CLAP_EVENT_PARAM_GESTURE_BEGIN);
        q.open = id, q.last = p.values[index].load (std::memory_order_relaxed);
    }
    if (v == q.last || q.room() < (final ? 2u : 3u)) return;
    q.last = v;
    p.values[index].store (v, std::memory_order_relaxed);
    if (! p.active) p.applied[index] = v, p.engine.set ((uint32_t) index, v);
    q.push (id, CLAP_EVENT_PARAM_VALUE, v);
    q.changed = true;
}

// [audio thread, or flush] Applies a sent edit from the queue so out_events and engine stay in lockstep.
void applyEdit (Plugin& p, clap_id id, float value)
{
    const int index = nexus::paramIndex (id);
    if (index < 0) return;
    const bool moved = p.applied[index] != value;
    p.values[index].store (value, std::memory_order_relaxed);
    p.applied[index] = value;
    p.engine.set ((uint32_t) index, value);
    p.valuesMoved |= moved;
}

// A value set in one go (a tap, the selector): begin, value, end.
void setOnce (Plugin& p, clap_id id, float v)
{
    endGesture (p);
    editTo (p, id, v, true);
    endGesture (p);
}

void suggestPage (Plugin& p)
{
    auto& ed = p.editor;
    if (ed.remote != nullptr && ed.remote->suggest_page != nullptr) ed.remote->suggest_page (p.host, nexus::sp16::pageIdOf (p.panel.bank()));
}

// A state or a preset replaced every value: a gesture in progress ends unmarked and its queued values are dropped.
void editorLoaded (Plugin& p)
{
    p.editor.edits.generation.fetch_add (1, std::memory_order_acq_rel);
    finishEdit (p, false);
}

Plugin& instance (const void* raw) { return of (static_cast<const clap_plugin*> (raw)); }

const clap_plugin_remote_controls remoteControls {
    [] (const clap_plugin*) -> uint32_t { return (uint32_t) nexus::sp16::bankCount; },
    [] (const clap_plugin*, uint32_t i, clap_remote_controls_page* page) -> bool {
        using namespace nexus::sp16;
        if (page == nullptr || i >= (uint32_t) bankCount) return false;
        *page = {};
        const Bank& b = banks[i];
        std::snprintf (page->section_name, sizeof (page->section_name), "%s", nexus::pageNames[b.group]);
        std::snprintf (page->page_name, sizeof (page->page_name), "%s", b.title);
        page->page_id = pageIdOf ((int) i);
        for (int k = 0; k < CLAP_REMOTE_CONTROLS_COUNT; ++k) page->param_ids[k] = k < 6 ? b.ids[k] : CLAP_INVALID_ID;
        page->is_for_preset = false;
        return true;
    },
};

const clap_plugin_timer_support timerSupport {
    [] (const clap_plugin* plugin, clap_id id) {
        auto& p = of (plugin);
        if (id != p.editor.timer || ! p.editor.visible.load (std::memory_order_acquire)) return;
        p.panel.sample();
        if (p.panel.stale()) askRedraw (p);
    },
};

void closeScreen (const void* raw)
{
    auto& p = instance (raw);
    auto& ed = p.editor;
    ed.visible.store (false, std::memory_order_release);
    p.telemetry.visible.store (false, std::memory_order_release);
    finishEdit (p); // no touch-up arrives after on_close
    if (ed.timer != CLAP_INVALID_ID && ed.timers != nullptr && ed.timers->unregister_timer != nullptr) ed.timers->unregister_timer (p.host, ed.timer);
    ed.timer = CLAP_INVALID_ID;
    ed.ticking.store (false, std::memory_order_relaxed);
    ed.page.reset();
    ed.w = ed.h = 0;
}

void openScreen (const void* raw, uint16_t w, uint16_t h)
{
    using namespace nexus::sp16;
    auto& p = instance (raw);
    auto& ed = p.editor;
    if (ed.visible.load (std::memory_order_acquire)) closeScreen (raw);
    ed.w = w, ed.h = h;
    if (w != width || h != height) ed.page.reset (new (std::nothrow) uint32_t[(size_t) width * height]);
    p.panel.invalidate();
    p.panel.sample();
    if (ed.timers != nullptr && ed.timers->register_timer != nullptr && ed.timers->unregister_timer != nullptr
        && ! ed.timers->register_timer (p.host, 40, &ed.timer))
        ed.timer = CLAP_INVALID_ID;
    ed.ticking.store (ed.timer != CLAP_INVALID_ID, std::memory_order_relaxed);
    ed.asked.store (false, std::memory_order_release);
    ed.visible.store (true, std::memory_order_release);
    p.telemetry.visible.store (true, std::memory_order_release);
    suggestPage (p);
    askRedraw (p);
}

uint32_t renderScreen (const void* raw, const sixteen_screen_surface_t* surface, bool force, sixteen_screen_rect_t* rects, uint32_t maxDirty)
{
    using namespace nexus::sp16;
    if (surface == nullptr || surface->struct_size < sizeof (*surface) || surface->version < SIXTEEN_SCREEN_VERSION || surface->pixels == nullptr
        || rects == nullptr || maxDirty == 0 || surface->width == 0 || surface->height == 0 || surface->stride < surface->width)
        return 0;
    auto& p = instance (raw);
    auto& ed = p.editor;
    if (! ed.visible.load (std::memory_order_acquire)) return 0;
    ed.asked.store (false, std::memory_order_release);
    std::atomic_thread_fence (std::memory_order_seq_cst);
    if (ed.timer == CLAP_INVALID_ID) p.panel.sample(); // no timer: each frame samples the telemetry itself
    Rect r[SIXTEEN_SCREEN_MAX_DIRTY];
    if (surface->width == width && surface->height == height)
    {
        const uint32_t n = p.panel.render (surface->pixels, surface->stride, force, r, std::min<uint32_t> (maxDirty, SIXTEEN_SCREEN_MAX_DIRTY));
        for (uint32_t i = 0; i < n; ++i)
            rects[i] = { (int16_t) r[i].x, (int16_t) r[i].y, (uint16_t) r[i].w, (uint16_t) r[i].h };
        return n;
    }
    // A smaller canvas: the page painted at its own size, then scaled to the canvas (nearest pixel), whole.
    if (! ed.page) return 0;
    if (p.panel.render (ed.page.get(), width, force, r, 1) == 0 && ! force) return 0;
    const int w = surface->width, h = surface->height;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            surface->pixels[(size_t) y * surface->stride + (size_t) x] = ed.page[(size_t) (y * height / h) * width + (size_t) (x * width / w)];
    rects[0] = { 0, 0, (uint16_t) w, (uint16_t) h };
    return 1;
}

bool touchAt (const void* raw, int32_t phase, int32_t sx, int32_t sy);
bool touchScreen (const void* raw, int32_t phase, int32_t sx, int32_t sy)
{
    const bool used = touchAt (raw, phase, sx, sy);
    if (used) refresh (instance (raw));
    return used;
}

bool touchAt (const void* raw, int32_t phase, int32_t sx, int32_t sy)
{
    using namespace nexus;
    using namespace nexus::sp16;
    using namespace sp16glue;
    auto& p = instance (raw);
    auto& ed = p.editor;
    auto& f = ed.finger;
    auto& panel = p.panel;
    if (! ed.visible.load (std::memory_order_acquire) || ed.w == 0 || ed.h == 0 || phase < SIXTEEN_TOUCH_DOWN || phase > SIXTEEN_TOUCH_UP) return false;
    if (phase == SIXTEEN_TOUCH_DOWN && (sx < 0 || sx >= ed.w || sy < 0 || sy >= ed.h)) return false;
    const int x = (int) ((int64_t) sx * width / ed.w), y = (int) ((int64_t) sy * height / ed.h);
    const bool up = phase == SIXTEEN_TOUCH_UP;
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        finishEdit (p);
        f = {};
        f.x0 = x, f.y0 = y, f.hit = panel.hit (x, y);
        switch (f.hit.kind)
        {
            case Hit::nothing: refresh (p); return false;
            case Hit::groupTab: panel.selectGroup (f.hit.index), suggestPage (p); return true;
            case Hit::bankTab: case Hit::picture: panel.selectBank (f.hit.index), suggestPage (p); return true;
            case Hit::modelTile: setOnce (p, ParamId::model, (float) f.hit.index); return true;
            case Hit::rowLabel:
                if (f.hit.id == none) { panel.selectBank (firstBank (gMod) + f.hit.index), suggestPage (p); return true; }
                panel.dragLabel = f.hit.index;
                break;
            case Hit::colLabel: panel.dragLabel = 4 + f.hit.index; break;
            case Hit::card: panel.dragSlot = f.hit.index; break;
            case Hit::cell: panel.dragCell = f.hit.index; break;
        }
        f.down = true;
        f.origin = p.values[paramIndex (f.hit.id)].load (std::memory_order_relaxed);
        return true;
    }
    if (! f.down) return false;
    const Param& info = paramTable[paramIndex (f.hit.id)];
    const int dx = x - f.x0, dy = f.y0 - y, still = f.hit.kind == Hit::cell || info.kind == Kind::choice ? tapSlop : slop;
    if (f.axis == 0 && std::max (std::abs (dx), std::abs (dy)) > still) f.axis = std::abs (dy) > std::abs (dx) ? 2 : 1;
    if (f.axis != 0)
    {
        const int d = f.axis == 2 ? dy : dx, travel = d > 0 ? std::max (0, d - still) : std::min (0, d + still);
        const float step = info.kind == Kind::continuous ? (info.max - info.min) / continuousSpan
                                                         : 1.0f / (info.kind == Kind::integer ? integerStep : choiceStep);
        editTo (p, f.hit.id, f.origin + (float) travel * step, up);
    }
    else if (up)
    {
        // A tap: a cell's route switches on or off, a choice takes its next value; a knob stays.
        if (f.hit.kind == Hit::cell)
        {
            const clap_id sw = f.hit.id + 1;
            setOnce (p, sw, p.values[paramIndex (sw)].load (std::memory_order_relaxed) >= 0.5f ? 0.0f : 1.0f);
        }
        else if (info.kind == Kind::choice)
            setOnce (p, f.hit.id, f.origin >= info.max ? info.min : f.origin + 1.0f);
    }
    if (up) finishEdit (p);
    else if (ed.edits.open != CLAP_INVALID_ID) wakeEditor (p);
    return true;
}

// The selector: turning steps through the models, pushing through the tabs.
bool turnSelector (const void* raw, int32_t delta)
{
    using namespace nexus;
    auto& p = instance (raw);
    if (! p.editor.visible.load (std::memory_order_acquire) || delta == 0) return false;
    finishEdit (p);
    const int now = (int) p.values[ParamId::model].load (std::memory_order_relaxed);
    setOnce (p, ParamId::model, (float) (((now + delta) % modelCount + modelCount) % modelCount));
    refresh (p);
    return true;
}

bool pushSelector (const void* raw)
{
    auto& p = instance (raw);
    if (! p.editor.visible.load (std::memory_order_acquire)) return false;
    finishEdit (p);
    p.panel.selectGroup ((p.panel.group + 1) % nexus::sp16::groupCount);
    suggestPage (p);
    refresh (p);
    return true;
}

const sixteen_plugin_screen_t screen2 {
    sizeof (sixteen_plugin_screen_t), SIXTEEN_SCREEN_VERSION,
    [] (const void*, uint16_t* w, uint16_t* h) {
        if (w == nullptr || h == nullptr) return false;
        *w = nexus::sp16::width, *h = nexus::sp16::height;
        return true;
    },
    openScreen, closeScreen, renderScreen, touchScreen, turnSelector, pushSelector,
};

const sixteen_plugin_screen_v1_t screen1 {
    [] (const void* raw) { openScreen (raw, nexus::sp16::width, nexus::sp16::height); },
    closeScreen,
    [] (const void* raw, const sixteen_screen_surface_v1_t* s, bool force) {
        if (s == nullptr) return false;
        const sixteen_screen_surface_t v2 { sizeof (sixteen_screen_surface_t), SIXTEEN_SCREEN_VERSION, s->pixels, s->width, s->height, s->stride, 0, s->now_ms };
        sixteen_screen_rect_t rect {};
        return renderScreen (raw, &v2, force, &rect, 1) > 0;
    },
    touchScreen, turnSelector, pushSelector,
    [] (const void* raw, uint32_t* knobs, char* tab) {
        if (knobs == nullptr || tab == nullptr) return false;
        const auto& b = instance (raw).panel.bankNow();
        for (int k = 0; k < SIXTEEN_SCREEN_V1_KNOB_COUNT; ++k) knobs[k] = b.ids[k];
        std::snprintf (tab, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE, "%s", b.title);
        return true;
    },
};
