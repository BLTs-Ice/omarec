#include "demo.h"

#include <array>
#include <cmath>

namespace {
constexpr int rate = 48000;

float tone(int i) {
    if (i < 0) return 0;
    const float t = float(i) / rate;
    const float envelope =
        std::clamp(.47f + .31f * std::sin(t * 2.6f) + .2f * std::sin(t * 16.5f) + .29f * std::sin(t * 6.1f), 0.f, 1.f);
    const float phase = t * 980 + 13 * std::sin(18 * t);
    return envelope * (.34f * std::sin(phase) + .18f * std::sin(phase * 2.03f) + .15f * std::sin(phase * 3));
}

void append(TakeWriter &writer, int frames) {
    const auto &take = writer.current();
    const int offset = int(take.frames % (rate * 60));
    constexpr int lag[]{0, 15, 7};
    std::vector<std::vector<float>> blocks(take.tracks.size(), std::vector<float>(frames));
    std::array<const float *, 3> pointers{};
    for (qsizetype i = 0; i < take.tracks.size(); ++i) {
        const auto &s = take.tracks[i];
        const float scale = 1.f / s.gain();
        for (int j = 0; j < frames; ++j) {
            const int sample = offset + j;
            // A distinct deterministic noise floor for each simulated mic.
            uint32_t seed = uint32_t(sample) + 0x9e3779b9u * uint32_t(s.slot + 1);
            seed = (seed ^ (seed >> 16)) * 0x7feb352du;
            seed = (seed ^ (seed >> 15)) * 0x846ca68bu;
            seed ^= seed >> 16;
            const float hiss = (float(seed >> 8) / 16777216.f - .5f) * .026f;
            blocks[i][j] = scale * (tone(sample - lag[s.slot]) + hiss);
        }
        pointers[i] = blocks[i].data();
    }
    writer.append(pointers.data(), frames);
}
} // namespace

DemoCapture::DemoCapture() : timer(new QTimer(this)) {
    timer->setInterval(40);
    timer->setTimerType(Qt::PreciseTimer);
    connect(timer, &QTimer::timeout, this, &DemoCapture::tick);
}

Sources DemoCapture::sources() {
    Sources sources;
    for (int slot = 0; slot < 3; ++slot) {
        Source s;
        s.key = QStringList{"bottom", "rear", "front"}[slot];
        s.name = "demo.array";
        s.channel = QString("AUX%1").arg(slot);
        s.slot = slot;
        s.serial = slot + 1;
        s.rawArray = true;
        s.bits = 24;
        s.format = "synthetic";
        sources.append(s);
    }
    return sources;
}

Take DemoCapture::sample(const QString &root, int seconds) {
    TakeWriter take(root, sources(), rate);
    for (int i = 0; i < seconds * 10; ++i)
        append(take, rate / 10);
    return take.finish(true);
}

void DemoCapture::open() {
    emit available(sources());
}

void DemoCapture::start(const Sources &selection, const QString &root, int durationMs) {
    try {
        writer = std::make_unique<TakeWriter>(root, selection, rate);
        limit = qint64(durationMs) * rate / 1000;
        timer->start();
        tick();
    } catch (const AudioError &error) {
        emit finished({}, QString::fromUtf8(error.what()));
    }
}

void DemoCapture::tick() {
    if (!writer) return;
    try {
        append(*writer, rate / 25);
        const auto &take = writer->current();
        QList<float> levels;
        for (const auto &s : take.tracks) {
            float peak = 0;
            for (int i = 1; i <= rate / 25; i += 4)
                peak = std::max(peak, std::abs(tone(int((take.frames - i) % (rate * 60)))));
            levels << (peak + .009f) / s.gain();
        }
        emit this->levels(take, levels);
        if (limit && take.frames >= limit) stop();
    } catch (const AudioError &error) {
        timer->stop();
        writer.reset();
        emit finished({}, QString::fromUtf8(error.what()));
    }
}

void DemoCapture::pause(bool paused) {
    if (!writer) return;
    if (paused) {
        timer->stop();
    } else {
        timer->start();
    }
    emit this->paused(paused);
}

void DemoCapture::stop() {
    if (!writer) return;
    timer->stop();
    auto active = std::move(writer);
    try {
        emit finished(active->finish(true), {});
    } catch (const AudioError &error) {
        emit finished({}, QString::fromUtf8(error.what()));
    }
}
