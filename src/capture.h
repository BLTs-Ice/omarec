#pragma once

#include "take.h"
#include <QObject>

// Capture lives on the audio worker. The UI only sees snapshots and completed takes.
class Capture : public QObject {
    Q_OBJECT
  public:
    virtual void open() = 0;
    virtual void start(const Sources &selection, const QString &root, int durationMs = 0) = 0;
    virtual void pause(bool paused) = 0;
    virtual void stop() = 0;

  signals:
    void available(Sources sources);
    void unavailable(QString message);
    void levels(Take take, QList<float> peaks);
    void paused(bool paused);
    void finished(Take take, QString message);
};

class PipeCapture final : public Capture {
  public:
    explicit PipeCapture(QString asoundDirectory = QStringLiteral("/proc/asound"));
    ~PipeCapture() override;
    void open() override;
    void start(const Sources &selection, const QString &root, int durationMs = 0) override;
    void pause(bool paused) override;
    void stop() override;

  private:
    struct Graph;
    const QString asoundDirectory;
    std::unique_ptr<Graph> graph;
};
