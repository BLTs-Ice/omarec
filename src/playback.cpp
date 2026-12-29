#include "playback.h"

#include <QStandardPaths>
#include <array>

void Playback::play(int id, const QString &path, qint64 offset) {
    stop();
    generation = id;
    const auto command = QStandardPaths::findExecutable("pw-play");
    if (command.isEmpty()) {
        finish(tr("Install pw-play to listen to recordings."));
        return;
    }
    try {
        audio = std::make_unique<AudioFile>(path);
        if (audio->channels() != 1 || audio->frames() < 1) throw AudioError(tr("Invalid recording channel."));
        first = std::clamp<qint64>(offset * audio->rate() / 1000, 0, audio->frames() - 1);
        audio->seek(first);
    } catch (const AudioError &error) {
        finish(QString::fromUtf8(error.what()));
        return;
    }
    previous = -1;
    sent = first;
    closed = false;
    process = new QProcess(this);
    watchdog = new QTimer(this);
    watchdog->setSingleShot(true);
    watchdog->setInterval(4500);
    connect(watchdog, &QTimer::timeout, this, [this] { finish(tr("No playback device responded.")); });
    connect(process, &QProcess::errorOccurred, this, [this] { finish(tr("Playback failed.")); });
    connect(process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code == 0 && status == QProcess::NormalExit && closed)
            finish({});
        else
            finish(tr("Playback failed."));
    });
    connect(process, &QProcess::bytesWritten, this, [this] { feed(); });
    connect(process, &QProcess::started, this, [this] {
        clock.start();
        feed();
    });
    process->setStandardOutputFile(QProcess::nullDevice());
    process->start(command, {"--raw", "--format=f32", "--channels=1", "--latency=50ms",
                             QString("--rate=%1").arg(audio->rate()), "-"});
    watchdog->start();
}

void Playback::feed() {
    if (!process || closed) return;
    watchdog->start();
    try {
        // Limit queued audio to a couple of blocks. No polling or entire-take
        // buffers are needed to advance the playback position.
        std::array<float, 2048> samples;
        while (process->bytesToWrite() < qint64(sizeof(samples)) && sent < audio->frames()) {
            const int n = int(std::min<qint64>(samples.size(), audio->frames() - sent));
            audio->read(samples.data(), n);
            const qint64 bytes = qint64(n) * sizeof(float);
            if (process->write(reinterpret_cast<const char *>(samples.data()), bytes) != bytes) {
                finish(tr("Playback failed."));
                return;
            }
            sent += n;
        }
        const auto elapsed = std::min<qint64>(clock.elapsed(), (sent - first) * 1000 / audio->rate());
        if (previous < 0 || elapsed - previous >= 32) {
            previous = elapsed;
            emit position(generation, first * 1000 / audio->rate() + elapsed);
        }
        if (sent == audio->frames()) {
            closed = true;
            process->closeWriteChannel();
        }
    } catch (const AudioError &error) {
        finish(QString::fromUtf8(error.what()));
    }
}

void Playback::stop() {
    if (watchdog) {
        watchdog->stop();
        watchdog->deleteLater();
        watchdog = nullptr;
    }
    if (process) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
        process->deleteLater();
        process = nullptr;
    }
    audio.reset();
}

void Playback::finish(const QString &message) {
    stop();
    emit ended(generation, message);
}
