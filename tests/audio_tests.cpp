#include "panel.h"
#include "render.h"
#include "take.h"
#include <QJsonArray>
#include <QtTest>
#include <cmath>
#include <random>

namespace {
Source source(int slot, int bits = 24) {
    Source s;
    s.key = QStringList{"bottom", "rear", "front", "bottom-right"}[slot];
    s.name = Devices::Array;
    s.rawArray = true;
    s.slot = slot;
    s.channel = QString("AUX%1").arg(slot);
    s.bits = bits;
    return s;
}

Devices::Properties port(int node, int serial, const QString &channel) {
    return {{"node.id", QString::number(node)},
            {"object.serial", QString::number(serial)},
            {"port.direction", "out"},
            {"audio.channel", channel}};
}
} // namespace

class AudioTests : public QObject {
    Q_OBJECT
  private slots:
    void profilesFollowTheCompositor() {
        const QJsonObject table{
            {"screens",
             QJsonArray{QJsonObject{{"compatible", "apple,soc"}, {"scale", 1}},
                        QJsonObject{{"compatible", "apple,d211"}, {"scale", 2.5}, {"width", 1080}, {"height", 1920}}}}};
        const auto panel = Panel::match(QByteArrayLiteral("apple,d211\0apple,soc\0"), table);
        QCOMPARE(panel.compatible, "apple,d211");
        QCOMPARE(panel.layout({})["width"].toInt(), 432);
        QCOMPARE(panel.layout({})["height"].toInt(), 768);
        QCOMPARE(panel.layout({701, 394})["width"].toInt(), 701);
        QVERIFY(!Panel::match("unlisted", table).touch);
        QVERIFY(!Panel::match({}, {}).touch);
    }

