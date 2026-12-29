#include "render.h"
#include "noise.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr int bins = 320;

float correlation(const float *a, const float *b, int count, int stride) {
    double xy = 0, xx = 0, yy = 0, x = 0, y = 0;
    const int n = (count + stride - 1) / stride;
    for (int i = 0; i < count; i += stride) {
        x += a[i];
        y += b[i];
        xx += a[i] * a[i];
        yy += b[i] * b[i];
        xy += a[i] * b[i];
    }
    const double variance = std::max(0., xx - x * x / n) * std::max(0., yy - y * y / n);
    if (variance < 1e-24) return 0;
    return float((xy - x * y / n) / std::sqrt(variance));
}

float rms(const float *x, int n) {
    double sum = 0;
    for (int i = 0; i < n; ++i)
        sum += x[i] * x[i];
    return std::sqrt(sum / n);
}

struct Track {
    Source source;
    AudioFile file;
    std::vector<float> buffer;
    float gain = 1, floor = 0, quality = 0;
    float weight = 0, lastWeight = 0;
    int delay = 0, lastDelay = 0;
    int polarity = 1, lastPolarity = 1;

    Track(const Take &t, const Source &s) : source(s), file(t.file(s.key)) {}

    void analyse() {
        // Sampling a bounded number of short windows keeps preparation time
        // independent of the duration, including on memory-constrained phones.
        const int length = int(std::min<qint64>(file.rate() / 40, file.frames()));
        const int n = int(std::clamp<qint64>(file.frames() / length, 1, 72));
        std::vector<float> levels(n);
        buffer.resize(length);
        float peak = 0;
        int clipped = 0;
        for (int i = 0; i < n; ++i) {
            file.seek((file.frames() - length) * i / std::max(n - 1, 1));
            file.read(buffer.data(), length);
            levels[i] = rms(buffer.data(), length);
            for (float v : buffer) {
                peak = std::max(peak, std::abs(v));
                if (std::abs(v) > .998f) ++clipped;
            }
        }
        std::sort(levels.begin(), levels.end());
        gain = std::min(source.gain(), .93f / std::max(peak, .00001f));
        floor = levels[n / 8] * gain;
        const float active = levels[n * 9 / 10] * gain;
        const float snr = std::clamp((active + .0001f) / (floor + .0001f), 1.f, 24.f);
        const float distortion = 1.f + 80.f * clipped / (n * length);
        quality = std::sqrt(snr) * std::min(1.f, active * 400.f) / distortion;
    }

    const float *block(qint64 offset, int n, int margin) {
        const int lead = int(std::min<qint64>(offset, margin));
        const int count = int(std::min<qint64>(file.frames() - offset, n + margin)) + lead;
        buffer.assign(n + 2 * margin, 0.f);
        file.seek(offset - lead);
        file.read(buffer.data() + margin - lead, count);
        for (float &v : buffer)
            v = std::isfinite(v) ? v * gain : 0.f;
        return buffer.data() + margin;
    }
};

void protectOriginals(const Take &take, const QString &path) {
    const QFileInfo target(path);
    if (!take.valid() || path.isEmpty() || target.isSymLink() ||
        (!path.endsWith(".wav", Qt::CaseInsensitive) && !path.endsWith(".flac", Qt::CaseInsensitive)))
        throw AudioError(QObject::tr("Choose a WAV or FLAC file."));
    const auto dir = target.dir().canonicalPath();
    if (dir.isEmpty()) throw AudioError(QObject::tr("Cannot save %1").arg(path));
    if (QDir(take.path).canonicalPath() == dir)
        throw AudioError(QObject::tr("Choose a location outside the original recording."));
    for (const auto &s : take.tracks)
        if (QFileInfo(take.file(s.key)) == target)
            throw AudioError(QObject::tr("Choose a location outside the original recording."));
}

float protectPeak(float x) {
    if (!std::isfinite(x)) return 0;
    if (std::abs(x) <= .85f) return x;
    return std::copysign(.85f + .13f * std::tanh((std::abs(x) - .85f) / .13f), x);
}

void progressAt(const Render::Progress &progress, qint64 pos, qint64 frames) {
    if (progress && !progress(float(pos) / frames)) throw AudioError(QObject::tr("Cancelled."));
}
} // namespace

