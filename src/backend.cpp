#include "backend.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPromise>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

Backend::Backend(Capture *capture, QString folder, FilePicker *filePicker, bool demo, QObject *parent)
    : QObject(parent), input(capture), player(new Playback), picker(filePicker), root(std::move(folder)),
      simulation(demo) {
    input->moveToThread(&worker);
    player->moveToThread(&worker);
    connect(&worker, &QThread::finished, input, &QObject::deleteLater);
    connect(&worker, &QThread::finished, player, &QObject::deleteLater);
    connect(input, &Capture::available, this, &Backend::onDevices);
    connect(input, &Capture::unavailable, this, [this](const QString &why) {
        onDevices({});
        deviceIssue = why;
        emit changed();
    });
    connect(input, &Capture::levels, this, &Backend::onLevels);
    connect(input, &Capture::paused, this, [this](bool paused) {
        if (state == "recording" || state == "paused") setMode(paused ? "paused" : "recording");
    });
    connect(input, &Capture::finished, this, &Backend::onFinished);
    connect(player, &Playback::ended, this, [this](int id, const QString &why) {
        if (id != playId) return;
        listening = false;
        if (why.isEmpty()) {
            playhead = 0;
        } else {
            show(why);
        }
        emit changed();
        emit metered();
    });
    connect(player, &Playback::position, this, [this](int id, qint64 pos) {
        if (id == playId) {
            playhead = std::min(pos, duration());
            emit metered();
        }
    });
    connect(picker, &FilePicker::selected, this, [this](const QUrl &url) {
        if (state != "review" || pendingExtension.isEmpty()) return;
        QString path = url.toLocalFile();
        if (path.isEmpty()) {
            show(tr("Choose a local file."));
            return;
        }
        if (!path.endsWith(pendingExtension, Qt::CaseInsensitive)) path += pendingExtension;
        saveExport(path, pendingAll);
    });
    connect(picker, &FilePicker::failed, this, [this](const QString &why) { show(why); });
    worker.setObjectName("Omarec I/O");
    worker.start();
    refresh();
}

Backend::~Backend() {
    if (worker.isRunning()) {
        QMetaObject::invokeMethod(player, &Playback::stop, Qt::BlockingQueuedConnection);
        if (capturing()) QMetaObject::invokeMethod(input, &Capture::stop, Qt::BlockingQueuedConnection);
        worker.quit();
        worker.wait();
    }
}

bool Backend::busy() const {
    return state == "preparing" || state == "exporting" || state == "loading";
}

bool Backend::capturing() const {
    return state == "starting" || state == "recording" || state == "paused" || state == "stopping";
}

int Backend::bits() const {
    if (!take.rate) return 0;
    if (review() && currentTrack != "mix")
        for (const auto &s : take.tracks)
            if (s.key == currentTrack) return s.bits;
    return take.bits();
}

QString Backend::detail() const {
    if (!take.rate) return {};
    if (review()) return QLocale().toString(take.started.toLocalTime(), QLocale::ShortFormat);
    return {};
}

QVariantList Backend::inputs() const {
    QVariantList rows;
    if (review())
        rows << QVariantMap{{"key", "mix"},
                            {"title", tr("Smart mix")},
                            {"detail", "MIX"},
                            {"slot", -2},
                            {"selected", currentTrack == "mix"}};
    const auto &sources = capturing() ? locked : review() ? take.tracks : devices;
    for (const auto &s : sources) {
        const QString detail = s.calibrated ? tr("Calibrated") : s.channel;
        rows << QVariantMap{{"key", s.key},
                            {"title", s.title()},
                            {"detail", detail},
                            {"slot", s.slot},
                            {"selected", review() ? currentTrack == s.key : capturing() || selection.contains(s)}};
    }
    return rows;
}

void Backend::refresh() {
    if (state != "idle") return;
    deviceIssue.clear();
    emit changed();
    QMetaObject::invokeMethod(input, &Capture::open, Qt::QueuedConnection);
}

void Backend::setMode(const QString &mode) {
    state = mode;
    emit changed();
}

