// Omarec — simultaneous microphone tracks on Omarchy A and Linux desktops.

#include <QGuiApplication>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "demo.h"
#include "panel.h"
#include "portalfilepicker.h"
#include "theme.h"
#include "translator.h"
#include <QScreen>
#include <QTemporaryDir>

int main(int argc, char *argv[]) {
    const QString verb = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    if (argc > 2 || (!verb.isEmpty() && verb != "open" && verb != "demo")) {
        QCoreApplication app(argc, argv);
        app.setApplicationName("omarec");
        app.setApplicationVersion(OMAREC_VERSION);
        return runCommand(app.arguments());
    }
    const Panel panel = Panel::current();
    // Omarchy A can run without GPU acceleration. Respect a user-selected
    // backend on the device and keep Qt's own default on desktops.
    if (!qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT") ||
        (panel.touch && qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND") &&
         qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND")))
        QQuickWindow::setSceneGraphBackend("software");
    QGuiApplication app(argc, argv);
    app.setApplicationName("omarec");
    app.setApplicationVersion(OMAREC_VERSION);

    // Matches the window to omarec.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("omarec");

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    Translator translator({}, dataHome.isEmpty() ? QString() : dataHome + "/i18n");
    app.installTranslator(&translator);

    Theme theme;
    theme.followWindowIcon();
    const bool simulated = verb == "demo" || !qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT");
    std::unique_ptr<QTemporaryDir> temporary;
    if (simulated) {
        temporary = std::make_unique<QTemporaryDir>();
        if (!temporary->isValid()) return 1;
    }
    PortalFilePicker picker;
    Backend backend(simulated ? static_cast<Capture *>(new DemoCapture) : new PipeCapture,
                    simulated ? temporary->path() : Take::defaultRoot(), &picker, simulated);
    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("panel", panel.layout(app.primaryScreen()->availableGeometry().size()));
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::changed);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0 &&
                        shortcut->property("enabled").toBool() &&
                        QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                              : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::exit(0);
        });
    }

    return app.exec();
}