Render::Alignment Render::align(const float *reference, const float *other, int count, int margin, int rate,
                                int previous) {
    if (count < 64 || margin <= 0) return {};
    // A coarse normalized correlation followed by a sample-accurate search
    // keeps the work bounded. Prefer the current delay for ambiguous tones.
    const int step = std::max(1, rate / 12000);
    const int radius = std::min(margin, count / 3) / step;
    const int samples = count / step;
    const auto downsample = [step](const float *data, int n) {
        std::vector<float> reduced(n);
        for (int i = 0; i < n; ++i)
            reduced[i] = std::accumulate(data + i * step, data + (i + 1) * step, 0.f) / step;
        return reduced;
    };
    const auto a = downsample(reference, samples);
    const auto b = downsample(other - radius * step, samples + 2 * radius);
    int coarse = 0;
    float best = -1;
    for (int lag = -radius; lag <= radius; ++lag) {
        const float value = correlation(a.data(), b.data() + radius + lag, samples, std::max(1, samples / 640));
        const float score =
            std::abs(value) - .008f * std::abs(lag * step - previous) / margin - (value < 0 ? .015f : 0.f);
        if (score > best) {
            best = score;
            coarse = lag * step;
        }
    }
    Alignment result;
    best = -1;
    const auto evaluate = [&](int lag) {
        const float similarity = correlation(reference, other + lag, count, std::max(1, count / 4096));
        const float score =
            std::abs(similarity) - .003f * std::abs(lag - previous) / margin - (similarity < 0.f ? .01f : 0.f);
        if (score > best) {
            best = score;
            result = {lag, similarity};
        }
    };
    if (std::abs(previous) <= margin) evaluate(previous);
    for (int lag = std::max(-margin, coarse - step); lag <= std::min(margin, coarse + step); ++lag)
        evaluate(lag);
    return result;
}

QJsonObject Render::Report::json() const {
    QJsonArray offsets;
    for (int delay : delays)
        offsets.append(delay);
    return {{"reference", reference},
            {"delays", offsets},
            {"frames", frames},
            {"peak", peak},
            {"storage", bits ? QString("PCM_%1").arg(bits) : QString("FLOAT")}};
}

