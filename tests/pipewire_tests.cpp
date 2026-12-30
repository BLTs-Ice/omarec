#include "capture.h"
#include "demo.h"
#include "playback.h"
#include "render.h"
#include <QtTest>

namespace {
class Mic : public QProcess {
  public:
    explicit Mic(int slot = -1, int bits = 0) {
        setProcessChannelMode(ForwardedErrorChannel);
        start(QCoreApplication::applicationDirPath() + "/virtual_mics", bits ? QStringList{QString("pcm%1").arg(bits)}
                                                                        : slot < 0
                                                                            ? QStringList{}
                                                                            : QStringList{QString::number(slot)});
    }
    ~Mic() override { unplug(); }

    void unplug() {
        if (state() != NotRunning) {
            terminate();
            waitForFinished(2000);
        }
    }
};

struct Recording {
    PipeCapture engine;
    Sources devices;
    Take result;
    QString error;
    int meters = 0;
    bool done = false, paused = false;

    explicit Recording(QString asound = {}) : engine(std::move(asound)) {
        QObject::connect(&engine, &Capture::available, [this](Sources s) { devices = s; });
        QObject::connect(&engine, &Capture::unavailable, [this](QString why) {
            error = why;
            qWarning() << why;
        });
        QObject::connect(&engine, &Capture::levels, [this](Take, QList<float>) { ++meters; });
        QObject::connect(&engine, &Capture::paused, [this](bool state) { paused = state; });
        QObject::connect(&engine, &Capture::finished, [this](Take t, QString why) {
            done = true;
            result = t;
            error = why;
            if (!why.isEmpty()) qInfo() << why;
        });
        engine.open();
    }
};
} // namespace