void Backend::onDevices(const Sources &sources) {
    if (devices == sources && !devices.isEmpty()) return;
    deviceIssue = sources.empty() ? tr("No microphones found.") : QString();
    devices = sources;
    undo.clear();
    redo.clear();
    if (!picked) {
        selection.clear();
        // Prefer the built-in array, without silently arming a newly attached
        // USB or Bluetooth microphone alongside it.
        for (const auto &s : sources)
            if (s.slot >= 0 || s.nodeId == sources.first().nodeId) selection.append(s);
    } else {
        selection.removeIf([&](const Source &s) { return !sources.contains(s); });
    }
    emit changed();
}

void Backend::remember() {
    redo.clear();
    if (undo.size() >= 64) undo.removeFirst();
    undo.append({selection, noise});
}

void Backend::history(bool forward) {
    if (state != "idle") return;
    auto &from = forward ? redo : undo;
    auto &to = forward ? undo : redo;
    if (from.isEmpty()) return;
    to.append({selection, noise});
    const auto next = from.takeLast();
    picked = true;
    selection = next.selection;
    noise = next.noise;
    emit changed();
}

void Backend::toggleInput(int index) {
    if (index < 0) return;
    if (state == "review" && index <= take.tracks.size()) {
        const auto key = index == 0 ? QString("mix") : take.tracks[index - 1].key;
        if (currentTrack != key || playbackPath.isEmpty()) prepare(key);
        return;
    }
    if (state != "idle" || index >= devices.size()) return;
    remember();
    picked = true;
    const auto &s = devices[index];
    if (!selection.removeOne(s)) selection.append(s);
    emit changed();
}

void Backend::selectAll() {
    if (state != "idle" || devices.isEmpty()) return;
    remember();
    picked = true;
    if (selection.size() == devices.size()) {
        selection.clear();
    } else {
        selection = devices;
    }
    emit changed();
}

void Backend::toggleNoise() {
    if (busy() || (review() && currentTrack != "mix")) return;
    if (state == "idle") remember();
    noise = !noise;
    if (review())
        prepare("mix");
    else
        emit changed();
}

void Backend::activate() {
    if (state == "idle" && canRecord()) {
        dismiss();
        locked.clear();
        for (const auto &s : std::as_const(devices))
            if (selection.contains(s)) locked.append(s);
        if (locked.isEmpty()) return;
        take = {};
        wave.clear();
        meters.clear();
        locker = std::make_unique<QEventLoopLocker>();
        setMode("starting");
        emit metered();
        QMetaObject::invokeMethod(
            input, [capture = input, chosen = locked, path = root] { capture->start(chosen, path); },
            Qt::QueuedConnection);
    } else if (capturing()) {
        stopCapture();
    } else if (state == "review") {
        if (listening)
            stopListening();
        else if (playbackPath.isEmpty())
            prepare(currentTrack);
        else
            listen();
    }
}

void Backend::stopCapture() {
    if (state == "stopping") return;
    setMode("stopping");
    QMetaObject::invokeMethod(input, &Capture::stop, Qt::QueuedConnection);
}

void Backend::pauseRecording() {
    if (state != "recording" && state != "paused") return;
    QMetaObject::invokeMethod(
        input, [capture = input, pause = state == "recording"] { capture->pause(pause); }, Qt::QueuedConnection);
}

void Backend::onLevels(const Take &t, const QList<float> &values) {
    if (!capturing()) return;
    take = t;
    float maximum = 0;
    meters = values;
    for (qsizetype i = 0; i < meters.size(); ++i) {
        maximum = std::max(maximum, meters[i] * t.tracks[i].gain());
        meters[i] = std::clamp(20.f * std::log10(std::max(1e-5f, meters[i])), -96.f, 0.f);
    }
    if (wave.size() >= 320) wave.removeFirst();
    wave.append(std::min(1.f, maximum));
    if (state == "starting") setMode("recording");
    emit metered();
}

void Backend::onFinished(const Take &t, const QString &error) {
    take = t;
    locked.clear();
    meters.clear();
    playhead = 0;
    if (!error.isEmpty())
        show(error);
    else if (take.xruns)
        show(tr("Audio timing was interrupted. Check the recording."));
    if (quitting && error.isEmpty()) {
        locker.reset();
        emit quitReady();
        return;
    }
    quitting = false;
    if (!take.valid()) {
        wave.clear();
        setMode("idle");
        emit metered();
        locker.reset();
        return;
    }
    prepare("mix");
}

