#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "demo.h"
#include "panel.h"
#include "source.h"
#include "theme.h"
#include "translator.h"
#include <QJsonArray>

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name) return child;
        if (auto *found = item(child, name)) return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command,
          "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8() + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0) break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0) break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(') continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakePicker final : public FilePicker {
  public:
    QUrl suggestion;
    void save(const QUrl &suggested) override { suggestion = suggested; }
    void cancel() override { suggestion = QUrl(); }
};

struct Window {
    QTemporaryDir dir;
    Translator translator{dir.filePath("language")};
    Theme theme{dir.path()};
    FakePicker picker;
    DemoCapture *const capture = new DemoCapture;
    Backend backend{capture, dir.filePath("sessions"), &picker, true};
    QStringList warnings;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;

    Window() {
        theme.followWindowIcon();
        QCoreApplication::installTranslator(&translator);
        QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
        QObject::connect(&translator, &Translator::changed, &backend, &Backend::changed);
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("panel", Panel{}.layout({432, 732}));
        engine.load(QUrl("qrc:/Main.qml"));
        if (!engine.rootObjects().isEmpty()) window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    }

    QQuickItem *find(const QString &name) const { return item(window->contentItem(), name); }
    QObject *sheet() const { return window->findChild<QObject *>("sheet"); }
    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
        QTest::keyClick(window, key, modifiers);
    }
    bool tap(const QString &name, double fraction = .5) const {
        auto *button = find(name);
        if (!button || !button->isVisible() || !button->isEnabled()) return false;
        const auto pt = button->mapToScene({button->width() * fraction, button->height() / 2}).toPoint();
        static auto *device = QTest::createTouchDevice();
        QTest::touchEvent(window, device).press(0, pt, window);
        QTest::touchEvent(window, device).release(0, pt, window);
        return true;
    }
    bool ready() const {
        if (!window || !QTest::qWaitForWindowExposed(window)) return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    QString boundsError(const QString &name) const {
        const auto *target = find(name);
        if (!target || !target->isVisible()) return name + " is missing";
        const auto bounds = target->mapRectToScene(target->boundingRect());
        if (bounds.width() < 44 || bounds.height() < 44) return name + " is too small";
        QRectF outer(0, 0, window->width(), window->height());
        for (auto *p = target->parentItem(); p; p = p->parentItem())
            if (p->clip()) outer = outer.intersected(p->mapRectToScene(p->boundingRect()));
        if (!outer.adjusted(-1, -1, 1, 1).contains(bounds))
            return name + " clipped at " + QString::number(bounds.bottom()) + "/" + QString::number(outer.bottom());
        return {};
    }
};

} // namespace