Render::Report Render::write(const Take &take, const QString &path, const QString &key, bool denoise,
                             const Progress &progress) {
    protectOriginals(take, path);
    const bool mix = key == "mix";
    const bool flac = path.endsWith(".flac", Qt::CaseInsensitive);
    if (denoise && !mix) throw AudioError(QObject::tr("Noise reduction is only available for the mix."));
    std::vector<std::unique_ptr<Track>> tracks;
    for (const auto &s : take.tracks)
        if (mix || key == "all" || s.key == key) tracks.push_back(std::make_unique<Track>(take, s));
    if (tracks.empty()) throw AudioError(QObject::tr("Unknown channel."));
    const int channels = mix ? 1 : int(tracks.size());
    if (flac && channels > 8) throw AudioError(QObject::tr("Use WAV for more than eight channels."));
    Report report;
    report.bits = tracks.size() == 1 ? tracks.front()->source.bits : take.bits();
    if (flac && !report.bits) report.bits = 24;
    report.waveform.fill(0, bins);
    AudioFile out(path, AudioFile::AtomicExport, take.rate, report.bits, channels);
    const int stride = take.rate / 2;
    std::vector<float> data(stride * channels);
    std::vector<float> limited;
    auto emitSamples = [&](const float *samples, int n) {
        if (mix) {
            limited.resize(n);
            std::transform(samples, samples + n, limited.begin(), protectPeak);
            samples = limited.data();
        }
        for (int i = 0; i < n; ++i) {
            const int index = int((report.frames + i) * bins / take.frames);
            for (int ch = 0; ch < channels; ++ch) {
                const float peak = std::abs(samples[i * channels + ch]);
                report.peak = std::max(peak, report.peak);
                report.waveform[index] = std::max(peak, report.waveform[index]);
            }
        }
        out.write(samples, n);
        report.frames += n;
    };

    if (!mix) {
        std::vector<float> mono(stride);
        for (qint64 pos = 0; pos < take.frames; pos += stride) {
            progressAt(progress, pos, take.frames);
            const int count = int(std::min<qint64>(stride, take.frames - pos));
            for (int c = 0; c < channels; ++c) {
                tracks[c]->file.read(mono.data(), count);
                for (int i = 0; i < count; ++i)
                    data[i * channels + c] = mono[i];
            }
            emitSamples(data.data(), count);
        }
    } else {
        for (auto &t : tracks)
            t->analyse();
        const auto ref = std::max_element(tracks.begin(), tracks.end(),
                                          [](const auto &a, const auto &b) { return a->quality < b->quality; });
        const auto index = size_t(ref - tracks.begin());
        report.reference = (*ref)->source.key;
        std::unique_ptr<NoiseReducer> noise;
        if (denoise) noise = std::make_unique<NoiseReducer>((*ref)->file, (*ref)->gain, emitSamples);
        // The wired array shares a clock and is only centimetres across.
        // Independent inputs can have considerably more pipeline latency.
        const bool oneArray = std::all_of(tracks.begin(), tracks.end(), [](auto &t) { return t->source.rawArray; });
        const int margin = take.rate / (oneArray ? 500 : 20);
        std::vector<const float *> blocks(tracks.size());
        for (qint64 pos = 0; pos < take.frames; pos += stride) {
            progressAt(progress, pos, take.frames);
            const int n = int(std::min<qint64>(stride, take.frames - pos));
            for (size_t c = 0; c < tracks.size(); ++c)
                blocks[c] = tracks[c]->block(pos, n, margin);
            float total = 0;
            for (size_t c = 0; c < tracks.size(); ++c) {
                auto &t = *tracks[c];
                t.lastDelay = t.delay;
                t.lastPolarity = t.polarity;
                t.lastWeight = t.weight;
                float coherence = 1;
                if (c != index && n >= take.rate / 50) {
                    const auto match = align(blocks[index], blocks[c], n, margin, take.rate, t.delay);
                    coherence = std::abs(match.similarity);
                    if (coherence >= .28f) {
                        t.delay = match.lag;
                        t.polarity = match.similarity < 0 ? -1 : 1;
                    }
                }
                const float energy = rms(blocks[c], n);
                const float activity = std::clamp(energy / (.00001f + t.floor), .2f, 4.f);
                // Keep some weight on a normally clear channel during pauses.
                // Otherwise a clipped or noisy mic can become the only active
                // channel, making normalization amplify the fault to full scale.
                const float reliability = t.quality / std::max(.00001f, (*ref)->quality);
                const float presence = .5f + .5f * std::min(1.f, energy * 1000.f);
                t.weight =
                    (.2f + t.quality) * activity * (.12f + .88f * coherence * coherence) * reliability * presence;
                total += t.weight;
            }
            std::fill_n(data.begin(), n, 0.f);
            for (size_t c = 0; c < tracks.size(); ++c) {
                auto &t = *tracks[c];
                t.weight = total > .00001f ? t.weight / total : 1.f / tracks.size();
                const int fade = pos == 0 ? 0 : std::min(n, take.rate / 32);
                for (int i = 0; i < n; ++i) {
                    const float sample = t.polarity * blocks[c][i + t.delay] * t.weight;
                    if (i < fade) {
                        const float old = t.lastPolarity * blocks[c][i + t.lastDelay] * t.lastWeight;
                        data[i] += old + (sample - old) * float(i) / fade;
                    } else
                        data[i] += sample;
                }
            }
            if (noise)
                noise->push(data.data(), n);
            else
                emitSamples(data.data(), n);
        }
        if (noise) noise->finish();
        for (const auto &t : tracks)
            report.delays.append(t->delay);
    }
    progressAt(progress, take.frames, take.frames);
    if (report.frames != take.frames) throw AudioError(QObject::tr("Incomplete audio export."));
    out.finish();
    return report;
}

QList<float> Render::waveform(const QString &path) {
    AudioFile file(path);
    if (file.channels() != 1 || file.frames() < 1) throw AudioError(QObject::tr("Invalid recording channel."));
    QList<float> peaks(bins, 0.f);
    std::vector<float> buffer(8192);
    for (int i = 0; i < bins; ++i) {
        const auto pos = file.frames() * i / bins;
        const int n = int(std::clamp<qint64>(file.frames() * (i + 1) / bins - pos, 1, buffer.size()));
        file.seek(pos);
        file.read(buffer.data(), n);
        for (int j = 0; j < n; ++j)
            peaks[i] = std::max(peaks[i], std::abs(buffer[j]));
    }
    return peaks;
}
