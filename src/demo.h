#pragma once

#include "capture.h"
#include <QTimer>

// The screenshot harness and demo use a private temporary library. Neither
// constructs a PipeWire client, even when a recording shortcut is pressed.
class DemoCapture final : public Capture {
  public:
    DemoCapture();
    void open() override;
    void start(const Sources &selection, const QString &root, int durationMs = 0) override;
    void pause(bool paused) override;
    void stop() override;

    static Sources sources();
    static Take sample(const QString &root, int seconds);

  private:
    void tick();
    QTimer *timer;
    std::unique_ptr<TakeWriter> writer;
    qint64 limit = 0;
};