    void preferEachRawMicrophoneOverItsProcessedAlias() {
        Devices::Objects nodes{
            {1, {{"node.name", Devices::Array}, {"media.class", "Audio/Source/Internal"}}},
            {2,
             {{"node.name", Devices::Bottom},
              {"media.class", "Audio/Source"},
              {"omarchy.microphone.gain-applied", "true"}}},
            {3,
             {{"node.name", Devices::Rear},
              {"media.class", "Audio/Source"},
              {"omarchy.microphone.gain-applied", "true"}}},
            {4,
             {{"node.name", Devices::Front},
              {"media.class", "Audio/Source"},
              {"omarchy.microphone.gain-applied", "true"}}},
            {8,
             {{"node.name", Devices::BottomRight},
              {"media.class", "Audio/Source"},
              {"omarchy.microphone.gain-applied", "true"}}},
            {5, {{"node.name", "alsa_input.usb"}, {"media.class", "Audio/Source"}}},
            {6, {{"node.name", "alsa_output.main"}, {"media.class", "Audio/Sink"}}},
            {7, {{"node.name", "virtual-loopback"}, {"media.class", "Audio/Source"}, {"node.virtual", "true"}}}};
        Devices::Objects ports{{10, port(1, 11, "AUX2")}, {11, port(1, 12, "AUX3")}, {12, port(1, 13, "AUX0")},
                               {13, port(1, 14, "AUX1")}, {14, port(2, 15, "MONO")}, {15, port(3, 16, "MONO")},
                               {16, port(4, 17, "MONO")}, {17, port(5, 18, "FL")},   {18, port(5, 19, "FR")},
                               {19, port(6, 20, "FL")},   {20, port(7, 21, "FL")},   {21, port(5, 22, "LFE")}};
        // The fourth alias appears before the corresponding raw port.
        ports[9] = port(8, 10, "MONO");
        ports[21]["port.monitor"] = "true";
        auto sources = Devices::list(nodes, ports);
        QCOMPARE(sources.size(), 6);
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(sources[i].name, Devices::Array);
            QCOMPARE(sources[i].key, source(i).key);
            QCOMPARE(sources[i].channel, source(i).channel);
            QVERIFY(sources[i].gain() > 40);
        }
        QCOMPARE(sources[0].title(), "Bottom left");
        QCOMPARE(sources[3].title(), "Bottom right");
        QCOMPARE(sources[3].gain(), std::pow(10.f, 38.f / 20.f));
        QCOMPARE(sources[4].key, "mic-18");
        QCOMPARE(sources[5].channel, "FR");
        // Only fall back to a calibrated alias for a missing port.
        ports.remove(13);
        ports.remove(11);
        sources = Devices::list(nodes, ports);
        QCOMPARE(sources.size(), 6);
        QCOMPARE(sources[1].name, Devices::Rear);
        QCOMPARE(sources[1].gain(), 1.f);
        QVERIFY(sources[2].rawArray);
        QCOMPARE(sources[3].name, Devices::BottomRight);
        QCOMPARE(sources[3].gain(), 1.f);
        ports[25] = port(1, 25, "AUX1");
        QCOMPARE(Devices::list(nodes, ports)[1].name, Devices::Array);
        nodes.remove(1);
        sources = Devices::list(nodes, ports);
        QCOMPARE(sources.size(), 6);
        for (int i = 0; i < 4; ++i) {
            QVERIFY(sources[i].calibrated);
            QCOMPARE(sources[i].gain(), 1.f);
        }
    }

    void missingPortsNeverShiftTheFourthMicrophone() {
        Devices::Objects nodes{{1, {{"node.name", Devices::Array}, {"media.class", "Audio/Source/Internal"}}}};
        Devices::Objects ports{{1, port(1, 1, "AUX4")}, {2, port(1, 2, "")}, {3, port(1, 3, "AUX03")}};
        QVERIFY(Devices::list(nodes, ports).empty());
        ports[2]["port.name"] = "capture_AUX3";
        auto inputs = Devices::list(nodes, ports);
        QCOMPARE(inputs.size(), 1);
        QCOMPARE(inputs[0].key, "bottom-right");
        QCOMPARE(inputs[0].slot, 3);
        QCOMPARE(inputs[0].channel, "AUX3");
        inputs[0].calibrated = true;
        QCOMPARE(inputs[0].gain(), 1.f);

        nodes[1] = {{"node.name", Devices::Bottom}, {"media.class", "Audio/Source"}};
        inputs = Devices::list(nodes, {{1, port(1, 1, "MONO")}});
        QCOMPARE(inputs.size(), 1);
        QCOMPARE(inputs[0].key, "bottom");
        QCOMPARE(inputs[0].title(), "Bottom");
        QCOMPARE(inputs[0].gain(), 1.f);
    }

    void integerEvidence() {
        Source s = source(1);
        QCOMPARE(Devices::precision(s, "S32_LE"), 24);
        QCOMPARE(Devices::precision(s, "S16_LE"), 16);
        QCOMPARE(Devices::precision(s, "F32P"), 0);
        QCOMPARE(Devices::precision(s, {}), 0);
        s.rawArray = false;
        QCOMPARE(Devices::precision(s, "S32_LE"), 0);
        QCOMPARE(Devices::precision(s, "S24_3LE"), 24);
        s.calibrated = true;
        QCOMPARE(Devices::precision(s, "S24_32"), 0);
    }

    void activeFormatUsesOnlyTheSelectedStream() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("card4/pcm2c/sub0"));
        QFile status(dir.filePath("card4/pcm2c/sub0/hw_params"));
        auto set = [&](const QByteArray &value) {
            QVERIFY(status.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(status.write(value), value.size());
            status.close();
        };
        const auto read = [&](const Devices::Properties &props) { return Devices::activePcm(props, dir.path()); };
        const Devices::Properties props{{"api.alsa.path", "hw:Apple,2"}, {"api.alsa.pcm.card", "4"}};
        set("access: MMAP_INTERLEAVED\nformat: S32_LE\nchannels: 4\nrate: 48000\n");
        QCOMPARE(Devices::precision(source(0), read(props)), 24);
        QCOMPARE(read({{"api.alsa.path", "hw:4,2"}}), "S32_LE");
        QVERIFY(read({{"api.alsa.path", "hw:4,2,1"}}).isEmpty());
        QVERIFY(read({{"api.alsa.path", "hw:../card4,2"}}).isEmpty());
        set("format: S16_LE\n");
        QCOMPARE(Devices::precision(source(1), read(props)), 16);
        set("closed\n");
        QVERIFY(read(props).isEmpty());
    }

    void bitExactFiles_data() {
        QTest::addColumn<int>("bits");
        QTest::addColumn<QString>("ext");
        for (int bits : {16, 24, 0}) {
            QTest::addRow("wav-%d", bits) << bits << QString("wav");
            if (bits) QTest::addRow("flac-%d", bits) << bits << QString("flac");
        }
    }

    void bitExactFiles() {
        QFETCH(int, bits);
        QFETCH(QString, ext);
        QTemporaryDir dir;
        const auto path = dir.filePath("original." + ext);
        std::vector<float> input(12345), copy(input.size());
        const int scale = bits ? 1 << (bits - 1) : 1 << 24;
        std::mt19937 rng(42);
        for (auto &x : input)
            x = float(std::uniform_int_distribution<>(-scale, scale - 1)(rng)) / scale;
        input[0] = -1.f;
        input[1] = 1.f / scale;
        input[2] = 1.f - 1.f / scale;
        AudioFile file(path, AudioFile::AtomicExport, 48000, bits);
        file.write(input.data(), input.size());
        QVERIFY(!QFileInfo::exists(path));
        file.finish();
        AudioFile decoded(path);
        QCOMPARE(decoded.frames(), qint64(input.size()));
        QCOMPARE(decoded.bits(), bits);
        decoded.read(copy.data(), copy.size());
        QVERIFY(input == copy);
        QVERIFY_EXCEPTION_THROWN(AudioFile(path, AudioFile::NewOriginal, 48000, bits), AudioError);
    }

    void takesKeepSeparateTracksAndRecover() {
        QTemporaryDir dir;
        const float front[] = {.5f, -.25f, 0};
        const float rear[] = {0, .125f, -.75f};
        const float *channels[] = {front, rear};
        const auto sources = Sources{source(2), source(1, 16)};
        TakeWriter writer(dir.path(), sources, 48000);
        writer.append(channels, 3);
        const auto t = Take::load(writer.finish(true).path);
        QCOMPARE(t.frames, 3);
        QCOMPARE(t.tracks[0].key, "front");
        QCOMPARE(t.tracks[1].bits, 16);
        QCOMPARE(t.bits(), 24);
        QCOMPARE(t.dataBytes(), 15);
        QVERIFY(!t.json().contains("freeBytes"));
        QVERIFY(t.complete);
        QVERIFY(!QFileInfo::exists(t.file("bottom")));
        float values[3];
        AudioFile(t.file("rear")).read(values, 3);
        QCOMPARE(values[2], -.75f);
        const auto unsafe = QFileInfo(t.path).permissions() & (QFileDevice::ReadOther | QFileDevice::ReadGroup);
        QVERIFY(!unsafe);
        TakeWriter interrupted(dir.path(), sources, 48000);
        interrupted.append(channels, 3);
        auto other = Take::load(interrupted.finish(false, 2).path);
        QCOMPARE(other.frames, 3);
        QCOMPARE(other.xruns, 2);
        QVERIFY(!other.complete);
        QVERIFY(other.path != t.path);
    }

    void knownDelays_data() {
        QTest::addColumn<int>("lag");
        QTest::addColumn<int>("polarity");
        QTest::addColumn<int>("margin");
        QTest::newRow("array") << 23 << 1 << 96;
        QTest::newRow("inverted") << -17 << -1 << 96;
        QTest::newRow("usb") << 1338 << 1 << 2400;
        QTest::newRow("early") << -1521 << 1 << 2400;
    }

    void knownDelays() {
        QFETCH(int, lag);
        QFETCH(int, polarity);
        QFETCH(int, margin);
        const int n = 24000;
        std::mt19937 rng(357);
        std::normal_distribution<float> rand;
        std::vector<float> clean(n + 4 * margin), a(n + 2 * margin), b(n + 2 * margin);
        for (auto &v : clean)
            v = .1f * rand(rng);
        for (int i = 0; i < n + 2 * margin; ++i) {
            a[i] = clean[i + margin] + .01f * rand(rng);
            b[i] = clean[i + margin - lag] * polarity + .02f * rand(rng);
        }
        const auto result = Render::align(a.data() + margin, b.data() + margin, n, margin, 48000);
        QCOMPARE(result.lag, lag);
        QVERIFY(result.similarity * polarity > .95f);
    }

    void alignmentAndChannelExport() {
        QTemporaryDir dir;
        std::mt19937 rng(123);
        std::normal_distribution<float> rand;
        constexpr int n = 113301;
        std::vector<float> base(n + 120), a(n), b(n), c(n);
        for (auto &v : base)
            v = .05f * rand(rng);
        for (int i = 0; i < n; ++i) {
            a[i] = base[i + 60];
            b[i] = base[i + 60 - 17];
            c[i] = -base[i + 60 + 9];
        }
        Sources inputs{source(0), source(1), source(2)};
        for (auto &s : inputs)
            s.rawArray = false;
        const float *ptr[]{a.data(), b.data(), c.data()};
        TakeWriter writer(dir.path(), inputs, 48000);
        writer.append(ptr, n);
        const auto t = writer.finish(true);
        const QString path = dir.filePath("result.wav");
        auto report = Render::write(t, path, "mix");
        const int ref = QStringList{"bottom", "rear", "front"}.indexOf(report.reference);
        QVERIFY(ref >= 0);
        const QList<int> lags{0, 17, -9};
        for (int j = 0; j < 3; ++j)
            QCOMPARE(report.delays[j], lags[j] - lags[ref]);
        AudioFile mix(path);
        QCOMPARE(mix.frames(), n);
        QCOMPARE(report.frames, n);
        QCOMPARE(report.waveform.size(), 320);
        std::vector<float> audio(n);
        mix.read(audio.data(), n);
        double mse = 0;
        for (int i = 64; i < n - 64; ++i)
            mse += std::pow(audio[i] - ptr[ref][i], 2);
        QVERIFY2(mse / n < 1e-10, qPrintable(QString::number(mse / n)));
        const QString all = dir.filePath("channels.flac");
        Render::write(t, all, "all");
        AudioFile multi(all);
        QCOMPARE(multi.channels(), 3);
        QCOMPARE(multi.bits(), 24);
        audio.resize(n * 3);
        multi.read(audio.data(), n);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < 3; ++j)
                QVERIFY(std::abs(audio[i * 3 + j] - ptr[j][i]) <= 1.f / 8388608);
        QVERIFY_EXCEPTION_THROWN(Render::write(t, t.file("rear"), "mix"), AudioError);
        QVERIFY_EXCEPTION_THROWN(Render::write(t, path, "unknown"), AudioError);
        QVERIFY_EXCEPTION_THROWN(Render::write(t, path, "bottom", true), AudioError);
        const auto before = QFileInfo(path).size();
        QVERIFY_EXCEPTION_THROWN(Render::write(t, path, "mix", true, [](float p) { return p < .2f; }), AudioError);
        QCOMPARE(QFileInfo(path).size(), before);
    }

    void readjustDelayAcrossWindows() {
        constexpr int block = 24000, blocks = 7, n = block * blocks;
        std::mt19937 rng(271);
        std::normal_distribution<float> normal;
        std::vector<float> a(n), b(n), mixed(n);
        for (auto &sample : a)
            sample = .1f * normal(rng);
        for (int i = 0; i < n; ++i) {
            const int lag = 11 + i / block;
            b[i] = i < lag ? 0.f : a[i - lag];
        }
        auto first = source(0, 0), other = source(2, 0);
        first.rawArray = other.rawArray = false;
        QTemporaryDir dir;
        TakeWriter writer(dir.path(), {first, other}, 48000);
        const float *input[]{a.data(), b.data()};
        writer.append(input, n);
        const auto take = writer.finish(true);
        const auto path = dir.filePath("drift.wav");
        const auto report = Render::write(take, path, "mix");
        QCOMPARE(report.delays.size(), 2);
        QCOMPARE(report.delays[1] - report.delays[0], 11 + blocks - 1);
        AudioFile(path).read(mixed.data(), n);
        const auto &reference = report.reference == first.key ? a : b;
        for (int i = 0; i < n; ++i) {
            // Omit the crossfade and the part overlapping the next delay.
            if (i % block > 1600 && i % block < block - 20) QVERIFY(std::abs(reference[i] - mixed[i]) < 1e-6f);
        }
    }

    void aDamagedMicCannotTakeOverDuringPauses() {
        constexpr int n = 3 * 48000;
        std::vector<float> speech(n), overload(n), mixed(n);
        for (int i = 0; i < n; ++i) {
            if (i >= 48000 && i < 96000) speech[i] = .21f * std::sin(.038f * i);
            overload[i] = i % 2 ? 1.f : -1.f;
        }
        auto a = source(0, 0), b = source(1, 0);
        a.rawArray = b.rawArray = false;
        QTemporaryDir dir;
        TakeWriter writer(dir.path(), {a, b}, 48000);
        const float *input[] = {speech.data(), overload.data()};
        writer.append(input, n);
        const auto t = writer.finish(true);
        const auto path = dir.filePath("checked.wav");
        const auto report = Render::write(t, path, "mix");
        QCOMPARE(report.reference, a.key);
        AudioFile(path).read(mixed.data(), n);
        float error = 0;
        for (int i = 0; i < n; ++i)
            error = std::max(error, std::abs(mixed[i] - speech[i]));
        qInfo("Peak error with a constantly overloaded input %.6f", error);
        QVERIFY2(error < .002f, qPrintable(QString::number(error)));
    }

    void denoiseAndPreserveSignal() {
        constexpr int rate = 48000;
        constexpr int n = 4 * rate + 113;
        std::mt19937 rng(332);
        std::normal_distribution<float> rand;
        std::vector<float> original(n), dry(n), clean(n);
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / rate;
            if (i > rate && i < 3 * rate)
                dry[i] = (.09f + .05f * std::sin(25 * t)) * (std::sin(1450 * t) + .4f * std::sin(2900 * t));
            original[i] = dry[i] + .015f * rand(rng);
        }
        auto s = source(0, 0);
        s.rawArray = false;
        QTemporaryDir dir;
        TakeWriter writer(dir.path(), {s}, rate);
        const float *ptr = original.data();
        writer.append(&ptr, n);
        const auto t = writer.finish(true);
        const auto target = dir.filePath("clean.wav");
        const auto report = Render::write(t, target, "mix", true);
        QCOMPARE(report.frames, n);
        AudioFile(target).read(clean.data(), n);
        double roomA = 0, roomB = 0, signalA = 0, signalB = 0;
        for (int i = 2000; i < n - 2000; ++i) {
            QVERIFY(std::isfinite(clean[i]));
            if (i < rate - 2000 || i > 3 * rate + 2000) {
                roomA += original[i] * original[i];
                roomB += clean[i] * clean[i];
            } else {
                signalA += dry[i] * dry[i];
                signalB += clean[i] * dry[i];
            }
        }
        qInfo("Stationary noise reduction %.2f dB, retained signal %.2f dB", 10 * std::log10(roomA / roomB),
              20 * std::log10(signalB / signalA));
        QVERIFY(roomB < roomA * .35);
        QVERIFY(signalB > .9 * signalA);
        std::vector<float> untouched(n);
        AudioFile(t.file("bottom")).read(untouched.data(), n);
        QVERIFY(original == untouched);
    }

    void shortAndSilentRecordings() {
        QTemporaryDir dir;
        for (const int count : {1, 87, 512, 513, 1024, 33877}) {
            std::vector<float> silence(count);
            const float *p = silence.data();
            TakeWriter writer(dir.path(), {source(1, 16)}, 44100);
            writer.append(&p, count);
            const auto t = writer.finish(true);
            const auto report = Render::write(t, dir.filePath(QString("mix-%1.wav").arg(count)), "mix", true);
            QCOMPARE(report.frames, count);
            QCOMPARE(report.peak, 0.f);
            QCOMPARE(report.bits, 16);
        }
    }

    void conflictingFileDuringExportStaysIntact() {
        QTemporaryDir dir;
        const auto target = dir.filePath("result.wav");
        {
            AudioFile exportFile(target, AudioFile::AtomicExport, 48000, 24);
            const float samples[]{.25f, -.25f};
            exportFile.write(samples, 2);
            QFile competitor(target);
            QVERIFY(competitor.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(competitor.write("other data"), 10);
            competitor.close();
            QVERIFY_EXCEPTION_THROWN(exportFile.finish(), AudioError);
        }
        QFile check(target);
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.readAll(), QByteArray("other data"));
        QVERIFY(QDir(dir.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
    }

    void rejectInvalidRecordingAndKeepDestination() {
        QTemporaryDir dir;
        auto s = source(0);
        s.key = "../escape";
        QVERIFY_EXCEPTION_THROWN(TakeWriter(dir.path(), {s}, 48000), AudioError);
        auto duplicate = source(0);
        QVERIFY_EXCEPTION_THROWN(TakeWriter(dir.path(), {duplicate, duplicate}, 48000), AudioError);
        QFile dest(dir.filePath("test.wav"));
        QVERIFY(dest.open(QFile::WriteOnly));
        dest.write("preserved");
        dest.close();
        {
            AudioFile cancelled(dest.fileName(), AudioFile::AtomicExport, 48000, 16);
            const float samples[2]{};
            cancelled.write(samples, 2);
        }
        QVERIFY(dest.open(QFile::ReadOnly));
        QCOMPARE(dest.readAll(), QByteArray("preserved"));
    }
};

QTEST_GUILESS_MAIN(AudioTests)
#include "audio_tests.moc"
