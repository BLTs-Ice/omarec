#include "audiofile.h"

#include <QFileInfo>
#include <QObject>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <fcntl.h>

AudioFile::AudioFile(const QString &path) : path(path), file(path) {
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        throw AudioError(QObject::tr("Cannot read %1").arg(path));
    handle = sf_open_fd(file.handle(), SFM_READ, &info, SF_FALSE);
    if (!handle) error();
}

AudioFile::AudioFile(const QString &path, Mode mode, int rate, int bits, int channels) : path(path), file(path) {
    const bool flac = path.endsWith(".flac", Qt::CaseInsensitive);
    const int pcm = bits == 16 ? SF_FORMAT_PCM_16 : bits == 24 ? SF_FORMAT_PCM_24 : SF_FORMAT_FLOAT;
    info.samplerate = rate;
    info.channels = channels;
    info.format = (flac ? SF_FORMAT_FLAC : SF_FORMAT_RF64) | pcm;
    if (!sf_format_check(&info)) throw AudioError(QObject::tr("Unsupported audio format for %1").arg(path));
    int fd;
    if (mode == NewOriginal) {
        // A take gets a fresh, private directory. Incremental headers allow
        // reopening the last checkpoint even after power loss.
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered))
            throw AudioError(QObject::tr("Cannot create %1").arg(path));
        fd = file.handle();
    } else {
        // A long render must never replace a file created after the user
        // picked a name. Stage on the same volume for atomic publication.
        staging = std::make_unique<QTemporaryDir>(QFileInfo(path).absolutePath() + "/.omarec-XXXXXX");
        if (!staging->isValid()) throw AudioError(QObject::tr("Cannot save %1").arg(path));
        output.setFileName(staging->filePath("audio"));
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly)) throw AudioError(QObject::tr("Cannot save %1").arg(path));
        fd = output.handle();
    }
    handle = sf_open_fd(fd, SFM_WRITE, &info, SF_FALSE);
    if (!handle) error();
    // Long takes may pass 4 GiB. Ordinary recordings close as regular WAV.
    if (!flac) sf_command(handle, SFC_RF64_AUTO_DOWNGRADE, nullptr, SF_TRUE);
}

AudioFile::~AudioFile() {
    if (handle) sf_close(handle);
}

int AudioFile::bits() const {
    switch (info.format & SF_FORMAT_SUBMASK) {
    case SF_FORMAT_PCM_16:
        return 16;
    case SF_FORMAT_PCM_24:
        return 24;
    case SF_FORMAT_FLOAT:
        return 0;
    default:
        return -1;
    }
}

void AudioFile::error() const {
    throw AudioError(QObject::tr("Audio I/O error in %1 (%2)").arg(path, QString::fromUtf8(sf_strerror(handle))));
}

void AudioFile::seek(qint64 frame) {
    if (sf_seek(handle, frame, SEEK_SET) != frame) error();
}

void AudioFile::read(float *data, int count) {
    if (sf_readf_float(handle, data, count) != count) error();
}

void AudioFile::write(const float *data, int count) {
    if (bits() == 0) {
        if (sf_writef_float(handle, data, count) != count) error();
        return;
    }
    // Use powers of two, so normalized samples from any 16/24-bit input
    // round-trip exactly (including the low byte of a 24-bit recording).
    const int scale = 1 << (bits() - 1);
    const int shift = 1 << (32 - bits());
    integers.resize(size_t(count) * info.channels);
    for (size_t i = 0; i < integers.size(); ++i) {
        const float x = std::isfinite(data[i]) ? std::clamp(data[i], -1.f, 1.f) : 0;
        integers[i] = std::min(scale - 1, int(std::lrint(x * scale))) * shift;
    }
    if (sf_writef_int(handle, integers.data(), count) != count) error();
}

void AudioFile::checkpoint() {
    sf_command(handle, SFC_UPDATE_HEADER_NOW, nullptr, 0);
    if (sf_error(handle)) error();
}

void AudioFile::finish() {
    if (!handle) return;
    const int result = sf_close(handle);
    handle = nullptr;
    if (result != 0 || (staging && !output.commit()))
        throw AudioError(QObject::tr("Cannot finish writing %1").arg(path));
    if (staging) {
        const auto source = QFile::encodeName(output.fileName());
        const auto target = QFile::encodeName(path);
        if (::renameat2(AT_FDCWD, source.constData(), AT_FDCWD, target.constData(), RENAME_NOREPLACE) < 0) {
            if (errno == EEXIST) throw AudioError(QObject::tr("Choose a new file name."));
            throw AudioError(QObject::tr("Cannot finish writing %1").arg(path));
        }
        staging.reset();
    }
    file.close();
}
