#pragma once

#include "capture.h"
#include "filepicker.h"
#include "playback.h"
#include "render.h"
#include <QEventLoopLocker>
#include <QLocale>
#include <QTemporaryDir>
#include <QThread>
#include <QVariantList>
#include <atomic>

// A take is durable before review starts. The selection belongs to the next
// take, while the review channel and noise setting only affect the preview.
class Backend final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool capturing READ capturing NOTIFY changed)
    Q_PROPERTY(bool review READ review NOTIFY changed)
    Q_PROPERTY(bool canRecord READ canRecord NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool denoise READ denoise NOTIFY changed)
    Q_PROPERTY(QString track READ track NOTIFY changed)
    Q_PROPERTY(int selected READ selected NOTIFY changed)
    Q_PROPERTY(int rate READ rate NOTIFY changed)
    Q_PROPERTY(int bits READ bits NOTIFY changed)
    Q_PROPERTY(int allBits READ allBits NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(QString deviceError READ deviceError NOTIFY changed)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QList<float> peaks READ peaks NOTIFY metered)
    Q_PROPERTY(QList<float> waveform READ waveform NOTIFY metered)
    Q_PROPERTY(qint64 duration READ duration NOTIFY metered)
    Q_PROPERTY(qint64 position READ position NOTIFY metered)
    Q_PROPERTY(QString dataSize READ dataSize NOTIFY metered)
    Q_PROPERTY(QString freeSpace READ freeSpace NOTIFY metered)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool error READ error NOTIFY noticeChanged)
  public:
    Backend(Capture *capture, QString root, FilePicker *picker, bool demo, QObject *parent = nullptr);
    ~Backend() override;
    QString mode() const { return state; }
    bool demo() const { return simulation; }
    bool busy() const;
    bool capturing() const;
    bool review() const { return !capturing() && take.valid(); }
    bool canRecord() const { return state == "idle" && !selection.isEmpty() && selection.size() <= 32; }
    bool playing() const { return listening; }
    bool denoise() const { return noise; }
    QString track() const { return currentTrack; }
    int selected() const { return capturing() ? locked.size() : review() ? take.tracks.size() : selection.size(); }
    int rate() const { return take.rate; }
    int bits() const;
    int allBits() const { return take.bits(); }
    QString detail() const;
    QString deviceError() const { return deviceIssue; }
    QVariantList inputs() const;
    QVariantList library() const { return entries; }
    QList<float> peaks() const { return meters; }
    QList<float> waveform() const { return wave; }
    qint64 duration() const { return take.millis(); }
    qint64 position() const { return playhead; }
    QString dataSize() const { return QLocale().formattedDataSize(take.dataBytes(), 1); }
    QString freeSpace() const {
        return take.freeBytes < 0 ? QString() : QLocale().formattedDataSize(take.freeBytes, 1);
    }
    double progress() const { return fraction; }
    QString notice() const { return message; }
    bool error() const { return isError; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void activate();
    Q_INVOKABLE void pauseRecording();
    Q_INVOKABLE void toggleInput(int index);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void toggleNoise();
    Q_INVOKABLE void newTake();
    Q_INVOKABLE void seek(qint64 millis);
    Q_INVOKABLE void exportAudio(bool all, bool flac, bool choose);
    Q_INVOKABLE void browse();
    Q_INVOKABLE void reopen(int index);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void quitAfterSaving();
    Q_INVOKABLE void history(bool redo);

  signals:
    void changed();
    void metered();
    void progressChanged();
    void noticeChanged();
    void libraryChanged();
    void quitReady();

  private:
    struct Settings {
        Sources selection;
        bool noise;
    };
    struct Job {
        Take take;
        std::shared_ptr<QTemporaryDir> previews;
        QString path, error;
        Render::Report report;
        QVariantList library;
    };
    using Work = std::function<void(Job &, const Render::Progress &)>;
    void run(const QString &phase, Work work, std::function<void(Job)> complete);
    void show(const QString &text, bool error = true);
    void remember();
    void setMode(const QString &mode);
    void onDevices(const Sources &sources);
    void onLevels(const Take &t, const QList<float> &values);
    void onFinished(const Take &t, const QString &error);
    void prepare(const QString &key);
    void listen();
    void stopListening();
    void saveExport(QString path, bool all);
    void stopCapture();

    Capture *input;
    Playback *player;
    FilePicker *picker;
    QThread worker;
    const QString root;
    const bool simulation;
    QString state = "idle";
    QString currentTrack = "mix", playbackPath, message, deviceIssue;
    Sources devices, selection, locked;
    QList<Settings> undo, redo;
    bool picked = false, noise = true, isError = false, listening = false;
    bool quitting = false, pendingAll = false;
    QString pendingExtension;
    Take take;
    std::shared_ptr<QTemporaryDir> previews;
    qint64 playhead = 0;
    int playId = 0;
    double fraction = 0;
    QList<float> meters, wave;
    QVariantList entries;
    std::unique_ptr<QEventLoopLocker> locker;
};