class OmarecTests : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void themeFallsBackToOmarchyATokyoNight() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#7aa2f7"));
        QCOMPARE(theme.background(), QColor("#1a1b26"));
        QCOMPARE(theme.foreground(), QColor("#a9b1d6"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#f7768e"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Base save", "Open": "Base open"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Regional save"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Regional save"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Base open"));
        QCOMPARE(translator.translate("Main", "Quit"), QString("Quit"));
        QVERIFY(translator.translate("Main", "Unknown test key").isNull());
    }

    void localPackOverridesOnlyItsOwnEntries() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("language"), "da\n"));
        QVERIFY(write(dir.filePath("da.json"), R"({"Record": "Local record button", "Quit": ""})"));
        Translator translator(dir.filePath("language"), dir.path());
        QCOMPARE(translator.translate("Main", "Record"), QString("Local record button"));
        const auto bundled = readCatalog(":/i18n/da.json");
        QCOMPARE(translator.translate("Main", "Quit"), bundled.value("Quit").toString());
        QVERIFY(write(dir.filePath("language"), "en\n"));
        QTRY_COMPARE(translator.translate("Main", "Record"), QString("Record"));
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Local save"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Local save"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(
            write(dir.path() + "/ru.json",
                  R"({"%n clips": {"one": "%n one", "few": "%n few", "many": "%n many", "other": "%n other"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n one"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n few"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n many"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"} ||
                                    value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key)) problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty()) problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed) problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void logoFollowsThemeWithoutReopeningWindow() {
        Window ui;
        QVERIFY(ui.ready());
        auto *mark = ui.find("brandMark");
        QVERIFY(mark);
        const auto accentPixel = [] {
            const auto image = QGuiApplication::windowIcon().pixmap(256).toImage();
            return image.isNull() ? QColor() : image.pixelColor(image.width() / 2, image.height() / 2);
        };
        QCOMPARE(accentPixel(), QColor("#7aa2f7"));
        QCOMPARE(mark->property("ink").value<QColor>(), QColor("#7aa2f7"));
        const QImage original(":/omarec.svg");
        QVERIFY(!original.isNull());
        QCOMPARE(original.pixelColor(128, 128), ui.theme.accent());
        QCOMPARE(original.pixelColor(128, 52), ui.theme.accent());
        QCOMPARE(original.pixelColor(112, 128), ui.theme.background());
        QCOMPARE(original.pixelColor(196, 52), QColor("#f7768e"));
        QVERIFY(QDir(ui.dir.path()).mkpath("theme"));
        const QString colors = ui.dir.filePath("theme/colors.toml");
        for (const QByteArray &hex : {QByteArray("#1e66f5"), QByteArray("#aaccee")}) {
            QVERIFY(write(colors, "accent = \"" + hex + "\"\n"));
            const QColor next(QString::fromLatin1(hex));
            QTRY_COMPARE(mark->property("ink").value<QColor>(), next);
            QTRY_COMPARE(accentPixel(), next);
        }
        // A custom theme can exchange Tokyo Night's blue and navy.
        QVERIFY(write(colors, "accent = \"#1a1b26\"\nbackground = \"#7aa2f7\"\nred = \"#bb9af7\"\n"));
        QTRY_COMPARE(accentPixel(), QColor("#1a1b26"));
        const auto recolored = QGuiApplication::windowIcon().pixmap(256).toImage();
        QCOMPARE(recolored.pixelColor(112, 128), QColor("#7aa2f7"));
        QCOMPARE(recolored.pixelColor(196, 52), QColor("#bb9af7"));
        QVERIFY(QFile::remove(colors));
        QTRY_COMPARE(mark->property("ink").value<QColor>(), QColor("#7aa2f7"));
        QTRY_COMPARE(accentPixel(), QColor("#7aa2f7"));
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void fourthMicrophoneOnPhone() {
        Window ui;
        QVERIFY(ui.ready());
        QTRY_COMPARE(ui.backend.selected(), 3);
        ui.window->resize(432, 724);
        Devices::Objects nodes{{1, {{"node.name", Devices::Array}, {"media.class", "Audio/Source/Internal"}}}};
        Devices::Objects ports;
        for (int i = 0; i < 4; ++i)
            ports[i + 2] = {{"node.id", "1"}, {"object.serial", QString::number(i + 2)}, {"port.direction", "out"},
                            {"audio.channel", QString("AUX%1").arg(i)}};
        emit ui.capture->available(Devices::list(nodes, ports));
        QTRY_COMPARE(ui.backend.selected(), 4);
        QTRY_VERIFY(ui.boundsError("channel-3").isEmpty());
        QCOMPARE(ui.backend.inputs()[0].toMap()["title"].toString(), "Bottom left");
        QCOMPARE(ui.backend.inputs()[3].toMap()["title"].toString(), "Bottom right");
        ui.key(Qt::Key_4);
        QCOMPARE(ui.backend.selected(), 3);
        QVERIFY(ui.backend.inputs()[0].toMap()["selected"].toBool());
        QVERIFY(!ui.backend.inputs()[3].toMap()["selected"].toBool());
        QVERIFY(ui.tap("channel-3"));
        QTRY_COMPARE(ui.backend.selected(), 4);
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        Window ui;
        QVERIFY(ui.ready());
        QTRY_COMPARE(ui.backend.selected(), 3);
        const auto primary = ui.find("primary");
        QVERIFY(primary);
        QCOMPARE(primary->property("text"), "Record");
        QCOMPARE(primary->property("ink").value<QColor>(), ui.theme.accentForeground());
        ui.key(Qt::Key_2);
        QCOMPARE(ui.backend.selected(), 2);
        ui.key(Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(ui.backend.selected(), 3);
        ui.key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(ui.backend.selected(), 2);
        ui.key(Qt::Key_A);
        QCOMPARE(ui.backend.selected(), 3);
        ui.key(Qt::Key_A);
        QVERIFY(!ui.backend.canRecord());
        ui.key(Qt::Key_Space);
        QCOMPARE(ui.backend.mode(), "idle");
        ui.key(Qt::Key_A);
        ui.key(Qt::Key_N);
        QVERIFY(!ui.backend.denoise());
        QTest::keyClick(ui.window, '?');
        QVERIFY(ui.sheet());
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        ui.key(Qt::Key_Space);
        QCOMPARE(ui.backend.mode(), "idle");
        ui.key(Qt::Key_Escape);
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        ui.key(Qt::Key_Space);
        QTRY_COMPARE(ui.backend.mode(), "recording");
        ui.key(Qt::Key_1);
        QCOMPARE(ui.backend.selected(), 3);
        ui.key(Qt::Key_Q);
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        QCOMPARE(ui.sheet()->property("page"), "quit");
        ui.key(Qt::Key_Escape);
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        QCOMPARE(ui.backend.mode(), "recording");
        ui.key(Qt::Key_P);
        QTRY_COMPARE(ui.backend.mode(), "paused");
        ui.key(Qt::Key_P);
        QTRY_COMPARE(ui.backend.mode(), "recording");
        ui.key(Qt::Key_Space);
        QTRY_COMPARE(ui.backend.mode(), "review");
        QCOMPARE(ui.backend.track(), "mix");
        QVERIFY(ui.backend.duration() > 0);
        ui.key(Qt::Key_Right);
        QCOMPARE(ui.backend.position(), ui.backend.duration());
        ui.key(Qt::Key_Left);
        QCOMPARE(ui.backend.position(), 0);
        ui.key(Qt::Key_N, Qt::ControlModifier);
        QCOMPARE(ui.backend.mode(), "idle");
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void liveWindowLanguageAndDirection() {
        Window ui;
        QVERIFY(ui.ready());
        const auto library = ui.find("libraryButton");
        QVERIFY(library);
        const auto rtl = [&] { return ui.window->property("rightToLeft").toBool(); };
        QVERIFY(!rtl());
        const auto x = [&] { return library->mapToScene(QPointF()).x(); };
        QTRY_VERIFY(x() > ui.window->width() / 2);
        QVERIFY(write(ui.dir.filePath("language"), "ar"));
        QTRY_VERIFY(rtl());
        QTRY_VERIFY(x() < ui.window->width() / 2);
        QVERIFY(write(ui.dir.filePath("language"), "da"));
        QTRY_VERIFY(!rtl());
        QTRY_VERIFY(x() > ui.window->width() / 2);
        const auto label = readCatalog(":/i18n/da.json").value("Record").toString();
        QVERIFY(!label.isEmpty() && label != "Record");
        QTRY_COMPARE(ui.find("primary")->property("text"), label);
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void navigateChannelsWithTheKeyboard() {
        Window ui;
        QVERIFY(ui.ready());
        QTRY_COMPARE(ui.backend.selected(), 3);
        ui.key(Qt::Key_Tab);
        QTRY_VERIFY(ui.find("inputs")->hasActiveFocus());
        ui.key(Qt::Key_Down);
        QCOMPARE(ui.find("inputs")->property("currentIndex").toInt(), 1);
        ui.key(Qt::Key_Return);
        QCOMPARE(ui.backend.selected(), 2);
        QVERIFY(!ui.backend.inputs()[1].toMap()["selected"].toBool());
        ui.key(Qt::Key_Up);
        ui.key(Qt::Key_Return);
        QCOMPARE(ui.backend.selected(), 1);
        QVERIFY(ui.backend.inputs()[2].toMap()["selected"].toBool());
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void touchRecordReopenAndExport() {
        Window ui;
        QVERIFY(ui.ready());
        QTRY_COMPARE(ui.backend.selected(), 3);
        QTRY_VERIFY(ui.find("channel-1"));
        QVERIFY(ui.tap("channel-1"));
        QTRY_COMPARE(ui.backend.selected(), 2);
        QVERIFY(ui.tap("primary"));
        QTRY_COMPARE(ui.backend.mode(), "recording");
        QTRY_VERIFY(ui.backend.duration() >= 200);
        QVERIFY(ui.tap("secondary"));
        QTRY_COMPARE(ui.backend.mode(), "paused");
        QVERIFY(ui.tap("secondary"));
        QTRY_COMPARE(ui.backend.mode(), "recording");
        QVERIFY(ui.tap("primary"));
        QTRY_COMPARE(ui.backend.mode(), "review");
        QVERIFY(ui.backend.notice().isEmpty());
        QDir sessions(ui.dir.filePath("sessions"));
        const auto recordings = sessions.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(recordings.size(), 1);
        QDir recording(sessions.filePath(recordings.first()));
        const auto previews = QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot;
        QCOMPARE(recording.entryList(previews).size(), 1);
        QCOMPARE(recording.entryList({"*.wav"}, QDir::Files).size(), 2);
        QTRY_VERIFY(ui.find("channel-2"));
        QVERIFY(ui.tap("channel-2"));
        QTRY_COMPARE(ui.backend.mode(), "review");
        QCOMPARE(ui.backend.track(), "front");
        QVERIFY(!ui.find("noise")->isEnabled());
        QVERIFY(ui.tap("waveform", .6));
        QTRY_VERIFY(ui.backend.position() > ui.backend.duration() / 2);
        QVERIFY(ui.tap("exportButton"));
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        QVERIFY(ui.tap("allAudio"));
        QVERIFY(ui.tap("flac"));
        QVERIFY(ui.tap("saveDefault"));
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        QTRY_COMPARE(ui.backend.mode(), "review");
        QVERIFY2(!ui.backend.error(), qPrintable(ui.backend.notice()));
        QDir exports(ui.dir.filePath("sessions/Exports"));
        const auto files = exports.entryList({"*.flac"}, QDir::Files);
        QCOMPARE(files.size(), 1);
        AudioFile audio(exports.filePath(files.first()));
        QCOMPARE(audio.channels(), 2);
        QCOMPARE(audio.bits(), 24);
        QVERIFY(ui.tap("closeSheet") == false);
        ui.backend.dismiss();
        QVERIFY(ui.tap("secondary"));
        QTRY_COMPARE(ui.backend.mode(), "idle");
        QTRY_VERIFY(recording.entryList(previews).isEmpty());
        QCOMPARE(recording.entryList({"*.wav"}, QDir::Files).size(), 2);
        QVERIFY(ui.tap("libraryButton"));
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        QTRY_COMPARE(ui.backend.library().size(), 1);
        QTRY_VERIFY(ui.find("take-0"));
        QVERIFY(ui.tap("take-0"));
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        QTRY_COMPARE(ui.backend.mode(), "review");
        QCOMPARE(ui.backend.selected(), 2);
        QCOMPARE(ui.backend.track(), "mix");
        ui.backend.exportAudio(false, false, true);
        QVERIFY(ui.picker.suggestion.isLocalFile());
        emit ui.picker.selected(QUrl::fromLocalFile(ui.dir.filePath("test")));
        QTRY_COMPARE(ui.backend.mode(), "review");
        QCOMPARE(AudioFile(ui.dir.filePath("test.wav")).channels(), 1);
        ui.backend.exportAudio(false, false, true);
        emit ui.picker.selected(QUrl::fromLocalFile(ui.dir.filePath("test.wav")));
        QTRY_COMPARE(ui.backend.mode(), "review");
        QVERIFY(ui.backend.error());
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void keyboardArchiveAndExport() {
        Window ui;
        QVERIFY(ui.ready());
        ui.window->resize(480, 276);
        const QString root = ui.dir.filePath("sessions");
        const auto first = DemoCapture::sample(root, 1);
        // An archive lists only the small manifests and defers audio I/O
        // until an entry is opened. Only the first entry needs sound files.
        for (int i = 0; i < 100; ++i) {
            const auto other = root + QString("/2000-01-01_01-01-01-000-%1").arg(i, 6, 16, QChar('0'));
            QVERIFY(QDir().mkpath(other));
            QVERIFY(QFile::copy(first.path + "/take.json", other + "/take.json"));
        }
        ui.key(Qt::Key_L);
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        QTRY_COMPARE(ui.backend.library().size(), 101);
        QTRY_VERIFY(ui.find("take-0"));
        QVERIFY(!ui.find("take-99"));
        ui.key(Qt::Key_Tab);
        QTRY_VERIFY(ui.find("recordingsList")->hasActiveFocus());
        ui.key(Qt::Key_Down);
        QTRY_COMPARE(ui.find("recordingsList")->property("currentIndex"), 1);
        ui.key(Qt::Key_Up);
        ui.key(Qt::Key_Return);
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        QTRY_COMPARE(ui.backend.mode(), "review");
        ui.key(Qt::Key_E);
        QTRY_VERIFY(ui.sheet()->property("opened").toBool());
        ui.key(Qt::Key_Tab);
        ui.key(Qt::Key_Tab);
        QTRY_VERIFY(ui.find("allAudio")->hasActiveFocus());
        ui.key(Qt::Key_Return);
        QVERIFY(ui.sheet()->property("allChannels").toBool());
        ui.key(Qt::Key_Tab);
        ui.key(Qt::Key_Tab);
        ui.key(Qt::Key_Space);
        QVERIFY(ui.sheet()->property("flac").toBool());
        ui.key(Qt::Key_Tab);
        QTRY_VERIFY(ui.find("saveDefault")->hasActiveFocus());
        QTRY_VERIFY(ui.boundsError("saveDefault").isEmpty());
        ui.key(Qt::Key_Return);
        QTRY_COMPARE(ui.backend.mode(), "review");
        QTRY_VERIFY(!ui.sheet()->property("visible").toBool());
        QCOMPARE(QDir(root + "/Exports").entryList({"*.flac"}, QDir::Files).size(), 1);
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void phoneAndTabletMatrix() {
        Window ui;
        QVERIFY(ui.ready());
        QTRY_COMPARE(ui.backend.selected(), 3);
        QFile table(QFINDTESTDATA("panels.tsv"));
        QVERIFY(table.open(QFile::ReadOnly));
        const auto rows = table.readAll().trimmed().split('\n').mid(1);
        QVERIFY(rows.size() >= 83);
        QTRY_COMPARE(ui.translator.language(), "en");
        QTRY_COMPARE(ui.find("primary")->property("text"), "Record");
        for (int state = 0; state < 3; ++state) {
            if (state > 0) {
                ui.backend.activate();
                QTRY_COMPARE(ui.backend.mode(), state == 1 ? "recording" : "review");
            }
            QSet<QSize> drawn;
            QSet<QString> configurations;
            for (const auto &row : rows) {
                const auto cells = row.split('\t');
                QCOMPARE(cells.size(), 8);
                const double scale = cells[3].toDouble();
                const QSize native(cells[1].toInt(), cells[2].toInt());
                const bool geometry = cells[4].toInt();
                const QJsonObject entry{
                    {"compatible", QString::fromLatin1(cells[0])}, {"scale", scale},
                    {"corner_radius", cells[5].toDouble()},        {"notch", QJsonObject{{"bottom", cells[6].toInt()}}},
                    {"width", geometry ? native.width() : 0},      {"height", geometry ? native.height() : 0}};
                const Panel panel = Panel::match(cells[0] + '\0' + "apple,soc", {{"screens", QJsonArray{entry}}});
                QCOMPARE(panel.compatible, QString::fromLatin1(cells[0]));
                QCOMPARE(panel.scale, scale);
                QList<QSize> sizes{native / scale, native.transposed() / scale};
                for (auto &size : sizes)
                    size.rheight() -= 44;
                if (panel.notch > 0) sizes << native / scale;
                for (const auto size : sizes) {
                    const auto profile = panel.layout(size);
                    QCOMPARE(profile["width"].toInt(), size.width());
                    QCOMPARE(profile["height"].toInt(), size.height());
                    const QString config =
                        QString("%1-%2-%3-%4").arg(size.width()).arg(size.height()).arg(panel.notch).arg(panel.corner);
                    if (configurations.contains(config)) continue;
                    configurations.insert(config);
                    drawn.insert(size);
                    ui.engine.rootContext()->setContextProperty("panel", profile);
                    ui.window->resize(size);
                    QCoreApplication::processEvents();
                    const auto image = ui.window->grabWindow();
                    QCOMPARE(image.size(), size);
                    QStringList targets{"primary", "helpButton", "noise", "channel-0", "channel-1", "channel-2"};
                    if (state != 1) targets << "libraryButton";
                    if (state > 0) targets << "secondary";
                    if (state == 2) targets << "exportButton" << "channel-3" << "seekTarget";
                    if (state == 0) targets << "allButton";
                    for (const auto &target : targets) {
                        const QString error = ui.boundsError(target);
                        QVERIFY2(error.isEmpty(), qPrintable(QString("%1 %2x%3 %4 %5")
                                                                 .arg(QString::fromLatin1(cells[0]))
                                                                 .arg(size.width())
                                                                 .arg(size.height())
                                                                 .arg(ui.backend.mode(), error)));
                    }
                }
            }
            qInfo() << rows.size() << "profiles," << drawn.size() << "logical viewports," << configurations.size()
                    << "layouts" << ui.backend.mode();
        }
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }
};

QTEST_MAIN(OmarecTests)
#include "omarec_tests.moc"
