#pragma once

#include "audiofile.h"
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <memory>

// The playback worker opens only the selected take, and only on Play.
// pw-play is an output-only stream. PipeWire handles the current sink.
class Playback final : public QObject {
    Q_OBJECT
  public:
    void play(int generation, const QString &path, qint64 offset);
    void stop();

  signals:
    void position(int generation, qint64 millis);
    void ended(int generation, QString error);

  private:
    void feed();
    void finish(const QString &message);
    std::unique_ptr<AudioFile> audio;
    QProcess *process = nullptr;
    QTimer *watchdog = nullptr;
    QElapsedTimer clock;
    qint64 first = 0, sent = 0, previous = -1;
    int generation = 0;
    bool closed = false;
};
