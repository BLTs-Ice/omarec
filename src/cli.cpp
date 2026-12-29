#include "cli.h"
#include "demo.h"
#include "render.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QTextStream>
#include <csignal>
#include <sys/signalfd.h>
#include <unistd.h>

namespace {
const char *usage = R"(Omarec — multichannel recorder for Omarchy A

  omarec [open]                                      Start the app
  omarec demo                                        Try a temporary synthetic session
  omarec sources                                     List selectable ports without recording
  omarec record --inputs KEY,KEY --seconds N --output DIR
  omarec sample --output DIR [--seconds N]           Make a synthetic take
  omarec inspect TAKE                                Check the original files
  omarec export TAKE --output FILE.wav [--track KEY] [--denoise]
  omarec skill install                               Install the local agent guide

Use --json with any non-GUI command. Inputs may be all or a list of exact
source keys. A track can be mix (default), all (multichannel) or an input
key. Export accepts new .wav or .flac files. TAKE is a recording directory.
)";

QJsonObject describe(const Take &t) {
    auto object = t.json();
    object.insert("path", t.path);
    return object;
}

QJsonObject pipeCommand(const QStringList &inputs, const QString &root, int seconds) {
    QEventLoop loop;
    PipeCapture capture;
    QString error;
    QJsonObject result;
    bool started = false;
    QObject::connect(&capture, &Capture::available, &loop, [&](const Sources &sources) {
        if (started) return;
        if (inputs.isEmpty()) {
            QJsonArray list;
            for (const auto &s : sources)
                list.append(QJsonObject{{"key", s.key},
                                        {"name", s.name},
                                        {"title", s.title()},
                                        {"channel", s.channel},
                                        {"rawArray", s.rawArray},
                                        {"gainApplied", s.calibrated}});
            result["sources"] = list;
            loop.quit();
            return;
        }
        Sources selected;
        for (const auto &s : sources)
            if (inputs == QStringList{"all"} || inputs.contains(s.key)) selected.append(s);
        if (selected.isEmpty() || (inputs != QStringList{"all"} && selected.size() != inputs.size())) {
            error = "Unavailable or duplicate microphone key.";
            loop.quit();
            return;
        }
        started = true;
        capture.start(selected, root, seconds * 1000);
    });
    QObject::connect(&capture, &Capture::unavailable, &loop, [&](const QString &why) {
        if (!started) {
            error = why;
            loop.quit();
        }
    });
    QObject::connect(&capture, &Capture::finished, &loop, [&](const Take &take, const QString &why) {
        error = why;
        if (take.valid()) result = describe(take);
        if (error.isEmpty() && !take.valid()) error = "No frames recorded.";
        loop.quit();
    });
    // An interrupt stops at the last complete cycle and closes all WAV headers.
    sigset_t signalsToBlock, old;
    sigemptyset(&signalsToBlock);
    sigaddset(&signalsToBlock, SIGINT);
    sigaddset(&signalsToBlock, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signalsToBlock, &old);
    const int fd = signalfd(-1, &signalsToBlock, SFD_NONBLOCK | SFD_CLOEXEC);
    std::unique_ptr<QSocketNotifier> stopper;
    if (fd >= 0) {
        stopper = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        QObject::connect(stopper.get(), &QSocketNotifier::activated, &loop, [&] {
            signalfd_siginfo signalInfo{};
            if (::read(fd, &signalInfo, sizeof(signalInfo)) <= 0) return;
            if (started)
                capture.stop();
            else {
                error = "Cancelled.";
                loop.quit();
            }
        });
    }
    QTimer::singleShot(0, &capture, &Capture::open);
    loop.exec();
    stopper.reset();
    if (fd >= 0) close(fd);
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
    if (!error.isEmpty()) throw AudioError(result.contains("path") ? error + " " + result["path"].toString() : error);
    return result;
}

