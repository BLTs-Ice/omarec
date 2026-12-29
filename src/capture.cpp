#include "capture.h"

#include <QSocketNotifier>
#include <QTimer>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <pipewire/filter.h>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

namespace {
using namespace Devices;

void merge(Properties &target, const spa_dict *props) {
    if (!props) return;
    const spa_dict_item *item;
    spa_dict_for_each(item, props) target.insert(QString::fromUtf8(item->key), QString::fromUtf8(item->value));
}

QString formatName(const spa_pod *param) {
    spa_audio_info_raw raw{};
    if (!param || spa_format_audio_raw_parse(param, &raw) < 0) return {};
    switch (raw.format) {
    case SPA_AUDIO_FORMAT_S16:
        return "S16";
    case SPA_AUDIO_FORMAT_S24:
        return "S24";
    case SPA_AUDIO_FORMAT_S24_32:
        return "S24_32";
    case SPA_AUDIO_FORMAT_S32:
        return "S32";
    case SPA_AUDIO_FORMAT_F32:
        return "F32";
    case SPA_AUDIO_FORMAT_F32P:
        return "F32P";
    default:
        return {};
    }
}

// One real-time producer and one disk consumer. They publish complete cycles,
// so all files begin at the same frame even when links activate out of order.
struct Ring {
    static constexpr unsigned capacity = 1u << 17;
    static constexpr unsigned mask = capacity - 1;
    std::vector<std::vector<float>> samples;
    std::vector<void *> inputs;
    std::atomic_uint head{0}, tail{0};
    std::atomic_int rate{0}, xruns{0};
    std::atomic_bool overrun{false}, badRate{false}, paused{false};
    std::atomic_bool resetClock{false};
    bool running = false;
    uint64_t expected = 0;
    pw_loop *loop = nullptr;
    spa_source *wake = nullptr;

    void process(const spa_io_position *position) noexcept {
        const uint32_t n = position->clock.duration;
        const auto clockRate = position->clock.rate;
        if (n == 0 || n > capacity || !clockRate.num) return;
        std::array<const float *, 32> data;
        bool ready = true;
        for (size_t i = 0; i < inputs.size(); ++i) {
            data[i] = static_cast<const float *>(pw_filter_get_dsp_buffer(inputs[i], n));
            ready &= data[i] != nullptr;
        }
        if (paused.load(std::memory_order_relaxed)) {
            running = false;
            return;
        }
        if (!ready) return;
        if (resetClock.exchange(false, std::memory_order_relaxed)) running = false;
        const int hz = clockRate.denom / clockRate.num;
        const int prior = rate.load(std::memory_order_relaxed);
        if ((prior && prior != hz) || hz < 8000 || hz > 192000) {
            badRate.store(true);
        } else {
            rate.store(hz, std::memory_order_relaxed);
            const unsigned start = head.load(std::memory_order_relaxed);
            if (start - tail.load(std::memory_order_acquire) > capacity - n) {
                overrun.store(true);
            } else {
                if (running &&
                    (position->clock.position != expected || (position->clock.flags & SPA_IO_CLOCK_FLAG_XRUN_RECOVER)))
                    xruns.fetch_add(1, std::memory_order_relaxed);
                expected = position->clock.position + n;
                running = true;
                const unsigned offset = start & mask;
                const unsigned first = std::min(capacity - offset, n);
                for (size_t i = 0; i < inputs.size(); ++i) {
                    std::memcpy(samples[i].data() + offset, data[i], first * sizeof(float));
                    if (n > first) std::memcpy(samples[i].data(), data[i] + first, (n - first) * sizeof(float));
                }
                head.store(start + n, std::memory_order_release);
            }
        }
        pw_loop_signal_event(loop, wake);
    }
};
} // namespace

struct PipeCapture::Graph {
    struct Node {
        Graph *graph = nullptr;
        uint32_t id = 0;
        pw_node *proxy = nullptr;
        spa_hook listener{};
        QString format;
        ~Node() {
            if (proxy) pw_proxy_destroy(reinterpret_cast<pw_proxy *>(proxy));
        }
    };

