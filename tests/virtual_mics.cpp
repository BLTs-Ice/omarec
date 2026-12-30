// Four distinct waveforms, clocked by the private PipeWire daemon in isolated.py.
// Slot 3 must stay independent of the front channel and the separate USB input.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>
#include <string>

struct Source {
    std::array<void *, 4> ports{};
    unsigned count = 4;
    unsigned phase = 0;
    unsigned slot = 0;
    pw_loop *loop = nullptr;
    spa_source *signal = nullptr;
    bool heard = false;
    int pcm = 0;
    static void process(void *data, spa_io_position *position) {
        auto &s = *static_cast<Source *>(data);
        const unsigned n = position->clock.duration;
        for (unsigned c = 0; c < s.count; ++c) {
            auto *out = static_cast<float *>(pw_filter_get_dsp_buffer(s.ports[c], n));
            if (!out) continue;
            if (s.slot == 4) {
                for (unsigned i = 0; i < n; ++i) {
                    if (!s.heard && std::abs(out[i]) > .02f) {
                        s.heard = true;
                        pw_loop_signal_event(s.loop, s.signal);
                    }
                }
                continue;
            }
            for (unsigned i = 0; i < n; ++i) {
                const auto t = (s.phase + i) % 1024;
                if (s.pcm == 16)
                    out[i] = (int(c + 1) * 512 + int(t % 32) - 16) / 32768.f;
                else
                    out[i] = (int(c + s.slot + 1) * 65536 + int(t) - 512) / 8388608.f;
            }
        }
        s.phase += n;
    }
};

int main(int argc, char **argv) {
    const char *remote = std::getenv("PIPEWIRE_REMOTE");
    if (!remote || std::strcmp(remote, "omarec-test-pw") || !std::getenv("PIPEWIRE_RUNTIME_DIR")) return 1;
    pw_init(nullptr, nullptr);
    auto *main = pw_main_loop_new(nullptr);
    Source source;
    pw_filter_events events{};
    events.version = PW_VERSION_FILTER_EVENTS;
    events.process = &Source::process;
    const char *name = "omarchy.cs42l75.array";
    const char *cls = "Audio/Source/Internal";
    if (argc == 2 && std::strncmp(argv[1], "pcm", 3) == 0) {
        source.pcm = std::atoi(argv[1] + 3);
        if (source.pcm != 16 && source.pcm != 24) return 1;
    } else if (argc == 2) {
        source.count = 1;
        source.slot = std::atoi(argv[1]);
        const char *aliases[]{"alsa_input.platform-sound.HiFi__Mic__source", "omarchy.cs42l75.rear",
                              "omarchy.cs42l75.front", "omarchy.cs42l75.bottom-right",
                              "omarec-test-sink", "alsa_input.synthetic-usb"};
        if (source.slot > 5) return 1;
        name = aliases[source.slot];
        cls = source.slot == 4 ? "Audio/Sink" : "Audio/Source";
        if (source.slot == 4) {
            source.loop = pw_main_loop_get_loop(main);
            source.signal = pw_loop_add_event(
                source.loop,
                [](void *, uint64_t) {
                    std::puts("heard");
                    std::fflush(stdout);
                },
                nullptr);
        }
    }
    auto *props = pw_properties_new(PW_KEY_NODE_NAME, name, PW_KEY_MEDIA_CLASS, cls, PW_KEY_NODE_AUTOCONNECT, "false",
                                    PW_KEY_NODE_WANT_DRIVER, "true", PW_KEY_NODE_DESCRIPTION, "Synthetic source",
                                    PW_KEY_NODE_VIRTUAL, "false", nullptr);
    if (source.count == 1 && source.slot < 4) pw_properties_set(props, "omarchy.microphone.gain-applied", "true");
    if (source.pcm) pw_properties_set(props, "api.alsa.path", "hw:OmarecTest,2");
    auto *filter = pw_filter_new_simple(pw_main_loop_get_loop(main), name, props, &events, &source);
    if (!filter) return 2;
    for (unsigned c = 0; c < source.count; ++c) {
        const auto label = source.count == 1 ? "MONO" : "AUX" + std::to_string(c);
        source.ports[c] = pw_filter_add_port(
            filter, source.slot == 4 ? PW_DIRECTION_INPUT : PW_DIRECTION_OUTPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 1,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_AUDIO_CHANNEL, label.c_str(),
                              PW_KEY_PORT_NAME, ((source.slot == 4 ? "playback_" : "capture_") + label).c_str(),
                              nullptr),
            nullptr, 0);
        if (!source.ports[c]) return 3;
    }
    if (pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) return 4;
    pw_main_loop_run(main);
    pw_filter_destroy(filter);
    pw_main_loop_destroy(main);
    return 0;
}