QJsonObject installSkill() {
    QDir dir(QDir::homePath() + "/.agents/skills/omarec");
    QFile skill(":/agent.md");
    QSaveFile output(dir.filePath("SKILL.md"));
    output.setDirectWriteFallback(false);
    if (QFileInfo::exists(output.fileName()) || !dir.mkpath(".") || !skill.open(QIODevice::ReadOnly) ||
        !output.open(QIODevice::WriteOnly) || output.write(skill.readAll()) != skill.size() || !output.commit())
        throw AudioError("Cannot install the guide. Check permissions or an existing SKILL.md.");
    return {{"path", output.fileName()}};
}

QJsonObject command(const QStringList &args) {
    QCommandLineParser parser;
    parser.addOptions({{"json", "Machine-readable output."},
                       {"inputs", "Microphone keys.", "list"},
                       {"seconds", "Duration.", "seconds"},
                       {"output", "Destination.", "path"},
                       {"track", "Channel or mix.", "key", "mix"},
                       {"denoise", "Reduce noise."}});
    if (!parser.parse(args)) throw AudioError(parser.errorText());
    const auto words = parser.positionalArguments();
    const auto mode = words.value(0);
    const auto path = parser.value("output");
    const auto track = parser.value("track");
    const int seconds = parser.value("seconds").toInt();
    QStringList valid{"json"};
    if (mode == "record") valid << "inputs" << "seconds" << "output";
    if (mode == "sample") valid << "seconds" << "output";
    if (mode == "export") valid << "output" << "track" << "denoise";
    const auto options = parser.optionNames();
    for (const auto &option : options)
        if (!valid.contains(option) || options.count(option) > 1)
            throw AudioError("Invalid or repeated option --" + option);
    if (words == QStringList{"sources"}) return pipeCommand({}, {}, 0);
    if (words == QStringList{"skill", "install"}) return installSkill();
    if (words == QStringList{"record"}) {
        const auto keys = parser.value("inputs");
        if (keys.isEmpty() || path.isEmpty() || seconds < 1 || seconds > 86400 ||
            qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT"))
            throw AudioError("Recording requires --inputs, --seconds (1–86400) and --output.");
        return pipeCommand(keys.split(','), path, seconds);
    }
    if (words == QStringList{"sample"}) {
        const int duration = parser.isSet("seconds") ? seconds : 4;
        if (path.isEmpty() || duration < 1 || duration > 600)
            throw AudioError("Sample requires --output and optionally --seconds (1–600).");
        return describe(DemoCapture::sample(path, duration));
    }
    if (mode == "inspect" && words.size() == 2) return describe(Take::load(words[1]));
    if (mode == "export" && words.size() == 2) {
        if (path.isEmpty() || QFileInfo::exists(path)) throw AudioError("Choose a new export file.");
        auto obj = Render::write(Take::load(words[1]), path, track, parser.isSet("denoise")).json();
        obj["path"] = QFileInfo(path).absoluteFilePath();
        obj["track"] = track;
        return obj;
    }
    throw AudioError("Invalid command. See omarec --help.");
}
} // namespace

int runCommand(const QStringList &args) {
    const bool json = args.contains("--json");
    auto print = [json](FILE *stream, const QJsonObject &obj) {
        QTextStream(stream) << QJsonDocument(obj).toJson(json ? QJsonDocument::Compact : QJsonDocument::Indented)
                            << (json ? "\n" : "");
    };
    if (args.contains("--help") || args.contains("-h")) {
        if (json)
            print(stdout, {{"usage", usage}});
        else
            QTextStream(stdout) << usage;
        return 0;
    }
    if (args.contains("--version")) {
        if (json)
            print(stdout, {{"version", QCoreApplication::applicationVersion()}});
        else
            QTextStream(stdout) << "Omarec " << QCoreApplication::applicationVersion() << '\n';
        return 0;
    }
    try {
        print(stdout, command(args));
        return 0;
    } catch (const std::exception &error) {
        if (json)
            print(stderr, {{"error", QString::fromUtf8(error.what())}});
        else
            QTextStream(stderr) << error.what() << '\n';
        return 1;
    }
}