    PipeCapture *owner;
    pw_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_registry *registry = nullptr;
    spa_hook coreHook{}, registryHook{}, filterHook{};
    pw_core_events coreEvents{};
    pw_registry_events registryEvents{};
    pw_filter_events filterEvents{};
    pw_node_events nodeEvents{};
    std::unique_ptr<QSocketNotifier> notifier;
    QTimer devicesChanged, watchdog;
    Devices::Objects nodes, ports;
    std::map<uint32_t, Node> observers;
    int sync = -1;
    bool enumerated = false, offline = false;
    pw_filter *filter = nullptr;
    std::vector<pw_proxy *> links;
    std::unique_ptr<Ring> ring;
    std::unique_ptr<TakeWriter> writer;
    Sources chosen;
    QString root;
    int durationMs = 0;
    qint64 lastMeter = -1;
    QList<float> peaks;
    QString failure;
    bool finishing = false;
    quint64 generation = 0;

    explicit Graph(PipeCapture *capture) : owner(capture) {
        devicesChanged.setSingleShot(true);
        devicesChanged.setInterval(35);
        QObject::connect(&devicesChanged, &QTimer::timeout, owner, [this] {
            if (enumerated && !offline) emit owner->available(Devices::list(nodes, ports));
        });
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, owner, [this] {
            if (!enumerated) {
                offline = true;
                emit owner->unavailable(tr("PipeWire did not respond."));
            } else if (filter) {
                fail(tr("No audio arrived from the selected microphones."));
            }
        });
    }

    ~Graph() {
        notifier.reset();
        disconnectFilter();
        observers.clear();
        if (registry) pw_proxy_destroy(reinterpret_cast<pw_proxy *>(registry));
        if (core) pw_core_disconnect(core);
        if (context) pw_context_destroy(context);
        if (loop) {
            pw_loop_leave(loop);
            pw_loop_destroy(loop);
        }
    }

    bool connectServer() {
        static std::once_flag init;
        std::call_once(init, [] { pw_init(nullptr, nullptr); });
        loop = pw_loop_new(nullptr);
        if (!loop) return false;
        pw_loop_enter(loop);
        context = pw_context_new(loop, nullptr, 0);
        if (!context) return false;
        core = pw_context_connect(context, pw_properties_new(PW_KEY_APP_NAME, "Omarec", nullptr), 0);
        if (!core) return false;
        coreEvents.version = PW_VERSION_CORE_EVENTS;
        coreEvents.error = [](void *data, uint32_t id, int, int result, const char *message) {
            auto &g = *static_cast<Graph *>(data);
            if (id == PW_ID_CORE || result == -EPIPE) {
                g.offline = true;
                g.watchdog.stop();
                if (g.notifier) g.notifier->setEnabled(false);
                const auto error = tr("PipeWire disconnected.");
                g.fail(error);
                emit g.owner->unavailable(error);
            } else if (g.filter) {
                g.fail(tr("PipeWire could not connect a microphone (%1)").arg(QString::fromUtf8(message)));
            }
        };
        coreEvents.done = [](void *data, uint32_t id, int seq) {
            auto &g = *static_cast<Graph *>(data);
            if (id == PW_ID_CORE && seq == g.sync) {
                g.enumerated = true;
                g.watchdog.stop();
                g.devicesChanged.start();
            }
        };
        pw_core_add_listener(core, &coreHook, &coreEvents, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        if (!registry) return false;
        nodeEvents.version = PW_VERSION_NODE_EVENTS;
        nodeEvents.info = [](void *data, const pw_node_info *info) {
            auto &node = *static_cast<Node *>(data);
            if (info->props) {
                merge(node.graph->nodes[node.id], info->props);
                node.graph->devicesChanged.start();
            }
        };
        nodeEvents.param = [](void *data, int, uint32_t id, uint32_t, uint32_t, const spa_pod *param) {
            if (id == SPA_PARAM_Format) static_cast<Node *>(data)->format = formatName(param);
        };
        registryEvents.version = PW_VERSION_REGISTRY_EVENTS;
        registryEvents.global = [](void *data, uint32_t id, uint32_t, const char *type, uint32_t version,
                                   const spa_dict *props) {
            static_cast<Graph *>(data)->add(id, type, version, props);
        };
        registryEvents.global_remove = [](void *data, uint32_t id) { static_cast<Graph *>(data)->remove(id); };
        pw_registry_add_listener(registry, &registryHook, &registryEvents, this);
        sync = pw_core_sync(core, PW_ID_CORE, 0);
        notifier = std::make_unique<QSocketNotifier>(pw_loop_get_fd(loop), QSocketNotifier::Read);
        QObject::connect(notifier.get(), &QSocketNotifier::activated, owner, [this] { pw_loop_iterate(loop, 0); });
        watchdog.start(5000);
        return true;
    }

    void add(uint32_t id, const char *type, uint32_t version, const spa_dict *props) {
        if (!props) return;
        if (std::strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
            const char *cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
            if (!cls || !QByteArrayView(cls).startsWith("Audio/Source")) return;
            merge(nodes[id], props);
            auto &node = observers[id];
            node.id = id;
            node.graph = this;
            node.proxy = static_cast<pw_node *>(pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Node,
                                                                 std::min(version, uint32_t(PW_VERSION_NODE)), 0));
            if (node.proxy) {
                pw_node_add_listener(node.proxy, &node.listener, &nodeEvents, &node);
                uint32_t params[]{SPA_PARAM_Format};
                pw_node_subscribe_params(node.proxy, params, 1);
                if (!enumerated) sync = pw_core_sync(core, PW_ID_CORE, sync);
            }
        } else if (std::strcmp(type, PW_TYPE_INTERFACE_Port) == 0) {
            merge(ports[id], props);
            if (filter) linkPorts();
        } else
            return;
        devicesChanged.start();
    }

    void remove(uint32_t id) {
        if (!nodes.remove(id) && !ports.remove(id)) return;
        observers.erase(id);
        devicesChanged.start();
        if (filter)
            for (const auto &s : std::as_const(chosen))
                if (s.nodeId == id || s.portId == id) {
                    fail(tr("A selected microphone was disconnected."));
                    break;
                }
    }

    void start(const Sources &selection, const QString &destination, int limit) {
        if (filter) return;
        const auto inputs = Devices::list(nodes, ports);
        if (offline || !enumerated || selection.empty() || selection.size() > 32) {
            emit owner->finished({}, tr("Select between 1 and 32 microphones."));
            return;
        }
        chosen.clear();
        for (const auto &s : selection) {
            if (!inputs.contains(s) || chosen.contains(s)) {
                emit owner->finished({}, tr("The microphone selection changed. Select the inputs again."));
                return;
            }
            chosen.append(s);
        }
        ++generation;
        failure.clear();
        lastMeter = -1;
        peaks.fill(0, chosen.size());
        durationMs = limit;
        root = destination;
        ring = std::make_unique<Ring>();
        ring->loop = loop;
        ring->wake = pw_loop_add_event(loop, [](void *data, uint64_t) { static_cast<Graph *>(data)->drain(); }, this);
        // Explicit links are essential here. WirePlumber must never substitute
        // the default input, fold the array down, or follow a hot-plug event.
        filter = pw_filter_new(
            core, "Omarec",
            pw_properties_new(PW_KEY_NODE_NAME, "omarec.capture", PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                              "Capture", PW_KEY_MEDIA_CLASS, "Stream/Input/Audio", PW_KEY_NODE_AUTOCONNECT, "false",
                              PW_KEY_NODE_DONT_RECONNECT, "true", "node.dont-fallback", "true", "node.dont-move",
                              "true", PW_KEY_STREAM_DONT_REMIX, "true", PW_KEY_NODE_RATE, "1/48000",
                              PW_KEY_NODE_LOCK_RATE, "true", PW_KEY_NODE_LATENCY, "1024/48000", nullptr));
        if (!filter || !ring->wake) {
            disconnectFilter();
            emit owner->finished({}, tr("Cannot create an audio stream."));
            return;
        }
        filterEvents.version = PW_VERSION_FILTER_EVENTS;
        filterEvents.state_changed = [](void *data, pw_filter_state, pw_filter_state state, const char *) {
            auto &g = *static_cast<Graph *>(data);
            if (state == PW_FILTER_STATE_ERROR || state == PW_FILTER_STATE_UNCONNECTED)
                g.fail(tr("The audio stream was interrupted."));
            if (state == PW_FILTER_STATE_PAUSED) g.linkPorts();
        };
        filterEvents.process = [](void *data, spa_io_position *position) {
            static_cast<Graph *>(data)->ring->process(position);
        };
        pw_filter_add_listener(filter, &filterHook, &filterEvents, this);
        for (const auto &source : std::as_const(chosen)) {
            auto *port =
                pw_filter_add_port(filter, PW_DIRECTION_INPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 1,
                                   pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio", PW_KEY_PORT_NAME,
                                                     source.key.toUtf8().constData(), PW_KEY_AUDIO_CHANNEL,
                                                     source.channel.toUtf8().constData(), nullptr),
                                   nullptr, 0);
            if (!port) {
                fail(tr("Cannot create an audio stream."));
                return;
            }
            ring->inputs.push_back(port);
            ring->samples.emplace_back(Ring::capacity);
        }
        if (pw_filter_connect(filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0)
            fail(tr("Cannot create an audio stream."));
        watchdog.start(5000);
    }

    void linkPorts() {
        if (!filter || !links.empty() || finishing || !failure.isEmpty()) return;
        const uint32_t id = pw_filter_get_node_id(filter);
        if (id == PW_ID_ANY) return;
        QMap<QString, uint32_t> mine;
        for (auto it = ports.cbegin(); it != ports.cend(); ++it)
            if (it->value("node.id").toUInt() == id && it->value("port.direction") == "in")
                mine.insert(it->value("port.name"), it.key());
        for (const auto &s : std::as_const(chosen))
            if (!mine.contains(s.key)) return;
        for (const auto &s : std::as_const(chosen)) {
            if (ports.value(s.portId).value("object.serial").toULongLong() != s.serial) {
                fail(tr("A selected microphone was disconnected."));
                return;
            }
            auto *props = pw_properties_new(PW_KEY_OBJECT_LINGER, "false", nullptr);
            pw_properties_setf(props, PW_KEY_LINK_OUTPUT_NODE, "%u", s.nodeId);
            pw_properties_setf(props, PW_KEY_LINK_OUTPUT_PORT, "%u", s.portId);
            pw_properties_setf(props, PW_KEY_LINK_INPUT_NODE, "%u", id);
            pw_properties_setf(props, PW_KEY_LINK_INPUT_PORT, "%u", mine.value(s.key));
            auto *proxy = static_cast<pw_proxy *>(
                pw_core_create_object(core, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props->dict, 0));
            pw_properties_free(props);
            if (!proxy) {
                fail(tr("Cannot link the selected microphones."));
                return;
            }
            links.push_back(proxy);
        }
    }

    void drain() {
        if (!ring || !failure.isEmpty()) return;
        try {
            auto cursor = ring->tail.load(std::memory_order_relaxed);
            const unsigned end = ring->head.load(std::memory_order_acquire);
            const int rate = ring->rate.load();
            if (ring->badRate.load()) {
                fail(tr("The audio sample rate changed."));
                return;
            }
            if (ring->overrun.load()) {
                fail(tr("Storage could not keep up with the recording."));
                return;
            }
            if (cursor == end) return;
            if (!writer) {
                for (auto &s : chosen) {
                    s.format = Devices::activePcm(nodes.value(s.nodeId), owner->asoundDirectory);
                    const auto observer = observers.find(s.nodeId);
                    if (s.format.isEmpty() && observer != observers.end()) s.format = observer->second.format;
                    s.bits = Devices::precision(s, s.format);
                }
                writer = std::make_unique<TakeWriter>(root, chosen, rate);
            }
            if (!ring->paused.load()) watchdog.start(3000);
            const qint64 limit = qint64(durationMs) * rate / 1000;
            while (cursor != end) {
                const unsigned offset = cursor & Ring::mask;
                int count = int(std::min(end - cursor, Ring::capacity - offset));
                if (limit > 0) count = int(std::min<qint64>(count, limit - writer->current().frames));
                if (count <= 0) break;
                std::array<const float *, 32> audio;
                for (qsizetype i = 0; i < chosen.size(); ++i) {
                    audio[i] = ring->samples[i].data() + offset;
                    for (int j = 0; j < count; ++j)
                        peaks[i] = std::max(peaks[i], std::abs(audio[i][j]));
                }
                writer->append(audio.data(), count);
                cursor += count;
                ring->tail.store(cursor, std::memory_order_release);
            }
            const auto &take = writer->current();
            if (lastMeter < 0 || take.frames - lastMeter >= rate / 24) {
                emit owner->levels(take, peaks);
                lastMeter = take.frames;
                peaks.fill(0);
            }
            if (limit && take.frames >= limit) queueStop();
        } catch (const AudioError &error) {
            fail(QString::fromUtf8(error.what()));
        }
    }

    void queueStop() {
        if (!finishing)
            QTimer::singleShot(0, owner, [capture = owner, gen = generation] {
                if (capture->graph && capture->graph->generation == gen) capture->graph->finish();
            });
    }

    void fail(const QString &message) {
        if ((!filter && !finishing) || !failure.isEmpty()) return;
        failure = message;
        if (!finishing) queueStop();
    }

    void disconnectFilter() {
        for (auto *link : links)
            pw_proxy_destroy(link);
        links.clear();
        if (filter) {
            spa_hook_remove(&filterHook);
            pw_filter_destroy(filter);
            filter = nullptr;
        }
        if (ring && ring->wake) {
            pw_loop_destroy_source(loop, ring->wake);
            ring->wake = nullptr;
        }
    }

    void finish() {
        if (!filter || finishing) return;
        finishing = true;
        disconnectFilter();
        drain();
        watchdog.stop();
        Take result;
        if (writer) {
            try {
                result = writer->finish(failure.isEmpty(), ring->xruns.load());
            } catch (const AudioError &error) {
                failure = QString::fromUtf8(error.what());
            }
        }
        writer.reset();
        ring.reset();
        finishing = false;
        emit owner->finished(result, failure);
    }

    void pause(bool pause) {
        if (!filter || !writer || !failure.isEmpty()) return;
        if (!pause) ring->resetClock.store(true);
        ring->paused.store(pause);
        if (pw_filter_set_active(filter, !pause) < 0) {
            fail(tr("Cannot change the recording state."));
            return;
        }
        if (pause) {
            watchdog.stop();
        } else {
            watchdog.start(5000);
        }
        emit owner->paused(pause);
    }
};

PipeCapture::PipeCapture(QString asoundDirectory) : asoundDirectory(std::move(asoundDirectory)) {}
PipeCapture::~PipeCapture() = default;

void PipeCapture::open() {
    if (graph && graph->filter) return;
    graph = std::make_unique<Graph>(this);
    if (!graph->connectServer()) {
        graph.reset();
        emit unavailable(tr("Cannot connect to PipeWire."));
    }
}

void PipeCapture::start(const Sources &selected, const QString &root, int durationMs) {
    if (graph)
        graph->start(selected, root, durationMs);
    else
        emit finished({}, tr("Cannot connect to PipeWire."));
}

void PipeCapture::pause(bool pause) {
    if (graph) graph->pause(pause);
}

void PipeCapture::stop() {
    if (graph) graph->finish();
}
