#include "take.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>

namespace {
void validate(const Sources &tracks, int rate) {
    if (rate < 8000 || rate > 192000 || tracks.isEmpty() || tracks.size() > 32)
        throw AudioError(QObject::tr("Invalid channel count or sample rate."));
    static const QRegularExpression key("^(bottom|rear|front|bottom-right|mic-[0-9]{1,20})$");
    QSet<QString> keys;
    for (const auto &s : tracks) {
        if (!key.match(s.key).hasMatch() || keys.contains(s.key) || (s.bits != 0 && s.bits != 16 && s.bits != 24))
            throw AudioError(QObject::tr("Invalid recording channel."));
        keys.insert(s.key);
    }
}
} // namespace

QString Take::defaultRoot() {
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) music = QDir::homePath() + "/Music";
    return QDir(music).filePath("Omarec");
}

int Take::bits() const {
    int depth = 16;
    for (const auto &track : tracks) {
        if (!track.bits) return 0;
        depth = std::max(depth, track.bits);
    }
    return depth;
}

qint64 Take::dataBytes() const {
    int bytesPerFrame = 0;
    for (const auto &s : tracks)
        bytesPerFrame += s.bits ? s.bits / 8 : 4;
    return frames * bytesPerFrame;
}

QJsonObject Take::json() const {
    QJsonArray list;
    for (const auto &s : tracks)
        list.append(s.json());
    return {{"schema", 1},      {"started", started.toUTC().toString(Qt::ISODateWithMs)},
            {"rate", rate},     {"frames", frames},
            {"channels", list}, {"complete", complete},
            {"xruns", xruns}};
}

Take Take::load(const QString &path) {
    Take t;
    t.path = QFileInfo(path).absoluteFilePath();
    QFile manifest(QDir(path).filePath("take.json"));
    if (QFileInfo(path).isSymLink() || QFileInfo(manifest).isSymLink() || !QFileInfo(manifest).isFile() ||
        !manifest.open(QIODevice::ReadOnly) || manifest.size() > 1024 * 1024)
        throw AudioError(QObject::tr("Cannot read %1").arg(manifest.fileName()));
    const auto obj = QJsonDocument::fromJson(manifest.readAll()).object();
    t.started = QDateTime::fromString(obj["started"].toString(), Qt::ISODateWithMs);
    if (obj["schema"].toInt() != 1 || !t.started.isValid())
        throw AudioError(QObject::tr("Invalid recording metadata."));
    t.rate = obj["rate"].toInt();
    t.complete = obj["complete"].toBool();
    t.xruns = obj["xruns"].toInt();
    for (const auto &channel : obj["channels"].toArray())
        t.tracks.append(Source::fromJson(channel.toObject()));
    validate(t.tracks, t.rate);
    // Interrupted sessions can have different last headers. Keep the common
    // interval for a new mix. The source files themselves stay intact.
    t.frames = t.complete ? obj["frames"].toInteger() : std::numeric_limits<qint64>::max();
    for (const auto &track : t.tracks) {
        const auto file = t.file(track.key);
        if (QFileInfo(file).isSymLink()) throw AudioError(QObject::tr("Invalid recording channel."));
        AudioFile audio(file);
        if (audio.rate() != t.rate || audio.channels() != 1 || audio.bits() != track.bits || audio.frames() <= 0 ||
            (t.complete && t.frames != audio.frames()))
            throw AudioError(QObject::tr("The tracks do not match the recording metadata."));
        t.frames = std::min(t.frames, audio.frames());
    }
    return t;
}

TakeWriter::TakeWriter(const QString &root, const Sources &sources, int rate) {
    validate(sources, rate);
    const auto permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    if (root.isEmpty() || !QDir().mkpath(root)) throw AudioError(QObject::tr("Cannot create %1").arg(root));
    const QStorageInfo disk(root);
    if (disk.isValid() && disk.bytesAvailable() < 8 * 1024 * 1024)
        throw AudioError(QObject::tr("Not enough free space to record."));
    take.started = QDateTime::currentDateTimeUtc();
    const QString id = take.started.toLocalTime().toString("yyyy-MM-dd_HH-mm-ss-zzz") + "-" +
                       QUuid::createUuid().toString(QUuid::Id128).left(6);
    take.path = QDir(root).absoluteFilePath(id);
    take.rate = rate;
    take.freeBytes = disk.bytesAvailable();
    take.tracks = sources;
    if (!QDir().mkdir(take.path, permissions)) throw AudioError(QObject::tr("Cannot create %1").arg(take.path));
    for (const auto &s : sources)
        files.emplace_back(std::make_unique<AudioFile>(take.file(s.key), AudioFile::NewOriginal, rate, s.bits));
    saveManifest();
}

void TakeWriter::append(const float *const *channels, int frames) {
    for (size_t i = 0; i < files.size(); ++i)
        files[i]->write(channels[i], frames);
    take.frames += frames;
    if (take.frames - lastCheckpoint >= take.rate) {
        for (const auto &file : files)
            file->checkpoint();
        lastCheckpoint = take.frames;
        const QStorageInfo disk(take.path);
        take.freeBytes = disk.bytesAvailable();
        if (disk.isValid() && disk.bytesAvailable() < 4 * 1024 * 1024)
            throw AudioError(QObject::tr("Recording stopped. Storage is full."));
    }
}

Take TakeWriter::finish(bool complete, int xruns) {
    for (const auto &file : files)
        file->finish();
    take.complete = complete;
    take.xruns = xruns;
    saveManifest();
    return take;
}

void TakeWriter::saveManifest() const {
    QSaveFile manifest(QDir(take.path).filePath("take.json"));
    manifest.setDirectWriteFallback(false);
    const auto data = QJsonDocument(take.json()).toJson();
    if (!manifest.open(QIODevice::WriteOnly) || manifest.write(data) != data.size() || !manifest.commit())
        throw AudioError(QObject::tr("Cannot save %1").arg(manifest.fileName()));
}