void Backend::run(const QString &phase, Work work, std::function<void(Job)> complete) {
    if (!locker) locker = std::make_unique<QEventLoopLocker>();
    fraction = 0;
    emit progressChanged();
    setMode(phase);
    auto *watcher = new QFutureWatcher<Job>(this);
    connect(watcher, &QFutureWatcher<Job>::progressValueChanged, this, [this](int value) {
        fraction = value / 100.;
        emit progressChanged();
    });
    connect(watcher, &QFutureWatcher<Job>::finished, this, [this, watcher, complete] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (!result.error.isEmpty()) {
            show(result.error);
            quitting = false;
            setMode(take.valid() ? "review" : "idle");
        } else {
            complete(result);
        }
        if (!busy()) {
            locker.reset();
            if (quitting) emit quitReady();
        }
    });
    watcher->setFuture(QtConcurrent::run([work](QPromise<Job> &promise) {
        Job result;
        promise.setProgressRange(0, 100);
        try {
            work(result, [&](float p) {
                promise.setProgressValue(int(p * 100));
                return true;
            });
        } catch (const std::exception &e) {
            result.error = QString::fromUtf8(e.what());
        }
        promise.addResult(result);
    }));
}

void Backend::prepare(const QString &key) {
    stopListening();
    picker->cancel();
    pendingExtension.clear();
    currentTrack = key;
    playbackPath.clear();
    const bool clean = key == "mix" && noise;
    run(
        "preparing",
        [t = take, key, clean, cache = previews](Job &job, const Render::Progress &progress) {
            job.previews = cache;
            if (key == "mix") {
                // A mix can be as long as the take. Cache it on the recording
                // volume, never in a phone's RAM-backed /tmp or in the archive.
                if (!job.previews)
                    job.previews = std::make_shared<QTemporaryDir>(QDir(t.path).filePath(".preview-XXXXXX"));
                if (!job.previews->isValid()) throw AudioError(tr("Cannot create %1").arg(t.path));
                job.path = job.previews->filePath(clean ? "clean.wav" : "mix.wav");
            } else {
                job.path = t.file(key);
            }
            if (key == "mix" && !QFileInfo::exists(job.path)) {
                job.report = Render::write(t, job.path, key, clean, progress);
            } else {
                AudioFile preview(job.path);
                if (preview.rate() != t.rate || preview.frames() < t.frames || QFileInfo(job.path).isSymLink())
                    throw AudioError(tr("Invalid recording channel."));
                job.report.waveform = Render::waveform(job.path);
            }
            job.take.freeBytes = QStorageInfo(t.path).bytesAvailable();
        },
        [this](Job job) {
            take.freeBytes = job.take.freeBytes;
            previews = job.previews;
            playbackPath = job.path;
            wave = job.report.waveform;
            setMode("review");
            emit metered();
        });
}

void Backend::newTake() {
    if (state != "review") return;
    picker->cancel();
    pendingExtension.clear();
    stopListening();
    take = {};
    previews.reset();
    currentTrack = "mix";
    playbackPath.clear();
    wave.clear();
    playhead = 0;
    undo.clear();
    redo.clear();
    dismiss();
    setMode("idle");
    emit metered();
}

void Backend::listen() {
    if (playhead >= duration()) playhead = 0;
    listening = true;
    const int generation = ++playId;
    QMetaObject::invokeMethod(
        player, [p = player, generation, path = playbackPath, from = playhead] { p->play(generation, path, from); },
        Qt::QueuedConnection);
    emit changed();
}

void Backend::stopListening() {
    if (!listening) return;
    ++playId;
    listening = false;
    QMetaObject::invokeMethod(player, &Playback::stop, Qt::QueuedConnection);
    emit changed();
}

void Backend::seek(qint64 millis) {
    if (state != "review") return;
    playhead = qBound<qint64>(0, millis, duration());
    if (listening) {
        stopListening();
        if (playhead < duration()) listen();
    }
    emit metered();
}

