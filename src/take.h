#pragma once

#include "audiofile.h"
#include "source.h"
#include <QDateTime>
#include <QDir>
#include <memory>

struct Take {
    QString path;
    QDateTime started;
    int rate = 0;
    qint64 frames = 0;
    Sources tracks;
    bool complete = false;
    int xruns = 0;
    // Runtime disk information stays out of the on-disk manifest.
    qint64 freeBytes = -1;
    qint64 dataBytes() const;
    qint64 millis() const { return rate ? frames * 1000 / rate : 0; }
    bool valid() const { return frames > 0 && !tracks.isEmpty(); }
    int bits() const;
    QString file(const QString &key) const { return QDir(path).filePath(key + ".wav"); }
    QJsonObject json() const;
    static Take load(const QString &path);
    static QString defaultRoot();
};
Q_DECLARE_METATYPE(Take)

class TakeWriter {
  public:
    TakeWriter(const QString &root, const Sources &sources, int rate);
    void append(const float *const *channels, int frames);
    Take finish(bool complete, int xruns = 0);
    const Take &current() const { return take; }

  private:
    void saveManifest() const;
    Take take;
    qint64 lastCheckpoint = 0;
    std::vector<std::unique_ptr<AudioFile>> files;
};
