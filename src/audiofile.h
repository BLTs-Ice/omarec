#pragma once

#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <memory>
#include <sndfile.h>
#include <stdexcept>
#include <vector>

class AudioError : public std::runtime_error {
  public:
    explicit AudioError(const QString &message) : std::runtime_error(message.toUtf8().constData()) {}
};

class AudioFile {
  public:
    // Integer precision is 16 or 24. Zero keeps PipeWire's float samples.
    enum Mode { NewOriginal, AtomicExport };

    explicit AudioFile(const QString &path);
    AudioFile(const QString &path, Mode mode, int rate, int bits, int channels = 1);
    AudioFile(const AudioFile &) = delete;
    AudioFile &operator=(const AudioFile &) = delete;
    ~AudioFile();

    qint64 frames() const { return info.frames; }
    int channels() const { return info.channels; }
    int rate() const { return info.samplerate; }
    int bits() const;
    void seek(qint64 frame);
    void read(float *data, int frames);
    void write(const float *data, int frames);
    void checkpoint();
    void finish();

  private:
    [[noreturn]] void error() const;
    QString path;
    QFile file;
    std::unique_ptr<QTemporaryDir> staging;
    QSaveFile output;
    SNDFILE *handle = nullptr;
    SF_INFO info{};
    std::vector<int> integers;
};
