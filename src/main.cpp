// puck — Native Omarchy companion and LAN bridge for Puck OS.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool hasArg(int argc, char *argv[], const char *flag) {
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], flag) == 0) {
            return true;
        }
    }
    return false;
}

int runHeadless(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("puck");
    app.setApplicationVersion("0.1.0");

    QTextStream out(stdout);
    QTextStream err(stderr);

    if (hasArg(argc, argv, "--help") || hasArg(argc, argv, "-h")) {
        out << "Usage: puck [serve | --headless | --help | --version]\n"
            << "  puck           Open the Puck Omarchy companion window (runs the bridge live)\n"
            << "  puck serve     Run the authenticated LAN HTTP bridge headlessly (no display)\n";
        return 0;
    }
    if (hasArg(argc, argv, "--version") || hasArg(argc, argv, "-v")) {
        out << "puck 0.1.0\n";
        return 0;
    }

    Theme theme;
    Backend backend(&theme);
    if (!backend.running()) {
        err << "Failed to start Puck bridge: " << backend.statusError() << "\n";
        return 1;
    }
    out << "Puck bridge listening on " << backend.bridgeUrl() << "\n";
    out.flush();
    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    if (hasArg(argc, argv, "serve") || hasArg(argc, argv, "--headless")
        || hasArg(argc, argv, "--help") || hasArg(argc, argv, "-h")
        || hasArg(argc, argv, "--version") || hasArg(argc, argv, "-v")) {
        return runHeadless(argc, argv);
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("puck");
    app.setApplicationVersion("0.1.0");

    // Matches the window to puck.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("puck");
    app.setWindowIcon(QIcon::fromTheme("puck", QIcon(":/puck.svg")));

    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    const bool lookMode = !qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT").isEmpty();
    // Avoid colliding with an already-running bridge on port 8765 during offscreen visual checks.
    Backend backend(&theme, {}, {}, !lookMode);
    if (lookMode) {
        backend.startServer("127.0.0.1", 0);
    }

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2) {
            window->resize(size[0].toInt(), size[1].toInt());
        }
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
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
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                window->grabWindow().save(shot);
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
