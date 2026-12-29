#pragma once

#include "audiofile.h"
#include <complex>
#include <functional>
#include <vector>

// A streaming, half-overlapped spectral filter. Caller supplies the original
// reference for estimating room noise and a sink for the exact-length result.
class NoiseReducer {
  public:
    using Sink = std::function<void(const float *, int)>;
    NoiseReducer(AudioFile &reference, float gain, Sink sink);
    void push(const float *data, int frames);
    void finish();

  private:
    using Complex = std::complex<float>;
    void fft(bool inverse);
    void hop();
    void estimate(AudioFile &reference, float gain);

    int size, step;
    std::vector<Complex> roots, spectrum;
    std::vector<float> window, frame, overlap, noise, power, smooth, output;
    int used = 0;
    qint64 remaining = 0;
    bool primed = false;
    Sink sink;
};
