#pragma once

#include "take.h"
#include <functional>

namespace Render {
struct Alignment {
    int lag = 0;
    float similarity = 0;
};

struct Report {
    QString reference;
    QList<int> delays;
    QList<float> waveform;
    int bits = 0;
    qint64 frames = 0;
    float peak = 0;
    QJsonObject json() const;
};

// Both input pointers must have 'margin' extra samples on both sides.
Alignment align(const float *reference, const float *other, int count, int margin, int rate, int previous = 0);
using Progress = std::function<bool(float)>;
Report write(const Take &take, const QString &path, const QString &key, bool denoise = false,
             const Progress &progress = {});
QList<float> waveform(const QString &path);
} // namespace Render