void Backend::exportAudio(bool all, bool flac, bool choose) {
    if (state != "review") return;
    stopListening();
    picker->cancel();
    pendingAll = all;
    pendingExtension = flac ? ".flac" : ".wav";
    const auto suffix = all ? QString("channels") : currentTrack == "mix" && noise ? QString("clean") : currentTrack;
    const auto name = QString("Omarec-%1-%2%3").arg(QFileInfo(take.path).fileName(), suffix, pendingExtension);
    if (choose)
        picker->save(QUrl::fromLocalFile(QDir(root).filePath(name)));
    else
        saveExport({}, all);
}

void Backend::saveExport(QString path, bool all) {
    const QString key = all ? QString("all") : currentTrack;
    const bool clean = key == "mix" && noise;
    const auto extension = pendingExtension;
    pendingExtension.clear();
    run(
        "exporting",
        [t = take, key, clean, path, folder = root, extension](Job &job, const Render::Progress &progress) {
            job.path = path;
            if (job.path.isEmpty()) {
                QDir exports(folder + "/Exports");
                if (!exports.mkpath(".")) throw AudioError(tr("Cannot create %1").arg(exports.path()));
                const auto stem = QString("Omarec-%1-%2").arg(QFileInfo(t.path).fileName(), clean ? "clean" : key);
                job.path = exports.filePath(stem + extension);
                for (int i = 2; QFileInfo::exists(job.path) && i < 10000; ++i)
                    job.path = exports.filePath(stem + "-" + QString::number(i) + extension);
            }
            if (QFileInfo::exists(job.path)) throw AudioError(tr("Choose a new file name."));
            job.report = Render::write(t, job.path, key, clean, progress);
            job.take.freeBytes = QStorageInfo(t.path).bytesAvailable();
        },
        [this](Job job) {
            take.freeBytes = job.take.freeBytes;
            emit metered();
            setMode("review");
            show(tr("Exported to %1").arg(job.path), false);
        });
}

void Backend::browse() {
    if (busy() || capturing()) return;
    stopListening();
    picker->cancel();
    entries.clear();
    emit libraryChanged();
    run(
        "loading",
        [folder = root](Job &job, const Render::Progress &) {
            const QDir dir(folder);
            for (const auto &name :
                 dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::Reversed)) {
                static const QRegularExpression pattern(
                    "^\\d{4}-\\d\\d-\\d\\d_\\d\\d-\\d\\d-\\d\\d-\\d{3}-[a-f0-9]{6}$");
                if (!pattern.match(name).hasMatch()) continue;
                QFile manifest(dir.filePath(name + "/take.json"));
                if (!QFileInfo(manifest).isFile() || QFileInfo(manifest).isSymLink() || !manifest.open(QFile::ReadOnly))
                    continue;
                const auto obj = QJsonDocument::fromJson(manifest.read(1024 * 1024)).object();
                const auto started = QDateTime::fromString(obj["started"].toString(), Qt::ISODateWithMs);
                const int rate = obj["rate"].toInt();
                if (obj["schema"].toInt() != 1 || rate <= 0 || !started.isValid()) continue;
                job.library << QVariantMap{{"path", dir.filePath(name)},
                                           {"date", started.toLocalTime()},
                                           {"duration", obj["frames"].toInteger() * 1000 / rate},
                                           {"complete", obj["complete"].toBool()},
                                           {"count", obj["channels"].toArray().size()}};
            }
        },
        [this](Job job) {
            entries = job.library;
            setMode(take.valid() ? "review" : "idle");
            emit libraryChanged();
        });
}

void Backend::reopen(int index) {
    if (index < 0 || index >= entries.size() || busy() || capturing()) return;
    stopListening();
    dismiss();
    const auto path = entries[index].toMap()["path"].toString();
    run(
        "loading", [path](Job &job, const Render::Progress &) { job.take = Take::load(path); },
        [this](Job job) {
            take = job.take;
            previews.reset();
            playhead = 0;
            if (!take.complete)
                show(tr("Recovered the common part of an interrupted recording."));
            else if (take.xruns)
                show(tr("Audio timing was interrupted. Check the recording."));
            prepare("mix");
        });
}

void Backend::quitAfterSaving() {
    quitting = true;
    stopListening();
    if (capturing())
        stopCapture();
    else if (!busy())
        emit quitReady();
}

void Backend::show(const QString &text, bool error) {
    message = text;
    isError = error;
    emit noticeChanged();
}

void Backend::dismiss() {
    show({}, false);
}
