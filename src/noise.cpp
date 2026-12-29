#include "noise.h"

#include <algorithm>
#include <cmath>
#include <numbers>

NoiseReducer::NoiseReducer(AudioFile &reference, float gain, Sink sink)
    : size(reference.rate() <= 24000  ? 512
           : reference.rate() > 64000 ? 2048
                                      : 1024),
      step(size / 2), roots(step), spectrum(size), window(size), frame(size), overlap(step), noise(step + 1),
      power(step + 1), smooth(step + 1, 1.f), output(step), sink(std::move(sink)) {
    for (int i = 0; i < size; ++i) {
        // Two squared sine windows sum to one at a half-frame step.
        const float phase = std::numbers::pi_v<float> * (i + .5f) / size;
        window[i] = std::sin(phase);
        if (i < step) roots[i] = std::polar(1.f, -2.f * std::numbers::pi_v<float> * i / size);
    }
    estimate(reference, gain);
}

void NoiseReducer::fft(bool inverse) {
    for (int i = 1, j = 0; i < size; ++i) {
        int bit = step;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) std::swap(spectrum[i], spectrum[j]);
    }
    for (int len = 2; len <= size; len *= 2) {
        for (int base = 0; base < size; base += len) {
            for (int k = 0; k < len / 2; ++k) {
                const auto w = roots[k * (size / len)];
                const auto a = spectrum[base + k];
                const auto b = spectrum[base + k + len / 2] * (inverse ? std::conj(w) : w);
                spectrum[base + k] = a + b;
                spectrum[base + k + len / 2] = a - b;
            }
        }
    }
}

void NoiseReducer::estimate(AudioFile &reference, float gain) {
    // Sparse windows throughout the take avoid assuming the first second is
    // silence. The lower fifth of each band estimates stationary room noise.
    const int count = int(std::clamp<qint64>(reference.frames() / step, 1, 96));
    std::vector<float> history((step + 1) * count);
    std::vector<float> samples(size);
    const int length = int(std::min<qint64>(reference.frames(), size));
    for (int t = 0; t < count; ++t) {
        reference.seek((reference.frames() - length) * t / std::max(1, count - 1));
        reference.read(samples.data(), length);
        for (int i = 0; i < size; ++i)
            spectrum[i] = samples[i] * gain * window[i];
        fft(false);
        for (int k = 0; k <= step; ++k)
            history[k * count + t] = std::norm(spectrum[k]);
    }
    for (int k = 0; k <= step; ++k) {
        const auto start = history.begin() + k * count;
        std::nth_element(start, start + count / 5, start + count);
        noise[k] = start[count / 5] * (count >= 10 ? 4.f : .35f);
    }
    // Preserve persistent narrow tones instead of treating a sustained vowel
    // as a noise sample. Smooth the broadband estimate across nearby bins.
    const auto raw = noise;
    for (int k = 0; k <= step; ++k) {
        float nearby[7];
        for (int j = -3; j <= 3; ++j)
            nearby[j + 3] = raw[std::clamp(k + j, 0, step)];
        std::sort(nearby, nearby + 7);
        noise[k] = .7f * nearby[3] + .3f * std::min(raw[k], 4.f * nearby[3]);
    }
}

void NoiseReducer::hop() {
    for (int i = 0; i < size; ++i)
        spectrum[i] = window[i] * frame[i];
    fft(false);
    for (int k = 0; k <= step; ++k)
        power[k] = std::norm(spectrum[k]);
    for (int k = 0; k <= step; ++k) {
        const float local = .5f * power[k] + .25f * (power[std::max(0, k - 1)] + power[std::min(step, k + 1)]);
        const float ratio = local / (noise[k] + 1e-14f);
        const float target = std::clamp(1.f - 1.6f / (ratio + .1f), .14f, 1.f);
        // Fast attack keeps consonants clear. A slower fall avoids pumping.
        smooth[k] += (target > smooth[k] ? .8f : .32f) * (target - smooth[k]);
        spectrum[k] *= smooth[k];
        if (k != 0 && k != step) spectrum[size - k] = std::conj(spectrum[k]);
    }
    fft(true);
    for (int i = 0; i < step; ++i) {
        output[i] = overlap[i] + window[i] * spectrum[i].real() / size;
        overlap[i] = window[step + i] * spectrum[step + i].real() / size;
        frame[i] = frame[step + i];
    }
    if (primed) {
        const int n = int(std::min<qint64>(step, remaining));
        sink(output.data(), n);
        remaining -= n;
    }
    primed = true;
    used = 0;
}

void NoiseReducer::push(const float *data, int frames) {
    remaining += frames;
    while (frames > 0) {
        const int n = std::min(frames, step - used);
        std::copy_n(data, n, frame.begin() + step + used);
        data += n;
        frames -= n;
        used += n;
        if (used == step) hop();
    }
}

void NoiseReducer::finish() {
    while (remaining > 0) {
        std::fill(frame.begin() + step + used, frame.end(), 0.f);
        hop();
    }
}