class PipeWireTests : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QVERIFY(qEnvironmentVariable("PIPEWIRE_REMOTE") == "omarec-test-pw");
        QVERIFY(!qEnvironmentVariableIsEmpty("PIPEWIRE_RUNTIME_DIR"));
    }

    void sharedClockAndNoUnselectedChannels() {
        QTemporaryDir dir;
        Mic array, alias(0), right(3);
        Recording capture;
        QTRY_COMPARE(capture.devices.size(), 4);
        QCOMPARE(capture.meters, 0);
        QCOMPARE(capture.devices.last().key, "bottom-right");
        QTRY_VERIFY(capture.devices.last().rawArray);
        QCOMPARE(capture.devices.first().key, "bottom");
        capture.engine.start({capture.devices[2], capture.devices[0]}, dir.path(), 320);
        QTRY_VERIFY_WITH_TIMEOUT(capture.done, 7200);
        QVERIFY2(capture.error.isEmpty(), qPrintable(capture.error));
        const auto t = Take::load(capture.result.path);
        QCOMPARE(t.tracks.size(), 2);
        QCOMPARE(t.rate, 48000);
        QCOMPARE(t.frames, 15360);
        QCOMPARE(t.tracks.first().bits, 0);
        QVERIFY(!QFileInfo::exists(t.file("rear")));
        QVERIFY(!QFileInfo::exists(t.file("bottom-right")));
        AudioFile bottom(t.file("bottom")), front(t.file("front"));
        std::vector<float> a(t.frames), b(t.frames);
        bottom.read(a.data(), t.frames);
        front.read(b.data(), t.frames);
        for (int i = 0; i < t.frames; ++i) {
            QCOMPARE(b[i] - a[i], 2 / 128.f);
            QVERIFY(a[i] >= 65024.f / 8388608.f && a[i] < 66048.f / 8388608.f);
            if (i && (i % 512) != 0) QVERIFY(a[i] - a[i - 1] == 1.f / 8388608.f || a[i] < a[i - 1]);
        }
    }

    void activePcmIsPreserved_data() {
        QTest::addColumn<int>("bits");
        QTest::addRow("S32_LE with 24 significant bits") << 24;
        QTest::addRow("S16_LE fallback") << 16;
    }

    void activePcmIsPreserved() {
        QFETCH(int, bits);
        // Fake the status file, never a real sound card. The sample stream
        // still goes through the real PipeWire graph and the recording ring.
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("OmarecTest/pcm2c/sub0"));
        QFile status(dir.filePath("OmarecTest/pcm2c/sub0/hw_params"));
        QVERIFY(status.open(QIODevice::WriteOnly));
        status.write(bits == 24 ? "format: S32_LE\n" : "format: S16_LE\n");
        status.close();
        Mic array(-1, bits);
        Recording capture(dir.path());
        QTRY_COMPARE(capture.devices.size(), 4);
        // 148,800 frames cross both the header checkpoint and the end of
        // the ring (131,072 frames). The shorter case ends mid-quantum.
        const int duration = bits == 24 ? 3100 : 215;
        capture.engine.start(capture.devices, dir.path(), duration);
        QTRY_VERIFY_WITH_TIMEOUT(capture.done, 7200);
        QVERIFY2(capture.error.isEmpty(), qPrintable(capture.error));
        const auto take = Take::load(capture.result.path);
        QCOMPARE(take.bits(), bits);
        QCOMPARE(take.frames, duration * 48);
        QCOMPARE(take.tracks.size(), 4);
        QCOMPARE(take.tracks.last().key, "bottom-right");
        for (int c = 0; c < 4; ++c) {
            AudioFile file(take.file(take.tracks[c].key));
            QCOMPARE(file.bits(), bits);
            std::vector<float> samples(take.frames);
            file.read(samples.data(), take.frames);
            const int unit = bits == 24 ? 65536 : 512;
            const int center = (c + 1) * unit;
            const int width = bits == 24 ? 1024 : 32;
            const int scale = 1 << (bits - 1);
            bool lowBit = false;
            for (int i = 0; i < take.frames; ++i) {
                const int value = int(samples[i] * scale);
                lowBit |= (value & 1) != 0;
                QVERIFY(value >= center - width / 2 && value < center + width / 2);
                if (i % 512)
                    QCOMPARE(value,
                             center - width / 2 + (int(samples[i - 1] * scale) - center + width / 2 + 1) % width);
            }
            QVERIFY(lowBit);
        }
    }

    void captureFourDistinctSourcesAndPause() {
        QTemporaryDir dir;
        Mic bottom(0), rear(1), front(2), right(3), extra(5);
        Recording capture;
        QTRY_COMPARE(capture.devices.size(), 5);
        QVERIFY(capture.devices.first().calibrated);
        QCOMPARE(capture.devices[3].key, "bottom-right");
        QVERIFY(capture.devices[3].calibrated);
        QCOMPARE(capture.devices[3].gain(), 1.f);
        capture.engine.start(capture.devices.mid(0, 4), dir.path());
        QTRY_VERIFY_WITH_TIMEOUT(capture.meters > 2 || capture.done, 7000);
        QVERIFY(!capture.done);
        capture.engine.pause(true);
        QTRY_VERIFY(capture.paused);
        QTest::qWait(60);
        const int old = capture.meters;
        QTest::qWait(120);
        QCOMPARE(capture.meters, old);
        capture.engine.pause(false);
        QTRY_VERIFY(capture.meters > old);
        capture.engine.stop();
        QTRY_VERIFY(capture.done);
        QVERIFY2(capture.error.isEmpty(), qPrintable(capture.error));
        auto t = Take::load(capture.result.path);
        QCOMPARE(t.tracks.size(), 4);
        for (int i = 0; i < 4; ++i) {
            AudioFile f(t.file(t.tracks[i].key));
            QCOMPARE(f.frames(), t.frames);
            std::array<float, 256> samples;
            f.read(samples.data(), samples.size());
            for (float x : samples)
                QVERIFY(std::abs(x - (i + 1) / 128.f) < .0001f);
        }
    }

    void outputReachesOnlyAPrivateSink() {
        QTemporaryDir dir;
        const auto take = DemoCapture::sample(dir.path(), 2);
        const auto path = dir.filePath("monitor.wav");
        Render::write(take, path, "mix", true);
        Mic sink(4);
        Playback player;
        QSignalSpy ended(&player, &Playback::ended);
        QSignalSpy positions(&player, &Playback::position);
        player.play(8, path, 500);
        const auto hasOutput = [] {
            QProcess query;
            query.start("pw-link", {"-o"});
            return query.waitForFinished(1000) && query.readAllStandardOutput().contains("pw-play:output_MONO");
        };
        QTRY_VERIFY_WITH_TIMEOUT(hasOutput(), 2500);
        QProcess link;
        link.start("pw-link", {"pw-play:output_MONO", "omarec-test-sink:playback_MONO"});
        QVERIFY(link.waitForFinished(2000));
        QCOMPARE(link.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(sink.canReadLine(), 3000);
        QCOMPARE(sink.readLine().trimmed(), "heard");
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, 4500);
        QCOMPARE(ended.first()[0].toInt(), 8);
        QVERIFY2(ended.first()[1].toString().isEmpty(), qPrintable(ended.first()[1].toString()));
        QVERIFY(positions.size() >= 2);
        QVERIFY(positions.first()[1].toLongLong() >= 500);
        player.play(9, dir.filePath("missing.wav"), 0);
        QCOMPARE(ended.size(), 2);
        QVERIFY(!ended.last()[1].toString().isEmpty());
    }

    void disconnectDoesNotSwitchToAnotherInput() {
        QTemporaryDir dir;
        Mic array, extra(5);
        Recording capture;
        QTRY_COMPARE(capture.devices.size(), 5);
        const Sources first{capture.devices.first()};
        capture.engine.start(first, dir.path());
        QTRY_VERIFY_WITH_TIMEOUT(capture.meters > 2 || capture.done, 7000);
        QVERIFY(!capture.done);
        array.unplug();
        QTRY_VERIFY(capture.done);
        QVERIFY(!capture.error.isEmpty());
        const auto recovered = Take::load(capture.result.path);
        QVERIFY(!recovered.complete);
        QCOMPARE(recovered.tracks[0].key, "bottom");
        QTRY_COMPARE(capture.devices.size(), 1);
        capture.done = false;
        capture.engine.start(first, dir.path());
        QTRY_VERIFY(capture.done);
        QVERIFY(!capture.error.isEmpty());
        QVERIFY(!capture.result.valid());
    }
};

QTEST_GUILESS_MAIN(PipeWireTests)
#include "pipewire_tests.moc"
