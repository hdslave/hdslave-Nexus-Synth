// The SP-16 edition's editing state (sp16_clap.h uses it): the queue of edits for the host, the finger on the page,
// and the host's screen, remote-controls, timer and state extensions. Included by nexus.cpp before Plugin, only with
// NEXUS_SP16.
#pragma once

namespace sp16glue
{
// Values, gesture begins and ends from the main thread to the audio thread (one producer, one consumer).
struct Edits
{
    struct Event { clap_id id; uint16_t type; float value; unsigned generation; bool cancelled; };
    static constexpr unsigned capacity = 256;
    Event items[capacity] {};
    std::atomic<unsigned> written { 0 }, read { 0 }, generation { 0 };
    // [main thread] The gesture open now, the value last sent in it, and whether it changed anything.
    clap_id open = CLAP_INVALID_ID;
    float last = 0.0f;
    bool changed = false;

    unsigned room() const { return capacity - (written.load (std::memory_order_relaxed) - read.load (std::memory_order_acquire)); }
    void push (clap_id id, uint16_t type, float value = 0.0f)
    {
        const unsigned at = written.load (std::memory_order_relaxed);
        items[at % capacity] = { id, type, value, generation.load (std::memory_order_relaxed), false };
        written.store (at + 1, std::memory_order_release);
    }
    // [audio thread, or flush] Hands the queue to the host, as far as it takes it; asks to be called again otherwise.
    template <typename Apply>
    void send (const clap_host* host, const clap_input_events* in, const clap_output_events* out, Apply&& apply)
    {
        const unsigned end = written.load (std::memory_order_acquire);
        unsigned r = read.load (std::memory_order_relaxed);
        if (r == end) return;
        if (in != nullptr)
        {
            const uint32_t count = in->size (in);
            for (uint32_t i = 0; i < count; ++i)
            {
                const auto* h = in->get (in, i);
                if (h == nullptr || h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE || h->size < sizeof (clap_event_param_value))
                    continue;
                const clap_id id = reinterpret_cast<const clap_event_param_value*> (h)->param_id;
                for (unsigned k = r; k != end; ++k)
                    if (items[k % capacity].type == CLAP_EVENT_PARAM_VALUE && items[k % capacity].id == id) items[k % capacity].cancelled = true;
            }
        }
        while (r != end && out != nullptr && out->try_push != nullptr)
        {
            const Event& e = items[r % capacity];
            if (e.type == CLAP_EVENT_PARAM_VALUE)
            {
                if (! e.cancelled && e.generation == generation.load (std::memory_order_acquire))
                {
                    clap_event_param_value v {};
                    v.header = { sizeof (v), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_IS_LIVE };
                    v.param_id = e.id;
                    v.note_id = v.port_index = v.channel = v.key = -1;
                    v.value = e.value;
                    if (! out->try_push (out, &v.header)) break;
                    apply (e.id, e.value);
                }
            }
            else
            {
                clap_event_param_gesture g { { sizeof (g), 0, CLAP_CORE_EVENT_SPACE_ID, e.type, CLAP_EVENT_IS_LIVE }, e.id };
                if (! out->try_push (out, &g.header)) break;
            }
            ++r;
        }
        read.store (r, std::memory_order_release);
        if (r != end && host->request_callback != nullptr) host->request_callback (host);
    }
};

// A finger on the page: what it came down on, where, and the value it started from.
struct Finger
{
    bool down = false;
    int x0 = 0, y0 = 0, axis = 0; // axis: 0 not yet moved past the slop, 1 across, 2 up and down
    nexus::sp16::Hit hit;
    float origin = 0.0f;
};
// Travel before a touch counts as a drag (the resistive panel moves under a still finger), and the drag's scale.
constexpr int slop = 18;
constexpr int tapSlop = 25; // the same where a tap does something (a choice, a route): it may drift that far and still be a tap
constexpr float continuousSpan = 240.0f, integerStep = 12.0f, choiceStep = 16.0f;

struct Editor
{
    const sixteen_host_screen_t* display = nullptr;
    const clap_host_remote_controls* remote = nullptr;
    const clap_host_timer_support* timers = nullptr;
    const clap_host_state* state = nullptr;
    Edits edits;
    Finger finger;
    std::atomic<bool> visible { false }, asked { false };
    clap_id timer = CLAP_INVALID_ID;
    std::atomic<bool> ticking { false }; // a timer paces the redraws (otherwise process asks for them)
    uint16_t w = 0, h = 0;
    std::unique_ptr<uint32_t[]> page; // the page painted at its own size, for a smaller canvas
};
} // namespace sp16glue
