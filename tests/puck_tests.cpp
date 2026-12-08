#include <QDir>
#include <QFile>
#include <QImage>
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
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QtTest>

#include "actions.h"
#include "appcatalog.h"
#include "backend.h"
#include "bridgeserver.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name) {
            return child;
        }
        if (auto *found = item(child, name)) {
            return found;
        }
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();) {
        found << it.next().captured();
    }
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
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
            while (i < code.size() && code[i].isSpace()) {
                ++i;
            }
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0) {
                    break;
                }
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0) {
                    break;
                }
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_')) {
                    ++i;
                }
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(') {
                    continue;
                }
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
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{') {
                        ++depth;
                    } else if ((d == ')' || d == ']' || d == '}') && depth-- == 0) {
                        break;
                    } else if (d == ',' && depth == 0) {
                        ++commas;
                    }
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

struct HttpReply {
    int status = 0;
    QJsonObject json;
    QByteArray rawBody;
};

HttpReply sendHttp(quint16 port, const QByteArray &method, const QByteArray &path, const QByteArray &key = {},
                   const QByteArray &body = {}) {
    QTcpSocket sock;
    sock.connectToHost(QHostAddress::LocalHost, port);
    if (!sock.waitForConnected(2000)) {
        return {};
    }
    QByteArray req = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    if (!key.isEmpty()) {
        req += "X-Puck-Key: " + key + "\r\n";
    }
    if (!body.isEmpty()) {
        req += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    }
    req += "Connection: close\r\n\r\n" + body;
    sock.write(req);
    sock.flush();

    QByteArray raw;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        if (sock.bytesAvailable() > 0) {
            raw += sock.readAll();
        }
        if (sock.state() == QAbstractSocket::UnconnectedState && sock.bytesAvailable() == 0) {
            break;
        }
        QTest::qWait(5);
    }
    const qsizetype sep = raw.indexOf("\r\n\r\n");
    if (sep < 0) {
        return {};
    }
    const QList<QByteArray> parts = raw.left(raw.indexOf("\r\n")).split(' ');
    HttpReply reply;
    if (parts.size() >= 2) {
        reply.status = parts[1].toInt();
    }
    reply.rawBody = raw.mid(sep + 4);
    reply.json = QJsonDocument::fromJson(reply.rawBody).object();
    return reply;
}

} // namespace

class PuckTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void backendConfigPersistsAtomically() {
        QTemporaryDir dir;
        const QString cfgPath = dir.filePath("puck/config.json");
        QString firstSecret;
        {
            Backend backend(nullptr, cfgPath, "", false);
            QVERIFY(QFile::exists(cfgPath));
            QVERIFY(backend.secret().size() >= 24);
            firstSecret = backend.secret();
            QVERIFY(backend.addShortcut("deploy", "omarchy launch terminal"));
            backend.setPuckIp("192.168.1.134");
            QVERIFY(!backend.addShortcut("bad name!", "echo hi"));
        }
        {
            Backend reloaded(nullptr, cfgPath, "", false);
            QCOMPARE(reloaded.secret(), firstSecret);
            QCOMPARE(reloaded.puckIp(), QString("192.168.1.134"));
            QVERIFY(reloaded.actionRunner()->shortcuts().contains("deploy"));
            reloaded.rotateSecret();
            QVERIFY(reloaded.secret() != firstSecret);
        }
    }

    void actionRunnerRejectsInjectionAndDispatchesAllowlisted() {
        ActionRunner runner;
        QStringList lastArgv;
        runner.setCommandHook([&](const QStringList &argv, const QByteArray &, bool,
                                  std::function<void(int, QString, QString)> done) {
            lastArgv = argv;
            done(0, "ok", {});
        });
        runner.setShortcuts({{"work", {"omarchy", "launch", "terminal"}}});

        ActionResult badWs;
        runner.dispatch("workspace", "1; rm -rf /", {}, [&](ActionResult r) { badWs = r; });
        QVERIFY(!badWs.ok);
        QVERIFY(lastArgv.isEmpty());

        ActionResult goodWs;
        runner.dispatch("workspace", "next", {}, [&](ActionResult r) { goodWs = r; });
        QVERIFY(goodWs.ok);
        QCOMPARE(lastArgv, QStringList({"hyprctl", "dispatch", "hl.dsp.focus({ workspace = \"r+1\" })"}));

        ActionResult blockedShutdown;
        runner.dispatch("shutdown", "", {}, [&](ActionResult r) { blockedShutdown = r; });
        QVERIFY(!blockedShutdown.ok);

        ActionResult sc;
        runner.dispatch("shortcut", "work", {}, [&](ActionResult r) { sc = r; });
        QVERIFY(sc.ok);
        QCOMPARE(lastArgv, QStringList({"omarchy", "launch", "terminal"}));

        ActionResult br;
        runner.dispatch("bridge", "restart", {}, [&](ActionResult r) { br = r; });
        QVERIFY(br.ok);
        QTRY_COMPARE_WITH_TIMEOUT(lastArgv, QStringList({"systemctl", "--user", "restart", "puck.service"}), 1500);
    }

    void bridgeServerEnforcesAuthAndServesEndpoints() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        Backend backend(&theme, dir.filePath("config.json"), "", false);
        backend.actionRunner()->setCommandHook([](const QStringList &argv, const QByteArray &, bool,
                                                  std::function<void(int, QString, QString)> done) {
            done(0, argv.join(' '), {});
        });
        QVERIFY(backend.startServer("127.0.0.1", 0));
        const quint16 port = static_cast<quint16>(backend.port());
        QVERIFY(port > 0);

        const auto health = sendHttp(port, "GET", "/health");
        QCOMPARE(health.status, 200);
        QVERIFY(health.json.value("ok").toBool());
        QVERIFY(!health.json.value("hostname").toString().isEmpty());

        const auto unauth = sendHttp(port, "POST", "/action", {}, "{\"action\":\"help\"}");
        QCOMPARE(unauth.status, 401);

        const auto wrongKey = sendHttp(port, "GET", "/state", "wrong-key");
        QCOMPARE(wrongKey.status, 401);

        const QByteArray key = backend.secret().toUtf8();
        const auto help = sendHttp(port, "POST", "/action", key, "{\"action\":\"help\"}");
        QCOMPARE(help.status, 200);
        QVERIFY(help.json.value("ok").toBool());
        QCOMPARE(backend.requestCount(), 1);

        const auto v1State = sendHttp(port, "GET", "/v1/state", key);
        QCOMPARE(v1State.status, 200);
        QVERIFY(v1State.json.value("ok").toBool());
        QVERIFY(v1State.json.contains("theme"));

        const auto deck = sendHttp(port, "GET", "/deck", key);
        QCOMPARE(deck.status, 200);
        QVERIFY(!deck.json.value("tiles").toArray().isEmpty());

        // Verify UDP LAN discovery beacon emits valid Puck JSON.
        QUdpSocket listener;
        QVERIFY(listener.bind(QHostAddress::LocalHost, 0));
        backend.bridgeServer()->setBeaconPort(listener.localPort());
        backend.bridgeServer()->sendBeaconNow();
        QTRY_VERIFY_WITH_TIMEOUT(listener.hasPendingDatagrams(), 1500);
        QByteArray dgram;
        dgram.resize(static_cast<qsizetype>(listener.pendingDatagramSize()));
        listener.readDatagram(dgram.data(), dgram.size());
        const QJsonObject bObj = QJsonDocument::fromJson(dgram).object();
        QCOMPARE(bObj.value("service").toString(), QString("puck"));
        QCOMPARE(bObj.value("port").toInt(), static_cast<int>(port));
        QVERIFY(!bObj.value("hostname").toString().isEmpty());
    }

    void backendDetectsExistingPuckBridgeAndHotReloadsConfig() {
        QTemporaryDir dir;
        const QString cfgPath = dir.filePath("config.json");
        Backend daemon(nullptr, cfgPath, "", false, {dir.path()});
        QVERIFY(daemon.startServer("127.0.0.1", 0));
        const int port = daemon.port();

        Backend gui(nullptr, cfgPath, "", false, {dir.path()});
        QVERIFY(!gui.startServer("127.0.0.1", port));
        QTRY_VERIFY_WITH_TIMEOUT(gui.running(), 2000);
        QVERIFY(gui.backgroundRunning());
        QVERIFY(gui.statusError().isEmpty());

        // Rotating secret and renaming machine in GUI hot-reloads in the background daemon.
        const QString oldSecret = daemon.secret();
        gui.rotateSecret();
        gui.setMachineName("Studio");
        QVERIFY(gui.secret() != oldSecret);
        QTRY_COMPARE_WITH_TIMEOUT(daemon.secret(), gui.secret(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(daemon.machineName(), QString("Studio"), 2000);
        const auto health = sendHttp(static_cast<quint16>(port), "GET", "/health");
        QCOMPARE(health.json.value("hostname").toString(), QString("Studio"));
    }

    void backendFollowsHyprlandEventsAndMorphsDeck() {
        QTemporaryDir dir;
        QLocalServer events;
        QVERIFY(events.listen(dir.filePath("hypr.sock")));

        Backend backend(nullptr, dir.filePath("config.json"), events.fullServerName(), false);
        QVERIFY(backend.startServer("127.0.0.1", 0));
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hypr = events.nextPendingConnection();

        hypr->write("workspace>>3\nactivewindow>>google-chrome,Google Meet - Standup\n");
        hypr->flush();
        QTRY_COMPARE(backend.activeWorkspace(), QString("3"));
        QTRY_COMPARE(backend.activeWindowClass(), QString("google-chrome"));

        const auto deck = sendHttp(static_cast<quint16>(backend.port()), "GET", "/deck", backend.secret().toUtf8());
        QCOMPARE(deck.status, 200);
        QCOMPARE(deck.json.value("context").toString(), QString("meet|zoom|discord|teams|huddle"));
    }

    void appCatalogDiscoversMatchesAndWatchesChanges() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("user"));
        QVERIFY(QDir(dir.path()).mkpath("system"));

        QVERIFY(write(dir.filePath("system/com.obsproject.Studio.desktop"),
                      "[Desktop Entry]\nType=Application\nName=OBS Studio\nGenericName=Streaming\n"
                      "Keywords=video;record;stream;\nStartupWMClass=com.obsproject.Studio\nExec=obs\n"));
        QVERIFY(write(dir.filePath("system/omacalc.desktop"),
                      "[Desktop Entry]\nType=Application\nName=OmaCalc\nGenericName=Calculator\n"
                      "Keywords=math;calc;\nExec=omacalc\n"));
        QVERIFY(write(dir.filePath("system/internal-helper.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Helper\nNoDisplay=true\nExec=helper\n"));
        QVERIFY(write(dir.filePath("system/masked.desktop"),
                      "[Desktop Entry]\nType=Application\nName=MaskedApp\nExec=masked\n"));
        QVERIFY(write(dir.filePath("user/masked.desktop"),
                      "[Desktop Entry]\nType=Application\nName=MaskedApp\nHidden=true\nExec=masked\n"));

        AppCatalog catalog({dir.filePath("user"), dir.filePath("system")});
        QCOMPARE(catalog.apps().size(), 2);

        const auto obs = catalog.findBestMatch("obs");
        QVERIFY(obs.has_value());
        QCOMPARE(obs->id, QString("com.obsproject.Studio.desktop"));

        const auto calc = catalog.findBestMatch("calculator");
        QVERIFY(calc.has_value());
        QCOMPARE(calc->id, QString("omacalc.desktop"));

        QVERIFY(!catalog.findBestMatch("Helper").has_value());
        QVERIFY(!catalog.findBestMatch("MaskedApp").has_value());

        // Dropping a new .desktop file triggers live QFileSystemWatcher refresh.
        QVERIFY(write(dir.filePath("user/obsidian.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Obsidian\nStartupWMClass=obsidian\nExec=obsidian\n"));
        QTRY_VERIFY_WITH_TIMEOUT(catalog.findBestMatch("obsidian").has_value(), 2000);
    }

    void launchFocusesExistingOrLaunchesAndServesAppsEndpoint() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("apps"));
        QVERIFY(write(dir.filePath("apps/obsidian.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Obsidian\nStartupWMClass=obsidian\nExec=obsidian\n"));
        QVERIFY(write(dir.filePath("apps/omacalc.desktop"),
                      "[Desktop Entry]\nType=Application\nName=OmaCalc\nGenericName=Calculator\nExec=omacalc\n"));
        QVERIFY(write(dir.filePath("apps/chromium.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Chromium\nStartupWMClass=chromium\nExec=chromium\n"));
        QVERIFY(write(dir.filePath("apps/herdr-app.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Herdr\nStartupWMClass=herdr-app\nExec=herdr-app\n"));

        Backend backend(nullptr, dir.filePath("config.json"), "", false, {dir.filePath("apps")});
        QStringList lastCmd;
        QList<QStringList> allCmds;
        backend.actionRunner()->setCommandHook([&](const QStringList &argv, const QByteArray &, bool,
                                                   std::function<void(int, QString, QString)> done) {
            lastCmd = argv;
            allCmds.append(argv);
            if (argv == QStringList({"hyprctl", "-j", "clients"})) {
                done(0,
                     "[{\"address\":\"0xabc123\",\"class\":\"obsidian\",\"title\":\"Vault\",\"mapped\":true,\"workspace\":{\"id\":1}},"
                     "{\"address\":\"0xdead01\",\"class\":\"foot\",\"title\":\"herdr-gui terminal\",\"mapped\":true,\"workspace\":{\"id\":1}}]",
                     {});
                return;
            }
            done(0, "ok", {});
        });
        QVERIFY(backend.startServer("127.0.0.1", 0));
        const quint16 port = static_cast<quint16>(backend.port());
        const QByteArray key = backend.secret().toUtf8();

        // Already open -> focus existing Hyprland window.
        const auto focusRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"obsidian\"}");
        QCOMPARE(focusRes.status, 200);
        QVERIFY(focusRes.json.value("message").toString().contains("Focused Obsidian"));
        QCOMPARE(lastCmd, QStringList({"hyprctl", "dispatch", "hl.dsp.focus({ window = \"address:0xabc123\" })"}));

        // Explicit 'new' -> launch fresh via gtk-launch.
        const auto newRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"new obsidian\"}");
        QCOMPARE(newRes.status, 200);
        QCOMPARE(lastCmd, QStringList({"gtk-launch", "obsidian.desktop"}));

        // Not open -> fuzzy match GenericName 'calculator' and launch.
        const auto calcRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"calculator\"}");
        QCOMPARE(calcRes.status, 200);
        QCOMPARE(lastCmd, QStringList({"gtk-launch", "omacalc.desktop"}));

        // GET /apps?q=calc and POST /action {"action":"apps","arg":"obs"} discover dynamically.
        const auto getApps = sendHttp(port, "GET", "/apps?q=calc", key);
        QCOMPARE(getApps.status, 200);
        QCOMPARE(getApps.json.value("count").toInt(), 1);
        QCOMPARE(getApps.json.value("apps").toArray().first().toObject().value("name").toString(), QString("OmaCalc"));

        const auto actApps = sendHttp(port, "POST", "/action", key, "{\"action\":\"apps\",\"arg\":\"obs\"}");
        QCOMPARE(actApps.status, 200);
        QCOMPARE(actApps.json.value("data").toArray().first().toObject().value("name").toString(), QString("Obsidian"));

        // Browser alias ("google-chrome" -> Chromium) and voice typo ("herder" -> Herdr).
        // Also verifies that an unrelated terminal titled "herdr-gui terminal" does NOT hijack launching Herdr.
        const auto chromeRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"google-chrome\"}");
        QCOMPARE(chromeRes.status, 200);
        QCOMPARE(lastCmd, QStringList({"gtk-launch", "chromium.desktop"}));

        const auto herderRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"herder\"}");
        QCOMPARE(herderRes.status, 200);
        QCOMPARE(lastCmd, QStringList({"gtk-launch", "herdr-app.desktop"}));

        // Unknown app MUST fail with 404 (never silently pretend to launch via detached gtk-launch).
        const auto unknownRes = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"definitelynotanapp\"}");
        QCOMPARE(unknownRes.status, 404);
        QCOMPARE(unknownRes.json.value("ok").toBool(), false);

        // Launch existing app on workspace 2 -> moves THAT exact window to workspace 2.
        const auto moveLaunch = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"obsidian on workspace 2\"}");
        QCOMPARE(moveLaunch.status, 200);
        QCOMPARE(lastCmd, QStringList({"hyprctl", "dispatch",
                                       "hl.dsp.window.move({ workspace = \"2\", follow = true, window = \"address:0xabc123\" })"}));

        // Launch new app on workspace 2 -> switches to workspace 2 then launches app.
        allCmds.clear();
        const auto wsNewLaunch = sendHttp(port, "POST", "/action", key, "{\"action\":\"launch\",\"arg\":\"new omacalc on workspace 2\"}");
        QCOMPARE(wsNewLaunch.status, 200);
        QVERIFY(allCmds.size() >= 2);
        QCOMPARE(allCmds[allCmds.size() - 2], QStringList({"hyprctl", "dispatch", "hl.dsp.focus({ workspace = \"2\" })"}));
        QCOMPARE(allCmds.last(), QStringList({"gtk-launch", "omacalc.desktop"}));

        // window move <app> to workspace 2 -> targets that specific window address.
        const auto moveWin = sendHttp(port, "POST", "/action", key, "{\"action\":\"window\",\"arg\":\"move obsidian to workspace 2\"}");
        QCOMPARE(moveWin.status, 200);
        QCOMPARE(lastCmd, QStringList({"hyprctl", "dispatch",
                                       "hl.dsp.window.move({ workspace = \"2\", follow = true, window = \"address:0xabc123\" })"}));
    }

    void appIconsServeRgb565A8OverBridge() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("apps/icons"));

        // 1. Create a real SVG icon and a real PNG icon.
        const QString svgPath = dir.filePath("apps/icons/svgapp.svg");
        QVERIFY(write(svgPath,
                      "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64' viewBox='0 0 64 64'>"
                      "<circle cx='32' cy='32' r='28' fill='#1ae68c'/>"
                      "</svg>"));
        QImage pngImg(32, 32, QImage::Format_RGBA8888);
        pngImg.fill(QColor(0x38, 0x82, 0xF6, 0xFF));
        const QString pngPath = dir.filePath("apps/icons/pngapp.png");
        QVERIFY(pngImg.save(pngPath, "PNG"));

        QVERIFY(write(dir.filePath("apps/svgapp.desktop"),
                      "[Desktop Entry]\nType=Application\nName=SvgApp\nIcon=" + svgPath.toUtf8() + "\nExec=svgapp\n"));
        QVERIFY(write(dir.filePath("apps/pngapp.desktop"),
                      "[Desktop Entry]\nType=Application\nName=PngApp\nIcon=pngapp\nExec=pngapp\n"));
        QVERIFY(write(dir.filePath("apps/noicon.desktop"),
                      "[Desktop Entry]\nType=Application\nName=NoIconApp\nIcon=definitely-missing-xyz-999\nExec=noicon\n"));

        Backend backend(nullptr, dir.filePath("config.json"), "", false, {dir.filePath("apps")});
        QVERIFY(backend.startServer("127.0.0.1", 0));
        const quint16 port = static_cast<quint16>(backend.port());
        const QByteArray key = backend.secret().toUtf8();

        const auto appsRes = sendHttp(port, "GET", "/apps", key);
        QCOMPARE(appsRes.status, 200);
        const QJsonArray arr = appsRes.json.value("apps").toArray();
        QCOMPARE(arr.size(), 3);

        // Unauthorized request rejected.
        QCOMPARE(sendHttp(port, "GET", "/apps/icon?id=svgapp.desktop&size=48", "wrong").status, 401);

        // SVG icon rendered to exact 48x48 RGB565A8 (48*48*3 = 6912 bytes) with opaque center pixel.
        const auto svgRes = sendHttp(port, "GET", "/apps/icon?id=svgapp.desktop&size=48", key);
        QCOMPARE(svgRes.status, 200);
        QCOMPARE(svgRes.rawBody.size(), 48 * 48 * 3);
        const int centerIdx = 24 * 48 + 24;
        const quint8 centerAlpha = static_cast<quint8>(svgRes.rawBody[48 * 48 * 2 + centerIdx]);
        QCOMPARE(centerAlpha, static_cast<quint8>(255));
        const quint8 cornerAlpha = static_cast<quint8>(svgRes.rawBody[48 * 48 * 2 + 0]);
        QCOMPARE(cornerAlpha, static_cast<quint8>(0));

        // PNG icon resolved from adjacent icons/ folder and rendered to 56x56 RGB565A8.
        const auto pngRes = sendHttp(port, "GET", "/apps/icon?id=pngapp.desktop&size=56", key);
        QCOMPARE(pngRes.status, 200);
        QCOMPARE(pngRes.rawBody.size(), 56 * 56 * 3);
        const quint8 pngCenterAlpha = static_cast<quint8>(pngRes.rawBody[56 * 56 * 2 + 28 * 56 + 28]);
        QCOMPARE(pngCenterAlpha, static_cast<quint8>(255));

        // Missing icon returns 404.
        const auto missingRes = sendHttp(port, "GET", "/apps/icon?id=noicon.desktop&size=48", key);
        QCOMPARE(missingRes.status, 404);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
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
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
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
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined()) {
                problems << "missing from en.json: " + it.key();
            } else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                      || value.toObject().value("other").toString() != it.key())) {
                problems << "counted, so needs its one and other forms: " + it.key();
            } else if (!it.value() && value.toString() != it.key()) {
                problems << "should be itself: " + it.key();
            }
        }
        for (const QString &key : english.keys()) {
            if (!used.contains(key)) {
                problems << "in en.json but no source translates it: " + key;
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty()) {
                problems << code + ": not a JSON object, or empty";
            }
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n) {
                categories << Translator::pluralCategory(code, n);
            }
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty()) {
                        problems << where + "needs a translation";
                    } else if (placeholders(it.value().toString()) != placeholders(it.key())) {
                        problems << where + "has other placeholders than the English";
                    }
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories) {
                        if (forms.value(category).toString().isEmpty()) {
                            problems << where + "needs its " + category + " form";
                        }
                    }
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other") {
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        }
                        if (has != needed) {
                            problems << where + form.key() + " has other placeholders than the English";
                        }
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(&theme, dir.filePath("config.json"), "", false);
        QVERIFY(backend.startServer("127.0.0.1", 0));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) {
                warnings << error.toString();
            }
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Ctrl+Shift+S stops and restarts the bridge cleanly (bare Space does not accidentally stop it).
        QVERIFY(backend.running());
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(backend.running());
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!backend.running());
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(backend.running());

        // Switching to Shortcuts pane with '2', opening New Shortcut with 'N', verifying hotkey builder & typing.
        QTest::keyClick(window, '2');
        QCOMPARE(window->property("mode").toInt(), 1);
        auto *scDialog = window->findChild<QObject *>("shortcutDialog");
        auto *scNameField = window->findChild<QObject *>("scNameField");
        auto *scKeyField = window->findChild<QObject *>("scKeyField");
        auto *scPreview = window->findChild<QObject *>("scPreviewLabel");
        QVERIFY(scDialog && scNameField && scKeyField && scPreview);
        QTest::keyClick(window, 'n');
        QTRY_VERIFY(scDialog->property("opened").toBool());
        QVERIFY2(scDialog->property("width").toDouble() >= 400.0,
                 qPrintable(QString("Dialog width too small: %1").arg(scDialog->property("width").toDouble())));
        QVERIFY2(scDialog->property("height").toDouble() >= 260.0,
                 qPrintable(QString("Dialog height too small: %1").arg(scDialog->property("height").toDouble())));
        QTRY_VERIFY(scNameField->property("activeFocus").toBool());
        for (const char ch : QByteArray("new_tab")) {
            QTest::keyClick(window, ch);
        }
        QCOMPARE(scNameField->property("text").toString(), QString("new_tab"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(scKeyField->property("activeFocus").toBool());
        QTest::keyClick(window, 't');
        QCOMPARE(scKeyField->property("text").toString(), QString("t"));
        QCOMPARE(scPreview->property("text").toString(), QString("Ctrl + T"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!scDialog->property("visible").toBool());
        QVERIFY(backend.actionRunner()->shortcuts().contains("new_tab"));
        QCOMPARE(backend.actionRunner()->shortcuts().value("new_tab"),
                 QStringList({"wtype", "-M", "ctrl", "-k", "t", "-m", "ctrl"}));
        QVERIFY(!backend.presetsForApp("browser").isEmpty());
        QVERIFY(backend.addHotkeyShortcut("chrome_tab", "Ctrl+Shift+T", "chromium"));
        QCOMPARE(backend.actionRunner()->shortcuts().value("chrome_tab"),
                 QStringList({"@app", "chromium", "wtype", "-M", "ctrl", "-M", "shift", "-k", "t", "-m", "shift", "-m", "ctrl"}));
        QCOMPARE(ActionRunner::formatShortcutDisplay(backend.actionRunner()->shortcuts().value("chrome_tab")),
                 QString("chromium · Ctrl + Shift + T"));
        QVERIFY(backend.shortcutApps().contains("Chromium"));
        const QVariantList chromeGroups = backend.shortcutGroups("Chromium");
        QCOMPARE(chromeGroups.size(), 1);
        QCOMPARE(chromeGroups.first().toMap().value("app").toString(), QString("Chromium"));
        QCOMPARE(chromeGroups.first().toMap().value("count").toInt(), 1);

        // '?' opens and Escape closes the shortcuts overlay.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void skillCatalogParsesAndRunsAllowlistedCommandsSafely() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString skillPath = dir.filePath("SKILL.md");
        QFile f(skillPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "---\n"
            "name: program-guide\n"
            "description: >\n"
            "  Control Uber TV channels and recordings.\n"
            "---\n\n"
            "# Uber TV\n\n"
            "| Command | What it does |\n"
            "|---|---|\n"
            "| `omarchy-shell om-pg open` | opens the guide |\n"
            "| `omarchy-shell om-pg watch <number>` | watch a channel |\n"
            "| `omarchy-shell om-pg close` | closes the guide |\n"
            "| `rm -rf /tmp/evil` | forbidden shell tool |\n");
        f.close();

        const QString cfgPath = dir.filePath("config.json");
        Backend backend(nullptr, cfgPath, "", false, {});
        QVERIFY(backend.attachSkill(skillPath));
        QCOMPARE(backend.attachedSkills().size(), 1);
        const QVariantMap sk = backend.attachedSkills().first().toMap();
        QCOMPARE(sk.value("name").toString(), QString("program-guide"));
        QCOMPARE(sk.value("app").toString(), QString("Uber TV"));
        QCOMPARE(sk.value("prefixes").toString(), QString("omarchy-shell om-pg"));
        QCOMPARE(sk.value("commandCount").toInt(), 3);

        QStringList lastCmd;
        backend.actionRunner()->setCommandHook(
            [&](const QStringList &argv, const QByteArray &, bool, std::function<void(int, QString, QString)> cb) {
                lastCmd = argv;
                cb(0, R"({"ok":true,"channel":101})", {});
            });

        ActionResult listRes;
        backend.actionRunner()->dispatch("skill", "list", DesktopContext{}, [&](ActionResult r) { listRes = r; });
        QVERIFY(listRes.ok);
        QCOMPARE(listRes.data.toArray().size(), 1);

        ActionResult readRes;
        backend.actionRunner()->dispatch("skill", "read program-guide watch", DesktopContext{},
                                         [&](ActionResult r) { readRes = r; });
        QVERIFY(readRes.ok);
        QCOMPARE(readRes.data.toObject().value("commands").toArray().size(), 1);

        ActionResult runRes;
        backend.actionRunner()->dispatch("skill", "run program-guide omarchy-shell om-pg watch 101", DesktopContext{},
                                         [&](ActionResult r) { runRes = r; });
        QVERIFY(runRes.ok);
        QCOMPARE(lastCmd, QStringList({"omarchy-shell", "om-pg", "watch", "101"}));
        QCOMPARE(runRes.data.toObject().value("channel").toInt(), 101);

        // Disallowed command must be rejected with 403 and never run.
        lastCmd.clear();
        ActionResult badRes;
        backend.actionRunner()->dispatch("skill", "run program-guide rm -rf /", DesktopContext{},
                                         [&](ActionResult r) { badRes = r; });
        QVERIFY(!badRes.ok);
        QCOMPARE(badRes.httpStatus, 403);
        QVERIFY(lastCmd.isEmpty());

        // Persists across reload AND appears in appProfiles even with 0 manual shortcuts.
        Backend reloaded(nullptr, cfgPath, "", false, {});
        QCOMPARE(reloaded.attachedSkills().size(), 1);
        bool sawUberTvProfile = false;
        for (const QVariant &v : reloaded.appProfiles()) {
            const QVariantMap pm = v.toMap();
            if (pm.value("app").toString() == "Uber TV") {
                sawUberTvProfile = true;
                QVERIFY(pm.value("skillAttached").toBool());
                QCOMPARE(pm.value("skillCommands").toInt(), 3);
                QCOMPARE(pm.value("shortcutCount").toInt(), 0);
            }
        }
        QVERIFY(sawUberTvProfile);

        // Editing & renaming a shortcut works cleanly and sanitizes spaces.
        QCOMPARE(reloaded.saveShortcut("", "Watch ESPN", false, "", "omarchy-shell om-pg watch 101", ""), QString());
        QVERIFY(reloaded.actionRunner()->shortcuts().contains("watch_espn"));
        QCOMPARE(reloaded.saveShortcut("watch_espn", "espn_tv", false, "", "omarchy-shell om-pg watch 202", ""), QString());
        QVERIFY(!reloaded.actionRunner()->shortcuts().contains("watch_espn"));
        QVERIFY(reloaded.actionRunner()->shortcuts().contains("espn_tv"));

        // Editing a skill updates its app label and validates safe prefixes.
        QCOMPARE(reloaded.updateSkill("program-guide", skillPath, "Uber TV Live", "omarchy-shell om-pg"), QString());
        QVERIFY(!reloaded.updateSkill("program-guide", skillPath, "Uber TV Live", "rm -rf").isEmpty());

        // Fenced shell code blocks (e.g. herdr-app --skill) also extract commands and prefixes cleanly.
        const QString herdrSkill = dir.filePath("herdr-app-SKILL.md");
        QVERIFY(write(herdrSkill,
                      "---\nname: herdr-app\ndescription: Drive the Herdr window.\n---\n\n"
                      "# Herdr\n\n## Inspect\n```sh\n"
                      "herdr-app ls          # list spaces and tabs\n"
                      "herdr-app status      # current focus\n"
                      "herdr-app do space.new --name api --folder /tmp/api\n"
                      "herdr-app do tab.new --name fix --argv '[\"claude\"]'\n"
                      "herdr-app do agent.focus --terminal t7\n"
                      "```\n"));
        const auto parsedHerdr = SkillCatalog::parseFile(herdrSkill);
        QVERIFY(parsedHerdr.has_value());
        QCOMPARE(parsedHerdr->name, QString("herdr-app"));
        QCOMPARE(parsedHerdr->prefixes, QStringList({"herdr-app"}));
        QCOMPARE(parsedHerdr->commands.size(), 5);
        QVERIFY(parsedHerdr->isCommandAllowed({"herdr-app", "ls"}));
        QVERIFY(parsedHerdr->isCommandAllowed({"herdr-app", "do", "agent.focus", "--terminal", "t7"}));
        QVERIFY(!parsedHerdr->isCommandAllowed({"rm", "-rf", "/"}));
    }
};

QTEST_MAIN(PuckTests)
#include "puck_tests.moc"
