#include "actions.h"
#include "appcatalog.h"

#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace {

ActionResult makeOk(const QString &action, const QString &message, const QJsonValue &data = QJsonValue()) {
    return ActionResult{true, action, message, data, 200};
}

ActionResult makeErr(const QString &action, const QString &error, int status = 400) {
    return ActionResult{false, action, error, QJsonValue(), status};
}

bool isSafeToken(const QString &value) {
    static const QRegularExpression re("^[A-Za-z0-9._:@/+ -]{1,96}$");
    return re.match(value).hasMatch();
}

bool isSafeUrl(const QString &value) {
    static const QRegularExpression re("^https?://[^\\s\"'<>]{3,512}$", QRegularExpression::CaseInsensitiveOption);
    return re.match(value).hasMatch();
}

QJsonObject parseWpctlVolume(const QString &output) {
    QJsonObject obj;
    static const QRegularExpression re("Volume:\\s*([0-9]+(?:\\.[0-9]+)?)");
    const auto match = re.match(output);
    if (match.hasMatch()) {
        obj["percent"] = qRound(match.captured(1).toDouble() * 100.0);
    }
    obj["muted"] = output.contains("[MUTED]");
    return obj;
}

} // namespace

ActionRunner::ActionRunner(QObject *parent) : QObject(parent) {}

QStringList ActionRunner::supportedActions() {
    return {
        "workspace", "window", "apps", "launch", "media", "volume", "mic",
        "lock", "wake", "notify", "reminder", "theme", "toggle",
        "screenshot", "record", "clipboard", "dictate", "hotkey", "shortcut",
        "skill", "bridge", "state", "help",
    };
}

QStringList ActionRunner::buildHotkeyCommand(const QString &combo, QString *displayOut) {
    const QString trimmed = combo.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const QStringList rawParts = trimmed.split('+', Qt::SkipEmptyParts);
    if (rawParts.isEmpty()) {
        return {};
    }

    QStringList mods;
    QStringList modLabels;
    QString xkbKey;
    QString keyLabel;

    auto addMod = [&](const QString &wtypeMod, const QString &label) {
        if (!mods.contains(wtypeMod)) {
            mods.append(wtypeMod);
            modLabels.append(label);
        }
    };

    for (const QString &raw : rawParts) {
        const QString tok = raw.trimmed();
        const QString low = tok.toLower();
        if (low == "ctrl" || low == "control") {
            addMod("ctrl", "Ctrl");
            continue;
        }
        if (low == "super" || low == "meta" || low == "win" || low == "logo" || low == "cmd") {
            addMod("logo", "Super");
            continue;
        }
        if (low == "alt") {
            addMod("alt", "Alt");
            continue;
        }
        if (low == "shift") {
            addMod("shift", "Shift");
            continue;
        }

        if (!xkbKey.isEmpty()) {
            return {};
        }

        static const QMap<QString, QPair<QString, QString>> specialKeys = {
            {"enter", {"Return", "Enter"}},       {"return", {"Return", "Enter"}},
            {"esc", {"Escape", "Esc"}},           {"escape", {"Escape", "Esc"}},
            {"tab", {"Tab", "Tab"}},              {"space", {"space", "Space"}},
            {"backspace", {"BackSpace", "Backspace"}}, {"bksp", {"BackSpace", "Backspace"}},
            {"del", {"Delete", "Delete"}},        {"delete", {"Delete", "Delete"}},
            {"up", {"Up", "Up"}},                 {"down", {"Down", "Down"}},
            {"left", {"Left", "Left"}},           {"right", {"Right", "Right"}},
            {"home", {"Home", "Home"}},           {"end", {"End", "End"}},
            {"pageup", {"Page_Up", "PgUp"}},      {"page_up", {"Page_Up", "PgUp"}}, {"pgup", {"Page_Up", "PgUp"}},
            {"pagedown", {"Page_Down", "PgDn"}},  {"page_down", {"Page_Down", "PgDn"}}, {"pgdn", {"Page_Down", "PgDn"}},
            {"-", {"minus", "-"}},                {"minus", {"minus", "-"}},
            {"=", {"equal", "="}},                {"equal", {"equal", "="}},
            {"[", {"bracketleft", "["}},          {"]", {"bracketright", "]"}},
            {";", {"semicolon", ";"}},            {"'", {"apostrophe", "'"}},
            {",", {"comma", ","}},                {".", {"period", "."}},
            {"/", {"slash", "/"}},                {"\\", {"backslash", "\\"}},
            {"`", {"grave", "`"}},
        };

        if (specialKeys.contains(low)) {
            xkbKey = specialKeys.value(low).first;
            keyLabel = specialKeys.value(low).second;
        } else if (low.startsWith('f') && low.size() >= 2 && low.size() <= 3) {
            bool okNum = false;
            const int fnum = low.mid(1).toInt(&okNum);
            if (!okNum || fnum < 1 || fnum > 12) {
                return {};
            }
            xkbKey = QString("F%1").arg(fnum);
            keyLabel = xkbKey;
        } else if (tok.size() == 1 && tok[0].isLetterOrNumber() && tok[0].unicode() < 128) {
            xkbKey = low;
            keyLabel = tok.toUpper();
        } else {
            return {};
        }
    }

    if (xkbKey.isEmpty()) {
        return {};
    }

    QStringList argv{"wtype"};
    for (const QString &m : mods) {
        argv << "-M" << m;
    }
    argv << "-k" << xkbKey;
    for (qsizetype i = mods.size() - 1; i >= 0; --i) {
        argv << "-m" << mods[i];
    }

    if (displayOut) {
        QStringList labels = modLabels;
        labels.append(keyLabel);
        *displayOut = labels.join(" + ");
    }
    return argv;
}

QString ActionRunner::formatShortcutDisplay(const QStringList &argv) {
    QString prefix;
    QStringList rest = argv;
    if (rest.size() >= 3 && rest[0] == "@app") {
        prefix = rest[1] + " · ";
        rest = rest.mid(2);
    }
    if (rest.size() >= 3 && rest[0] == "wtype") {
        QStringList labels;
        QString key;
        for (qsizetype i = 1; i + 1 < rest.size(); ++i) {
            if (rest[i] == "-M") {
                const QString m = rest[++i].toLower();
                if (m == "ctrl") labels << "Ctrl";
                else if (m == "logo" || m == "win") labels << "Super";
                else if (m == "alt") labels << "Alt";
                else if (m == "shift") labels << "Shift";
                else labels << m;
            } else if (rest[i] == "-k") {
                const QString k = rest[++i];
                if (k == "Return") key = "Enter";
                else if (k == "Escape") key = "Esc";
                else if (k == "space") key = "Space";
                else if (k == "BackSpace") key = "Backspace";
                else if (k == "Page_Up") key = "PgUp";
                else if (k == "Page_Down") key = "PgDn";
                else if (k == "grave") key = "`";
                else if (k == "equal") key = "=";
                else if (k == "minus") key = "-";
                else if (k.size() == 1) key = k.toUpper();
                else key = k;
            }
        }
        if (!key.isEmpty()) {
            labels << key;
            return prefix + labels.join(" + ");
        }
    }
    return prefix + rest.join(' ');
}

QList<DeckTile> ActionRunner::defaultDeckTiles() {
    return {
        {"Play/Pause", "media", "toggle", "play", ""},
        {"Mic Mute", "mic", "toggle", "mic", ""},
        {"Next WS", "workspace", "next", "grid", ""},
        {"Nightlight", "toggle", "nightlight", "moon", ""},
        {"DND", "toggle", "dnd", "bell-off", ""},
        {"Lock PC", "lock", "", "lock", ""},
    };
}

QMap<QString, QList<DeckTile>> ActionRunner::defaultDeckContexts() {
    QMap<QString, QList<DeckTile>> ctx;
    ctx["meet|zoom|discord|teams|huddle"] = {
        {"Mic Mute", "mic", "toggle", "mic", "#ef4444"},
        {"Vol -", "volume", "down", "vol-down", ""},
        {"Vol +", "volume", "up", "vol-up", ""},
        {"DND", "toggle", "dnd", "bell-off", ""},
    };
    ctx["spotify|youtube|vlc|mpv|omaview"] = {
        {"Prev", "media", "previous", "prev", ""},
        {"Play/Pause", "media", "toggle", "play", ""},
        {"Next", "media", "next", "next", ""},
        {"Vol -", "volume", "down", "vol-down", ""},
        {"Vol +", "volume", "up", "vol-up", ""},
        {"Mute", "volume", "mute-toggle", "vol-x", ""},
    };
    return ctx;
}

QJsonObject ActionRunner::buildDeckJson(const DesktopContext &ctx, const QList<DeckTile> &fallback,
                                        const QMap<QString, QList<DeckTile>> &contexts) {
    const QString haystack = (ctx.windowClass + " " + ctx.windowTitle).toLower();
    QString matched = "default";
    QList<DeckTile> chosen = fallback;
    for (auto it = contexts.constBegin(); it != contexts.constEnd(); ++it) {
        const QStringList tokens = it.key().split('|', Qt::SkipEmptyParts);
        for (const QString &tok : tokens) {
            if (haystack.contains(tok.trimmed().toLower())) {
                matched = it.key();
                chosen = it.value();
                break;
            }
        }
        if (matched != "default") {
            break;
        }
    }

    QJsonArray tiles;
    for (const auto &t : chosen) {
        tiles.append(t.toJson());
    }

    QJsonObject winObj;
    winObj["class"] = ctx.windowClass;
    winObj["title"] = ctx.windowTitle;
    winObj["workspace"] = ctx.workspace;

    QJsonObject themeObj;
    themeObj["name"] = ctx.themeName;
    themeObj["colors"] = ctx.themeColors;

    QJsonObject root;
    root["ok"] = true;
    root["context"] = matched;
    root["window"] = winObj;
    root["theme"] = themeObj;
    root["tiles"] = tiles;
    return root;
}

void ActionRunner::runCommand(const QStringList &argv, const QByteArray &stdinData, bool detached, int timeoutMs,
                              std::function<void(int, QString, QString)> done) {
    if (argv.isEmpty()) {
        done(1, {}, "Empty command");
        return;
    }
    if (m_commandHook) {
        m_commandHook(argv, stdinData, detached, std::move(done));
        return;
    }
    if (detached) {
        const bool ok = QProcess::startDetached(argv.first(), argv.mid(1));
        done(ok ? 0 : 127, {}, ok ? QString() : QString("Failed to start %1").arg(argv.first()));
        return;
    }

    auto *proc = new QProcess(this);
    auto *timer = new QTimer(proc);
    timer->setSingleShot(true);
    auto completed = std::make_shared<bool>(false);

    auto invoke = [proc, timer, completed, done = std::move(done)](int code, const QString &out,
                                                                  const QString &err) mutable {
        if (*completed) {
            return;
        }
        *completed = true;
        timer->stop();
        done(code, out, err);
        proc->deleteLater();
    };

    connect(timer, &QTimer::timeout, proc, [proc, invoke]() mutable {
        proc->kill();
        invoke(124, {}, "Command timed out");
    });

    connect(proc, &QProcess::errorOccurred, proc, [proc, invoke](QProcess::ProcessError error) mutable {
        if (error == QProcess::FailedToStart) {
            invoke(127, {}, QString("Command not found: %1").arg(proc->program()));
        }
    });

    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), proc,
            [proc, invoke](int exitCode, QProcess::ExitStatus) mutable {
                const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                invoke(exitCode, out, err);
            });

    proc->start(argv.first(), argv.mid(1));
    if (!stdinData.isEmpty()) {
        proc->write(stdinData);
        proc->closeWriteChannel();
    }
    timer->start(timeoutMs);
}

void ActionRunner::finish(const ActionResult &result, Callback done) {
    if (m_notifyOnAction && result.action != "notify" && result.action != "state" && result.action != "help") {
        if (!QStandardPaths::findExecutable("notify-send").isEmpty()) {
            QProcess::startDetached("notify-send", {"-a", "Puck OS", "-t", "2200", "Puck OS", result.message.left(120)});
        }
    }
    done(result);
}

void ActionRunner::dispatch(const QString &action, const QString &arg, const DesktopContext &ctx, Callback done) {
    const QString act = action.trimmed().toLower();
    const QString cleanArg = arg.trimmed();

    if (act == "workspace" || act == "ws") {
        handleWorkspace(cleanArg, std::move(done));
    } else if (act == "window" || act == "win") {
        handleWindow(cleanArg, std::move(done));
    } else if (act == "apps" || act == "list_apps") {
        handleApps(cleanArg, std::move(done));
    } else if (act == "launch" || act == "open" || act == "app") {
        handleLaunch(cleanArg, std::move(done));
    } else if (act == "media" || act == "music" || act == "player") {
        handleMedia(cleanArg, std::move(done));
    } else if (act == "volume" || act == "audio" || act == "vol") {
        handleVolume(cleanArg, std::move(done));
    } else if (act == "mic" || act == "microphone") {
        handleMic(cleanArg, std::move(done));
    } else if (act == "lock" || act == "wake" || act == "reboot" || act == "shutdown" || act == "logout") {
        handlePower(act, std::move(done));
    } else if (act == "notify") {
        const QString msg = cleanArg.isEmpty() ? QString("Ping from Puck OS") : cleanArg.left(240);
        runCommand({"notify-send", "-a", "Puck OS", "Puck OS", msg}, {}, false, 3000,
                   [this, msg, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("notify", "Sent notification: " + msg)
                                      : makeErr("notify", err.isEmpty() ? "notify-send failed" : err),
                              std::move(done));
                   });
    } else if (act == "reminder" || act == "remind") {
        handleReminder(cleanArg, std::move(done));
    } else if (act == "theme" || act == "wallpaper") {
        handleTheme(cleanArg, ctx, std::move(done));
    } else if (act == "toggle") {
        handleToggle(cleanArg, std::move(done));
    } else if (act == "screenshot") {
        handleScreenshot(cleanArg, std::move(done));
    } else if (act == "record" || act == "screenrecord" || act == "recording") {
        handleRecord(cleanArg, std::move(done));
    } else if (act == "clipboard" || act == "clip") {
        handleClipboard(cleanArg, std::move(done));
    } else if (act == "dictate" || act == "type") {
        handleDictate(cleanArg, std::move(done));
    } else if (act == "hotkey" || act == "keys" || act == "key") {
        handleHotkey(cleanArg, std::move(done));
    } else if (act == "shortcut" || act == "command" || act == "macro") {
        handleShortcut(cleanArg, std::move(done));
    } else if (act == "skill" || act == "skills") {
        handleSkill(cleanArg, std::move(done));
    } else if (act == "bridge" || act == "daemon" || act == "service") {
        const QString sub = cleanArg.toLower();
        if (sub == "restart" || sub == "reload") {
            finish(makeOk("bridge", "Restarting Puck bridge service"), std::move(done));
            QTimer::singleShot(250, this, [this]() {
                runCommand({"systemctl", "--user", "restart", "puck.service"}, {}, true, 3000,
                           [](int, const QString &, const QString &) {});
            });
        } else {
            finish(makeErr("bridge", "Supported bridge args: restart"), std::move(done));
        }
    } else if (act == "state" || act == "status") {
        QJsonObject data;
        QJsonObject winObj;
        winObj["class"] = ctx.windowClass;
        winObj["title"] = ctx.windowTitle;
        winObj["workspace"] = ctx.workspace;
        data["window"] = winObj;
        QJsonObject themeObj;
        themeObj["name"] = ctx.themeName;
        themeObj["colors"] = ctx.themeColors;
        data["theme"] = themeObj;
        finish(makeOk("state", "Live desktop state", data), std::move(done));
    } else if (act == "help" || act == "actions") {
        QJsonObject data;
        data["actions"] = QJsonArray::fromStringList(supportedActions());
        data["shortcuts"] = QJsonArray::fromStringList(m_shortcuts.keys());
        data["skills"] = QJsonArray::fromStringList(m_skills.keys());
        finish(makeOk("help", "Available Omarchy actions", data), std::move(done));
    } else {
        finish(makeErr(act.isEmpty() ? "unknown" : act,
                       QString("Unsupported action '%1'. Try: %2").arg(act, supportedActions().join(", "))),
               std::move(done));
    }
}

void ActionRunner::handleWorkspace(const QString &arg, Callback done) {
    const QString a = arg.toLower();
    QString target;
    bool okNum = false;
    const int num = a.toInt(&okNum);
    if (a == "next" || a == "+1" || a == "right") {
        target = "r+1";
    } else if (a == "prev" || a == "previous" || a == "-1" || a == "left") {
        target = "r-1";
    } else if (a == "last" || a == "back") {
        target = "previous_per_monitor";
    } else if (a == "empty") {
        target = "empty";
    } else if (okNum && num >= 1 && num <= 20) {
        target = QString::number(num);
    } else {
        finish(makeErr("workspace", "Provide workspace 1-20 or next/prev/last/empty"), std::move(done));
        return;
    }

    const QString expr = QString("hl.dsp.focus({ workspace = \"%1\" })").arg(target);
    runCommand({"hyprctl", "dispatch", expr}, {}, false, 3000,
               [this, a, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                   const QString detail = !err.isEmpty() ? err : (!out.isEmpty() ? out : QString("hyprctl failed"));
                   finish(rc == 0 ? makeOk("workspace", "Switched to workspace " + a) : makeErr("workspace", detail),
                          std::move(done));
               });
}

void ActionRunner::handleWindow(const QString &arg, Callback done) {
    const QString low = arg.toLower();
    if (low == "list" || low == "all" || low == "open") {
        runCommand({"hyprctl", "-j", "clients"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("window", err.isEmpty() ? "hyprctl clients failed" : err), std::move(done));
                           return;
                       }
                       const auto arr = QJsonDocument::fromJson(out.toUtf8()).array();
                       QJsonArray summary;
                       for (const auto &v : arr) {
                           if (summary.size() >= 12) {
                               break;
                           }
                           const auto c = v.toObject();
                           if (!c.value("mapped").toBool(true)) {
                               continue;
                           }
                           QJsonObject item;
                           item["ws"] = c.value("workspace").toObject().value("id").toInt();
                           item["class"] = c.value("class").toString().left(32);
                           item["title"] = c.value("title").toString().left(48);
                           summary.append(item);
                       }
                       finish(makeOk("window", QString("%1 open window(s)").arg(summary.size()), summary),
                              std::move(done));
                   });
        return;
    }
    if (low == "close" || low == "kill") {
        runCommand({"hyprctl", "dispatch", "hl.dsp.window.close()"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       const bool ok = (rc == 0 && !out.startsWith("error", Qt::CaseInsensitive));
                       const QString detail = !err.isEmpty() ? err : (!out.isEmpty() ? out : QString("close failed"));
                       finish(ok ? makeOk("window", "Closed active window") : makeErr("window", detail),
                              std::move(done));
                   });
        return;
    }
    if (low.startsWith("close ") || low.startsWith("kill ")) {
        const QString query = arg.mid(low.startsWith("close ") ? 6 : 5).trimmed();
        if (!isSafeToken(query)) {
            finish(makeErr("window", "Invalid window close query"), std::move(done));
            return;
        }
        runCommand({"hyprctl", "-j", "clients"}, {}, false, 3000,
                   [this, query, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("window", err.isEmpty() ? "hyprctl failed" : err), std::move(done));
                           return;
                       }
                       static const QRegularExpression addrRe("^0x[0-9a-fA-F]{1,20}$");
                       const QString needle = query.toLower();
                       for (const auto &v : QJsonDocument::fromJson(out.toUtf8()).array()) {
                           const auto c = v.toObject();
                           if (!c.value("mapped").toBool(false) || c.value("hidden").toBool(false)) continue;
                           const QString hay = (c.value("class").toString() + " " + c.value("title").toString()).toLower();
                           const QString addr = c.value("address").toString();
                           if (hay.contains(needle) && addrRe.match(addr).hasMatch()) {
                               const QString label = c.value("class").toString().isEmpty()
                                   ? c.value("title").toString()
                                   : c.value("class").toString();
                               const QString expr = QString("hl.dsp.window.close({ window = \"address:%1\" })").arg(addr);
                               runCommand({"hyprctl", "dispatch", expr}, {}, false, 3000,
                                          [this, label, done = std::move(done)](int rc2, const QString &out2,
                                                                                const QString &err2) mutable {
                                              const bool ok2 = (rc2 == 0 && !out2.startsWith("error", Qt::CaseInsensitive));
                                              const QString detail = !err2.isEmpty() ? err2 : (!out2.isEmpty() ? out2 : QString("close failed"));
                                              finish(ok2 ? makeOk("window", "Closed " + label) : makeErr("window", detail),
                                                     std::move(done));
                                          });
                               return;
                           }
                       }
                       finish(makeErr("window", QString("No open window matching '%1'").arg(query)), std::move(done));
                   });
        return;
    }
    if (low == "fullscreen" || low == "full" || low == "fs") {
        runCommand({"hyprctl", "dispatch", "hl.dsp.window.fullscreen({ mode = \"fullscreen\" })"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       const QString detail = !err.isEmpty() ? err : (!out.isEmpty() ? out : QString("fullscreen failed"));
                       finish(rc == 0 ? makeOk("window", "Toggled fullscreen") : makeErr("window", detail),
                              std::move(done));
                   });
        return;
    }
    if (low == "float" || low == "floating" || low == "tile") {
        runCommand({"hyprctl", "dispatch", "hl.dsp.window.float({ action = \"toggle\" })"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       const QString detail = !err.isEmpty() ? err : (!out.isEmpty() ? out : QString("togglefloating failed"));
                       finish(rc == 0 ? makeOk("window", "Toggled floating") : makeErr("window", detail),
                              std::move(done));
                   });
        return;
    }
    if (low.startsWith("move ")) {
        const QString rest = arg.mid(5).trimmed();
        // Support:
        //   "move 2" -> move active window to workspace 2
        //   "move chromium 2" / "move chromium to workspace 2" / "move chromium to 2" -> move matching window
        static const QRegularExpression wsOnlyRe("^([0-9]{1,2})$");
        if (const auto mOnly = wsOnlyRe.match(rest); mOnly.hasMatch()) {
            const int n = mOnly.captured(1).toInt();
            if (n < 1 || n > 20) {
                finish(makeErr("window", "Invalid workspace number for move"), std::move(done));
                return;
            }
            const QString expr = QString("hl.dsp.window.move({ workspace = \"%1\", follow = true })").arg(n);
            runCommand({"hyprctl", "dispatch", expr}, {}, false, 3000,
                       [this, n, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                           const bool ok = (rc == 0 && !out.startsWith("error", Qt::CaseInsensitive));
                           const QString detail = !err.isEmpty() ? err : (!out.isEmpty() ? out : QString("move failed"));
                           finish(ok ? makeOk("window", QString("Moved active window to workspace %1").arg(n))
                                     : makeErr("window", detail),
                                  std::move(done));
                       });
            return;
        }

        static const QRegularExpression appMoveRe(
            "^(.+?)(?:\\s+(?:to|on))?(?:\\s+(?:workspace|ws))?\\s+([0-9]{1,2})$",
            QRegularExpression::CaseInsensitiveOption);
        const auto mApp = appMoveRe.match(rest);
        if (!mApp.hasMatch()) {
            finish(makeErr("window", "Usage: move <workspace 1-20> or move <app> <workspace 1-20>"), std::move(done));
            return;
        }
        const QString appQuery = mApp.captured(1).trimmed();
        const int n = mApp.captured(2).toInt();
        if (n < 1 || n > 20 || !isSafeToken(appQuery)) {
            finish(makeErr("window", "Invalid window name or workspace number (1-20)"), std::move(done));
            return;
        }

        QStringList needles;
        needles << appQuery.toLower();
        if (m_appCatalog) {
            if (const auto match = m_appCatalog->findBestMatch(appQuery)) {
                if (!match->wmClass.isEmpty()) needles << match->wmClass.toLower();
                needles << match->stem.toLower();
                const QString shortStem = match->stem.section('.', -1).toLower();
                if (!shortStem.isEmpty()) needles << shortStem;
                needles << match->name.toLower();
            }
        }
        needles.removeDuplicates();

        runCommand({"hyprctl", "-j", "clients"}, {}, false, 3000,
                   [this, appQuery, needles, n, done = std::move(done)](int rc, const QString &out,
                                                                        const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("window", err.isEmpty() ? "hyprctl failed" : err), std::move(done));
                           return;
                       }
                       static const QRegularExpression addrRe("^0x[0-9a-fA-F]{1,20}$");
                       QString bestAddr;
                       QString bestLabel;
                       int bestScore = 0;
                       for (const auto &v : QJsonDocument::fromJson(out.toUtf8()).array()) {
                           const auto c = v.toObject();
                           if (!c.value("mapped").toBool(false) || c.value("hidden").toBool(false)) {
                               continue;
                           }
                           const QString addr = c.value("address").toString();
                           if (!addrRe.match(addr).hasMatch()) {
                               continue;
                           }
                           const QString cls = c.value("class").toString().toLower();
                           const QString initCls = c.value("initialClass").toString().toLower();
                           const QString title = c.value("title").toString().toLower();
                           int score = 0;
                           for (const QString &nd : needles) {
                               if (nd.isEmpty()) continue;
                               if (cls == nd || initCls == nd) {
                                   score = std::max(score, 100);
                               } else if (nd.size() >= 4 && (cls.contains(nd) || initCls.contains(nd))) {
                                   score = std::max(score, 80);
                               } else if (nd.size() >= 4 && title.contains(nd)) {
                                   score = std::max(score, 40);
                               }
                           }
                           if (score > bestScore) {
                               bestScore = score;
                               bestAddr = addr;
                               bestLabel = c.value("class").toString().isEmpty()
                                   ? c.value("title").toString()
                                   : c.value("class").toString();
                           }
                       }
                       if (bestAddr.isEmpty()) {
                           finish(makeErr("window", QString("No open window matching '%1'").arg(appQuery)),
                                  std::move(done));
                           return;
                       }
                       const QString expr = QString("hl.dsp.window.move({ workspace = \"%1\", follow = true, window = \"address:%2\" })")
                                                .arg(n)
                                                .arg(bestAddr);
                       runCommand({"hyprctl", "dispatch", expr}, {}, false, 3000,
                                  [this, bestLabel, n, done = std::move(done)](int rc2, const QString &out2,
                                                                               const QString &err2) mutable {
                                      const bool ok2 = (rc2 == 0 && !out2.startsWith("error", Qt::CaseInsensitive));
                                      const QString detail = !err2.isEmpty() ? err2 : (!out2.isEmpty() ? out2 : QString("move failed"));
                                      finish(ok2 ? makeOk("window", QString("Moved %1 to workspace %2").arg(bestLabel).arg(n))
                                                 : makeErr("window", detail),
                                             std::move(done));
                                  });
                   });
        return;
    }
    if (low.startsWith("focus ")) {
        const QString query = arg.mid(6).trimmed();
        if (!isSafeToken(query)) {
            finish(makeErr("window", "Invalid window focus query"), std::move(done));
            return;
        }
        runCommand({"hyprctl", "-j", "clients"}, {}, false, 3000,
                   [this, query, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("window", err.isEmpty() ? "hyprctl failed" : err), std::move(done));
                           return;
                       }
                       static const QRegularExpression addrRe("^0x[0-9a-fA-F]{1,20}$");
                       const QString needle = query.toLower();
                       for (const auto &v : QJsonDocument::fromJson(out.toUtf8()).array()) {
                           const auto c = v.toObject();
                           const QString hay = (c.value("class").toString() + " " + c.value("title").toString()).toLower();
                           const QString addr = c.value("address").toString();
                           if (hay.contains(needle) && addrRe.match(addr).hasMatch()) {
                               const QString label = c.value("class").toString().isEmpty()
                                   ? c.value("title").toString()
                                   : c.value("class").toString();
                               const QString expr = QString("hl.dsp.focus({ window = \"address:%1\" })").arg(addr);
                               runCommand({"hyprctl", "dispatch", expr}, {}, false, 3000,
                                          [this, label, done = std::move(done)](int rc2, const QString &out2,
                                                                                const QString &err2) mutable {
                                              const QString detail = !err2.isEmpty()
                                                  ? err2
                                                  : (!out2.isEmpty() ? out2 : QString("focus failed"));
                                              finish(rc2 == 0 ? makeOk("window", "Focused " + label)
                                                              : makeErr("window", detail),
                                                     std::move(done));
                                          });
                               return;
                           }
                       }
                       finish(makeErr("window", QString("No open window matching '%1'").arg(query)), std::move(done));
                   });
        return;
    }
    finish(makeErr("window", "Supported window args: list, close, fullscreen, float, move <N>, focus <name>"),
           std::move(done));
}

void ActionRunner::handleApps(const QString &arg, Callback done) {
    if (!m_appCatalog) {
        finish(makeErr("apps", "App catalog unavailable"), std::move(done));
        return;
    }
    const QString query = arg.trimmed();
    if (query.isEmpty()) {
        const auto all = m_appCatalog->apps();
        QStringList names;
        for (int i = 0; i < all.size() && i < 25; ++i) {
            names << all[i].name;
        }
        QJsonObject data;
        data["total"] = static_cast<int>(all.size());
        data["apps"] = QJsonArray::fromStringList(names);
        finish(makeOk("apps",
                      QString("%1 installed app(s) (showing %2; pass a keyword to filter)")
                          .arg(all.size())
                          .arg(names.size()),
                      data),
               std::move(done));
        return;
    }
    const QJsonArray matches = m_appCatalog->toJson(query, 12);
    finish(makeOk("apps", QString("%1 app(s) matching '%2'").arg(matches.size()).arg(query), matches),
           std::move(done));
}

void ActionRunner::handleLaunch(const QString &arg, Callback done) {
    if (arg.isEmpty()) {
        finish(makeErr("launch", "Specify an app name, URL, or run action 'apps' to discover installed apps"),
               std::move(done));
        return;
    }

    QString target = arg.trimmed();
    bool forceNew = false;
    if (target.toLower().startsWith("new ")) {
        forceNew = true;
        target = target.mid(4).trimmed();
    }

    // Optional workspace suffix: e.g. "chromium on workspace 2", "herdr workspace 3", "browser ws 2".
    int targetWorkspace = 0;
    static const QRegularExpression wsSuffixRe(
        "^(.*?)(?:\\s+(?:on|in|to))?\\s+(?:workspace|ws)\\s+([0-9]{1,2})$",
        QRegularExpression::CaseInsensitiveOption);
    if (const auto wsMatch = wsSuffixRe.match(target); wsMatch.hasMatch()) {
        const int wsNum = wsMatch.captured(2).toInt();
        if (wsNum >= 1 && wsNum <= 20) {
            targetWorkspace = wsNum;
            target = wsMatch.captured(1).trimmed();
        }
    }

    if (target.isEmpty()) {
        finish(makeErr("launch", "Specify an app name"), std::move(done));
        return;
    }

    auto maybeSwitchWorkspaceThen = [this, targetWorkspace](std::function<void()> next) {
        if (targetWorkspace <= 0) {
            next();
            return;
        }
        const QString wsExpr = QString("hl.dsp.focus({ workspace = \"%1\" })").arg(targetWorkspace);
        runCommand({"hyprctl", "dispatch", wsExpr}, {}, false, 2500,
                   [next = std::move(next)](int, const QString &, const QString &) mutable { next(); });
    };

    const QString low = target.toLower();
    if (isSafeUrl(target)) {
        maybeSwitchWorkspaceThen([this, target, targetWorkspace, done = std::move(done)]() mutable {
            runCommand({"omarchy", "launch", "browser", target}, {}, true, 3000,
                       [this, target, targetWorkspace, done = std::move(done)](int rc, const QString &,
                                                                               const QString &err) mutable {
                           const QString msg = targetWorkspace > 0
                               ? QString("Opened %1 on workspace %2").arg(target).arg(targetWorkspace)
                               : ("Opened " + target);
                           finish(rc == 0 ? makeOk("launch", msg) : makeErr("launch", err), std::move(done));
                       });
        });
        return;
    }
    if (low.startsWith("browser ")) {
        const QString url = target.mid(8).trimmed();
        if (!isSafeUrl(url)) {
            finish(makeErr("launch", "Invalid http/https URL"), std::move(done));
            return;
        }
        maybeSwitchWorkspaceThen([this, url, targetWorkspace, done = std::move(done)]() mutable {
            runCommand({"omarchy", "launch", "browser", url}, {}, true, 3000,
                       [this, url, targetWorkspace, done = std::move(done)](int rc, const QString &,
                                                                            const QString &err) mutable {
                           const QString msg = targetWorkspace > 0
                               ? QString("Opened browser to %1 on workspace %2").arg(url).arg(targetWorkspace)
                               : ("Opened browser to " + url);
                           finish(rc == 0 ? makeOk("launch", msg) : makeErr("launch", err), std::move(done));
                       });
        });
        return;
    }

    // Canonical Omarchy defaults always respect the user's configured default apps.
    static const QMap<QString, QStringList> defaults = {
        {"browser", {"omarchy", "launch", "browser"}},
        {"terminal", {"omarchy", "launch", "terminal"}},
        {"files", {"omarchy", "launch", "files"}},
        {"screensaver", {"omarchy", "launch", "screensaver"}},
        {"about", {"omarchy", "launch", "about"}},
    };
    if (defaults.contains(low)) {
        maybeSwitchWorkspaceThen([this, low, targetWorkspace, done = std::move(done)]() mutable {
            runCommand(defaults.value(low), {}, true, 3000,
                       [this, low, targetWorkspace, done = std::move(done)](int rc, const QString &,
                                                                            const QString &err) mutable {
                           const QString msg = targetWorkspace > 0
                               ? QString("Launched %1 on workspace %2").arg(low).arg(targetWorkspace)
                               : ("Launched " + low);
                           finish(rc == 0 ? makeOk("launch", msg) : makeErr("launch", err), std::move(done));
                       });
        });
        return;
    }

    // Dynamic lookup against every XDG .desktop app installed on this machine.
    if (m_appCatalog) {
        if (const auto match = m_appCatalog->findBestMatch(target)) {
            const DesktopApp app = *match;
            auto doLaunch = [this, app, targetWorkspace, maybeSwitchWorkspaceThen](Callback cb) mutable {
                maybeSwitchWorkspaceThen([this, app, targetWorkspace, cb = std::move(cb)]() mutable {
                    runCommand({"gtk-launch", app.id}, {}, true, 3000,
                               [this, app, targetWorkspace, cb = std::move(cb)](int rc, const QString &,
                                                                                const QString &err) mutable {
                                   const QString msg = targetWorkspace > 0
                                       ? QString("Launched %1 on workspace %2").arg(app.name).arg(targetWorkspace)
                                       : ("Launched " + app.name);
                                   finish(rc == 0 ? makeOk("launch", msg) : makeErr("launch", err), std::move(cb));
                               });
                });
            };

            if (forceNew) {
                doLaunch(std::move(done));
                return;
            }

            // Focus (or move to targetWorkspace) an already-open matching window in Hyprland before spawning a duplicate.
            // Match window class strictly so unrelated terminals/tabs with the app name in their title never hijack launch.
            runCommand({"hyprctl", "-j", "clients"}, {}, false, 2000,
                       [this, app, targetWorkspace, doLaunch, done = std::move(done)](int rc, const QString &out,
                                                                                      const QString &) mutable {
                           if (rc == 0) {
                               static const QRegularExpression addrRe("^0x[0-9a-fA-F]{1,20}$");
                               QStringList classNeedles;
                               if (!app.wmClass.isEmpty()) {
                                   classNeedles << app.wmClass.toLower();
                               }
                               classNeedles << app.stem.toLower();
                               const QString shortStem = app.stem.section('.', -1).toLower();
                               if (!shortStem.isEmpty() && !classNeedles.contains(shortStem)) {
                                   classNeedles << shortStem;
                               }
                               const QString nameLow = app.name.toLower();
                               if (!classNeedles.contains(nameLow)) {
                                   classNeedles << nameLow;
                               }
                               const bool isWebApp = app.stem.startsWith("chrome-", Qt::CaseInsensitive)
                                   || app.wmClass.startsWith("chrome-", Qt::CaseInsensitive);

                               QString bestAddr;
                               int bestScore = 0;
                               for (const auto &v : QJsonDocument::fromJson(out.toUtf8()).array()) {
                                   const auto c = v.toObject();
                                   const int wsId = c.value("workspace").toObject().value("id").toInt(0);
                                   if (!c.value("mapped").toBool(true) || c.value("hidden").toBool(false)) {
                                       continue;
                                   }
                                   if (c.contains("workspace") && wsId <= 0) {
                                       continue;
                                   }
                                   const QString cls = c.value("class").toString().toLower();
                                   const QString initCls = c.value("initialClass").toString().toLower();
                                   const QString title = c.value("title").toString().toLower();
                                   const QString addr = c.value("address").toString();
                                   if (!addrRe.match(addr).hasMatch()) {
                                       continue;
                                   }
                                   int score = 0;
                                   for (const QString &n : classNeedles) {
                                       if (n.isEmpty()) continue;
                                       if (cls == n || initCls == n) {
                                           score = std::max(score, 100);
                                       } else if (n.size() >= 4 && (cls.contains(n) || initCls.contains(n))) {
                                           score = std::max(score, 80);
                                       }
                                   }
                                   if (score == 0 && isWebApp && nameLow.size() >= 4 && title.contains(nameLow)) {
                                       score = 60;
                                   }
                                   if (score > bestScore) {
                                       bestScore = score;
                                       bestAddr = addr;
                                   }
                               }

                               if (!bestAddr.isEmpty()) {
                                   const QString expr = targetWorkspace > 0
                                       ? QString("hl.dsp.window.move({ workspace = \"%1\", follow = true, window = \"address:%2\" })")
                                             .arg(targetWorkspace)
                                             .arg(bestAddr)
                                       : QString("hl.dsp.focus({ window = \"address:%1\" })").arg(bestAddr);
                                   runCommand({"hyprctl", "dispatch", expr}, {}, false, 2500,
                                              [this, app, targetWorkspace, doLaunch, done = std::move(done)](
                                                  int rc2, const QString &out2, const QString &) mutable {
                                                  const bool ok2 = (rc2 == 0 && !out2.startsWith("error", Qt::CaseInsensitive));
                                                  if (ok2) {
                                                      const QString msg = targetWorkspace > 0
                                                          ? QString("Moved %1 to workspace %2").arg(app.name).arg(targetWorkspace)
                                                          : ("Focused " + app.name);
                                                      finish(makeOk("launch", msg), std::move(done));
                                                  } else {
                                                      doLaunch(std::move(done));
                                                  }
                                              });
                                   return;
                               }
                           }
                           doLaunch(std::move(done));
                       });
            return;
        }
    }

    finish(makeErr("launch",
                   QString("No installed app matching '%1'. Run action 'apps' to list available apps.").arg(target),
                   404),
           std::move(done));
}

void ActionRunner::handleMedia(const QString &arg, Callback done) {
    const QString a = arg.isEmpty() ? QString("toggle") : arg.toLower();
    static const QMap<QString, QPair<QString, QString>> cmds = {
        {"toggle", {"play-pause", "PlayPause"}},
        {"play-pause", {"play-pause", "PlayPause"}},
        {"playpause", {"play-pause", "PlayPause"}},
        {"play", {"play", "Play"}},
        {"pause", {"pause", "Pause"}},
        {"next", {"next", "Next"}},
        {"skip", {"next", "Next"}},
        {"prev", {"previous", "Previous"}},
        {"previous", {"previous", "Previous"}},
        {"back", {"previous", "Previous"}},
        {"stop", {"stop", "Stop"}},
    };

    if (a == "status" || a == "now" || a == "playing" || a == "info") {
        if (!QStandardPaths::findExecutable("playerctl").isEmpty()) {
            runCommand({"playerctl", "metadata", "--format", "{{status}}: {{title}} - {{artist}}"}, {}, false, 2000,
                       [this, done = std::move(done)](int rc, const QString &out, const QString &) mutable {
                           finish(makeOk("media", rc == 0 && !out.isEmpty() ? out : "No active media player"),
                                  std::move(done));
                       });
            return;
        }
        runCommand({"busctl", "--user", "--list", "--no-pager", "--no-legend"}, {}, false, 2000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &) mutable {
                       if (rc != 0) {
                           finish(makeOk("media", "No active media player"), std::move(done));
                           return;
                       }
                       QStringList players;
                       for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
                           const QString name = line.section(' ', 0, 0, QString::SectionSkipEmpty);
                           if (name.startsWith("org.mpris.MediaPlayer2.")) {
                               players << name.mid(23);
                           }
                       }
                       finish(makeOk("media", players.isEmpty() ? "No active media player"
                                                                : "Active player(s): " + players.join(", ")),
                              std::move(done));
                   });
        return;
    }

    if (!cmds.contains(a)) {
        finish(makeErr("media", "Unsupported media command: " + arg), std::move(done));
        return;
    }

    const auto pair = cmds.value(a);
    if (!QStandardPaths::findExecutable("playerctl").isEmpty()) {
        runCommand({"playerctl", pair.first}, {}, false, 2500,
                   [this, verb = pair.first, done = std::move(done)](int rc, const QString &,
                                                                     const QString &err) mutable {
                       finish(rc == 0 ? makeOk("media", "Media: " + verb)
                                      : makeErr("media", err.isEmpty() ? "No active media player" : err),
                              std::move(done));
                   });
        return;
    }

    runCommand({"busctl", "--user", "--list", "--no-pager", "--no-legend"}, {}, false, 2000,
               [this, pair, done = std::move(done)](int rc, const QString &out, const QString &) mutable {
                   if (rc != 0) {
                       finish(makeErr("media", "Could not query MPRIS bus"), std::move(done));
                       return;
                   }
                   QString player;
                   for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
                       const QString name = line.section(' ', 0, 0, QString::SectionSkipEmpty);
                       if (name.startsWith("org.mpris.MediaPlayer2.")) {
                           player = name;
                           break;
                       }
                   }
                   if (player.isEmpty()) {
                       finish(makeErr("media", "No active MPRIS media player"), std::move(done));
                       return;
                   }
                   runCommand({"busctl", "--user", "call", player, "/org/mpris/MediaPlayer2",
                               "org.mpris.MediaPlayer2.Player", pair.second},
                              {}, false, 2500,
                              [this, verb = pair.first, done = std::move(done)](int rc2, const QString &,
                                                                                const QString &err2) mutable {
                                  finish(rc2 == 0 ? makeOk("media", "Media: " + verb)
                                                  : makeErr("media", err2.isEmpty() ? "MPRIS call failed" : err2),
                                         std::move(done));
                              });
               });
}

void ActionRunner::handleVolume(const QString &arg, Callback done) {
    const QString a = arg.toLower();
    auto report = [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
        if (rc != 0) {
            finish(makeErr("volume", err.isEmpty() ? "Volume command failed" : err), std::move(done));
            return;
        }
        runCommand({"wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@"}, {}, false, 2000,
                   [this, done = std::move(done)](int, const QString &out, const QString &) mutable {
                       const auto obj = parseWpctlVolume(out);
                       const QString msg = QString("Volume %1%%2")
                                               .arg(obj.value("percent").toInt())
                                               .arg(obj.value("muted").toBool() ? " (muted)" : "");
                       finish(makeOk("volume", msg, obj), std::move(done));
                   });
    };

    if (a.isEmpty() || a == "status") {
        report(0, {}, {});
        return;
    }

    QStringList cmd;
    static const QRegularExpression deltaRe("^[+-]\\d{1,3}%?$");
    static const QRegularExpression absRe("^\\d{1,3}%?$");
    if (a == "up" || a == "raise" || a == "louder") {
        cmd = {"omarchy", "audio", "output", "volume", "raise"};
    } else if (a == "down" || a == "lower" || a == "quieter") {
        cmd = {"omarchy", "audio", "output", "volume", "lower"};
    } else if (a == "mute") {
        cmd = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "1"};
    } else if (a == "unmute") {
        cmd = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0"};
    } else if (a == "toggle" || a == "mute-toggle") {
        cmd = {"omarchy", "audio", "output", "volume", "mute-toggle"};
    } else if (a == "switch") {
        cmd = {"omarchy", "audio", "output", "switch"};
    } else if (deltaRe.match(a).hasMatch()) {
        QString d = a;
        d.remove('%');
        cmd = {"omarchy", "audio", "output", "volume", d};
    } else if (absRe.match(a).hasMatch()) {
        QString n = a;
        n.remove('%');
        const int pct = qBound(0, n.toInt(), 150);
        cmd = {"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", QString("%1%").arg(pct)};
    } else {
        finish(makeErr("volume", "Unsupported volume arg: " + arg), std::move(done));
        return;
    }
    runCommand(cmd, {}, false, 2500, std::move(report));
}

void ActionRunner::handleMic(const QString &arg, Callback done) {
    const QString a = arg.isEmpty() ? QString("toggle") : arg.toLower();
    auto report = [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
        if (rc != 0) {
            finish(makeErr("mic", err.isEmpty() ? "Mic command failed" : err), std::move(done));
            return;
        }
        runCommand({"wpctl", "get-volume", "@DEFAULT_AUDIO_SOURCE@"}, {}, false, 2000,
                   [this, done = std::move(done)](int, const QString &out, const QString &) mutable {
                       const auto obj = parseWpctlVolume(out);
                       finish(makeOk("mic", obj.value("muted").toBool() ? "Mic muted" : "Mic live", obj),
                              std::move(done));
                   });
    };

    if (a == "status") {
        report(0, {}, {});
        return;
    }
    QStringList cmd;
    if (a == "toggle" || a == "mute-toggle") {
        cmd = {"omarchy", "audio", "input", "mute"};
    } else if (a == "mute") {
        cmd = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "1"};
    } else if (a == "unmute") {
        cmd = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "0"};
    } else {
        finish(makeErr("mic", "Supported mic args: toggle, mute, unmute, status"), std::move(done));
        return;
    }
    runCommand(cmd, {}, false, 2500, std::move(report));
}

void ActionRunner::handleTheme(const QString &arg, const DesktopContext &ctx, Callback done) {
    const QString low = arg.toLower();
    if (low.isEmpty() || low == "current" || low == "status" || low == "colors") {
        QJsonObject obj;
        obj["name"] = ctx.themeName;
        obj["colors"] = ctx.themeColors;
        finish(makeOk("theme", "Current theme: " + ctx.themeName, obj), std::move(done));
        return;
    }
    if (low == "list") {
        runCommand({"omarchy", "theme", "list"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("theme", err.isEmpty() ? "theme list failed" : err), std::move(done));
                           return;
                       }
                       QStringList names;
                       for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
                           if (names.size() >= 25) {
                               break;
                           }
                           names << line.trimmed();
                       }
                       finish(makeOk("theme", QString("%1 theme(s)").arg(names.size()),
                                     QJsonArray::fromStringList(names)),
                              std::move(done));
                   });
        return;
    }
    if (low == "bg next" || low == "wallpaper" || low == "next bg" || low == "next wallpaper") {
        runCommand({"omarchy", "theme", "bg", "next"}, {}, false, 4000,
                   [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("theme", "Switched wallpaper")
                                      : makeErr("theme", err.isEmpty() ? "bg next failed" : err),
                              std::move(done));
                   });
        return;
    }
    const QString name = low.startsWith("set ") ? arg.mid(4).trimmed() : arg;
    if (!isSafeToken(name)) {
        finish(makeErr("theme", "Invalid theme name"), std::move(done));
        return;
    }
    runCommand({"omarchy", "theme", "set", name}, {}, false, 8000,
               [this, name, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("theme", "Applied theme: " + name)
                                  : makeErr("theme", err.isEmpty() ? "theme set failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleToggle(const QString &arg, Callback done) {
    const QStringList parts = arg.toLower().split(' ', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        finish(makeErr("toggle", "Supported toggles: nightlight, dnd, idle, bar, fullscreen, animations"),
               std::move(done));
        return;
    }
    const QString target = parts[0];
    const QString mode = parts.size() > 1 ? parts[1] : QString();
    QStringList cmd;

    if (target == "nightlight" || target == "night" || target == "redshift") {
        cmd = {"omarchy", "toggle", "nightlight"};
        if (mode == "status") {
            cmd << "--status";
        }
    } else if (target == "dnd" || target == "notifications" || target == "silence" || target == "silencing") {
        cmd = {"omarchy", "toggle", "notification", "silencing"};
    } else if (target == "idle" || target == "caffeine" || target == "awake") {
        cmd = {"omarchy", "toggle", "idle"};
        if (mode == "on") {
            cmd << "stay-awake";
        } else if (mode == "off") {
            cmd << "allow-idle";
        } else if (mode == "status") {
            cmd << "status";
        }
    } else if (target == "bar") {
        cmd = {"omarchy", "toggle", "bar"};
        if (mode == "on" || mode == "off" || mode == "toggle") {
            cmd << mode;
        }
    } else if (target == "fullscreen" || target == "zen") {
        cmd = {"omarchy", "toggle", "fullscreen", "desktop"};
        if (mode == "on" || mode == "off" || mode == "toggle") {
            cmd << mode;
        }
    } else if (target == "animations") {
        cmd = {"omarchy", "toggle", "animations"};
        if (mode == "on" || mode == "off" || mode == "toggle") {
            cmd << mode;
        }
    } else {
        finish(makeErr("toggle", "Unsupported toggle: " + target), std::move(done));
        return;
    }

    runCommand(cmd, {}, false, 3000,
               [this, target, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("toggle", out.isEmpty() ? "Toggled " + target : out)
                                  : makeErr("toggle", err.isEmpty() ? "Toggle failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleReminder(const QString &arg, Callback done) {
    const QString low = arg.toLower();
    if (low.isEmpty() || low == "list" || low == "show") {
        runCommand({"omarchy", "reminder", "show", "--json"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("reminder", out.isEmpty() ? "No pending reminders" : out.left(800))
                                      : makeErr("reminder", err.isEmpty() ? "reminder show failed" : err),
                              std::move(done));
                   });
        return;
    }
    if (low == "clear") {
        runCommand({"omarchy", "reminder", "clear"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("reminder", "Cleared all reminders")
                                      : makeErr("reminder", err.isEmpty() ? "reminder clear failed" : err),
                              std::move(done));
                   });
        return;
    }
    static const QRegularExpression re("^(\\d{1,4})\\s*(?:m|min|mins|minutes)?(?:\\s+(.+))?$",
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(arg);
    if (!m.hasMatch()) {
        finish(makeErr("reminder", "Format: '<minutes> <message>' or 'list'/'clear'"), std::move(done));
        return;
    }
    const QString mins = m.captured(1);
    const QString msg = m.captured(2).trimmed().isEmpty() ? QString("Puck reminder") : m.captured(2).trimmed().left(160);
    runCommand({"omarchy", "reminder", mins, msg}, {}, false, 3000,
               [this, mins, msg, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("reminder", QString("Reminder in %1 min: %2").arg(mins, msg))
                                  : makeErr("reminder", err.isEmpty() ? "reminder failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleClipboard(const QString &arg, Callback done) {
    const QString low = arg.toLower();
    if (low.isEmpty() || low == "get" || low == "read" || low == "paste") {
        runCommand({"wl-paste", "--no-newline"}, {}, false, 2000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       if (rc != 0) {
                           finish(makeErr("clipboard", err.isEmpty() ? "Clipboard empty" : err), std::move(done));
                           return;
                       }
                       QJsonObject obj;
                       obj["text"] = out.left(900);
                       obj["truncated"] = out.size() > 900;
                       finish(makeOk("clipboard", "Read clipboard", obj), std::move(done));
                   });
        return;
    }
    QString text = arg;
    if (low.startsWith("set ")) {
        text = arg.mid(4);
    } else if (low.startsWith("copy ")) {
        text = arg.mid(5);
    }
    runCommand({"wl-copy"}, text.toUtf8(), false, 2000,
               [this, len = text.size(), done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("clipboard", QString("Copied %1 chars to clipboard").arg(len))
                                  : makeErr("clipboard", err.isEmpty() ? "wl-copy failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleDictate(const QString &arg, Callback done) {
    if (arg.isEmpty()) {
        finish(makeErr("dictate", "Provide text to type into the active window"), std::move(done));
        return;
    }
    const QString text = arg.left(1000);
    if (!QStandardPaths::findExecutable("wtype").isEmpty() || m_commandHook) {
        runCommand({"wtype", "--", text}, {}, false, 4000,
                   [this, len = text.size(), done = std::move(done)](int rc, const QString &,
                                                                     const QString &err) mutable {
                       finish(rc == 0 ? makeOk("dictate", QString("Typed %1 chars into active window").arg(len))
                                      : makeErr("dictate", err.isEmpty() ? "wtype failed" : err),
                              std::move(done));
                   });
        return;
    }
    runCommand({"wl-copy"}, text.toUtf8(), false, 2000,
               [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("dictate", "wtype unavailable; copied text to clipboard")
                                  : makeErr("dictate", err.isEmpty() ? "wl-copy failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleHotkey(const QString &arg, Callback done) {
    QString display;
    const QStringList argv = buildHotkeyCommand(arg, &display);
    if (argv.isEmpty()) {
        finish(makeErr("hotkey", "Provide a key combo like Ctrl+T, Ctrl+Shift+M, Super+Return, or F5"),
               std::move(done));
        return;
    }
    if (QStandardPaths::findExecutable("wtype").isEmpty() && !m_commandHook) {
        finish(makeErr("hotkey", "wtype is not installed"), std::move(done));
        return;
    }
    runCommand(argv, {}, false, 3000,
               [this, display, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("hotkey", QString("Pressed %1").arg(display))
                                  : makeErr("hotkey", err.isEmpty() ? "wtype failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleScreenshot(const QString &arg, Callback done) {
    const QString dest = arg.toLower() == "copy" ? QString("copy") : QString("save");
    runCommand({"omarchy", "capture", "screenshot", "fullscreen", dest}, {}, false, 6000,
               [this, dest, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("screenshot", out.isEmpty() ? "Captured screenshot (" + dest + ")" : out)
                                  : makeErr("screenshot", err.isEmpty() ? "Screenshot failed" : err),
                          std::move(done));
               });
}

void ActionRunner::handleRecord(const QString &arg, Callback done) {
    const QString low = arg.isEmpty() ? QString("status") : arg.toLower();
    if (low == "status") {
        runCommand({"omarchy", "capture", "screenrecording", "--status"}, {}, false, 2000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &) mutable {
                       finish(makeOk("record", out.isEmpty() ? (rc == 0 ? "recording" : "idle") : out),
                              std::move(done));
                   });
        return;
    }
    if (low == "stop" || low == "off" || low == "end") {
        runCommand({"omarchy", "capture", "screenrecording", "--stop-recording"}, {}, false, 4000,
                   [this, done = std::move(done)](int rc, const QString &out, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("record", out.isEmpty() ? "Stopped screen recording" : out)
                                      : makeErr("record", err.isEmpty() ? "stop failed" : err),
                              std::move(done));
                   });
        return;
    }
    if (low == "start" || low == "on" || low == "fullscreen") {
        runCommand({"omarchy", "capture", "screenrecording", "--fullscreen", "--with-desktop-audio"}, {}, true, 3000,
                   [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("record", "Started fullscreen recording") : makeErr("record", err),
                              std::move(done));
                   });
        return;
    }
    finish(makeErr("record", "Supported record args: start, stop, status"), std::move(done));
}

void ActionRunner::handleShortcut(const QString &arg, Callback done) {
    const QString trimmed = arg.trimmed();
    const QString name = trimmed.toLower();
    if (name.isEmpty() || name == "list" || name.startsWith("list ")) {
        const QString filter = name.startsWith("list ") ? name.mid(5).trimmed() : QString();
        QJsonArray arr;
        for (auto it = m_shortcuts.constBegin(); it != m_shortcuts.constEnd(); ++it) {
            const QStringList &argv = it.value();
            QString appName = "System / Omarchy";
            if (argv.size() >= 3 && argv[0] == "@app") {
                appName = argv[1];
                if (m_appCatalog) {
                    if (auto found = m_appCatalog->findBestMatch(argv[1])) {
                        appName = found->name;
                    }
                }
            } else if (argv.value(0) == "wtype") {
                appName = "Active Window";
            } else {
                for (auto sit = m_skills.constBegin(); sit != m_skills.constEnd(); ++sit) {
                    if (sit.value().isCommandAllowed(argv)) {
                        appName = sit.value().app.isEmpty() ? sit.value().name : sit.value().app;
                        break;
                    }
                }
            }
            if (!filter.isEmpty() && !appName.toLower().contains(filter) && !it.key().contains(filter)) {
                continue;
            }
            arr.append(QJsonObject{
                {"name", it.key()},
                {"app", appName},
                {"command", formatShortcutDisplay(argv)},
            });
        }
        finish(makeOk("shortcut", QString("%1 shortcut(s)").arg(arr.size()), arr), std::move(done));
        return;
    }
    if (!m_shortcuts.contains(name) || m_shortcuts.value(name).isEmpty()) {
        const QString avail = m_shortcuts.isEmpty() ? QString("none") : m_shortcuts.keys().join(", ");
        finish(makeErr("shortcut", QString("Unknown shortcut '%1'. Available: %2").arg(name, avail)), std::move(done));
        return;
    }
    const QStringList argv = m_shortcuts.value(name);
    if (argv.size() >= 3 && argv[0] == "@app") {
        const QString targetApp = argv[1];
        const QStringList keyArgv = argv.mid(2);
        auto cb = std::make_shared<Callback>(std::move(done));
        handleLaunch(targetApp, [this, name, targetApp, keyArgv, cb](const ActionResult &launchRes) {
            if (!launchRes.ok) {
                finish(makeErr("shortcut", launchRes.message), std::move(*cb));
                return;
            }
            const int delayMs = m_commandHook ? 0 : 180;
            QTimer::singleShot(delayMs, this, [this, name, targetApp, keyArgv, cb]() {
                runCommand(keyArgv, {}, false, 3000,
                           [this, name, targetApp, cb](int rc, const QString &, const QString &err) {
                               finish(rc == 0 ? makeOk("shortcut", QString("Ran '%1' on %2").arg(name, targetApp))
                                              : makeErr("shortcut", err.isEmpty() ? "Shortcut command failed" : err),
                                      std::move(*cb));
                           });
            });
        });
        return;
    }
    const bool detached = (argv.value(0) != "wtype");
    runCommand(argv, {}, detached, 3000,
               [this, name, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk("shortcut", QString("Ran shortcut '%1'").arg(name))
                                  : makeErr("shortcut", err),
                          std::move(done));
               });
}

void ActionRunner::handleSkill(const QString &arg, Callback done) {
    const QString trimmed = arg.trimmed();
    if (trimmed.isEmpty() || trimmed.compare("list", Qt::CaseInsensitive) == 0) {
        QJsonArray arr;
        for (auto it = m_skills.constBegin(); it != m_skills.constEnd(); ++it) {
            arr.append(it.value().toSummaryJson());
        }
        finish(makeOk("skill", QString("%1 attached skill(s)").arg(m_skills.size()), arr), std::move(done));
        return;
    }

    auto findSkill = [&](const QString &query) -> const SkillProfile * {
        const QString q = query.trimmed().toLower();
        if (m_skills.contains(q)) {
            return &m_skills[q];
        }
        for (auto it = m_skills.constBegin(); it != m_skills.constEnd(); ++it) {
            if (it.value().name.compare(q, Qt::CaseInsensitive) == 0
                || it.value().app.compare(q, Qt::CaseInsensitive) == 0
                || it.value().app.toLower().contains(q)
                || it.value().name.toLower().contains(q)) {
                return &it.value();
            }
        }
        return nullptr;
    };

    const qsizetype sp1 = trimmed.indexOf(' ');
    const QString sub = (sp1 < 0 ? trimmed : trimmed.left(sp1)).toLower();
    const QString rest = (sp1 < 0 ? QString() : trimmed.mid(sp1 + 1).trimmed());

    if (sub == "read" || sub == "info" || sub == "help") {
        if (rest.isEmpty()) {
            finish(makeErr("skill", "Specify a skill name: read <skill> [filter]"), std::move(done));
            return;
        }
        const qsizetype sp2 = rest.indexOf(' ');
        const QString skillQuery = sp2 < 0 ? rest : rest.left(sp2);
        const QString filter = sp2 < 0 ? QString() : rest.mid(sp2 + 1).trimmed();
        const SkillProfile *skill = findSkill(skillQuery);
        if (!skill) {
            const QString avail = m_skills.isEmpty() ? QString("none") : m_skills.keys().join(", ");
            finish(makeErr("skill", QString("Unknown skill '%1'. Attached: %2").arg(skillQuery, avail), 404),
                   std::move(done));
            return;
        }
        finish(makeOk("skill", QString("Skill '%1' commands").arg(skill->name), skill->toCompactJson(filter, 22)),
               std::move(done));
        return;
    }

    if (sub == "run" || sub == "exec") {
        const qsizetype sp2 = rest.indexOf(' ');
        if (sp2 <= 0) {
            finish(makeErr("skill", "Usage: run <skill_name> <command...>"), std::move(done));
            return;
        }
        const QString skillQuery = rest.left(sp2).trimmed();
        const QString cmdLine = rest.mid(sp2 + 1).trimmed();
        const SkillProfile *skill = findSkill(skillQuery);
        if (!skill) {
            const QString avail = m_skills.isEmpty() ? QString("none") : m_skills.keys().join(", ");
            finish(makeErr("skill", QString("Unknown skill '%1'. Attached: %2").arg(skillQuery, avail), 404),
                   std::move(done));
            return;
        }
        const QStringList argv = QProcess::splitCommand(cmdLine);
        if (argv.isEmpty() || !skill->isCommandAllowed(argv)) {
            finish(makeErr("skill",
                           QString("Command not allowed by skill '%1'. Allowed prefixes: %2")
                               .arg(skill->name, skill->prefixes.join(", ")),
                           403),
                   std::move(done));
            return;
        }
        runCommand(argv, {}, false, 8000,
                   [this, skillName = skill->name, done = std::move(done)](int rc, const QString &out,
                                                                           const QString &err) mutable {
                       const QString cleanOut = out.trimmed().left(1800);
                       const QString cleanErr = err.trimmed().left(400);
                       if (rc != 0) {
                           finish(makeErr("skill",
                                          cleanErr.isEmpty()
                                              ? (cleanOut.isEmpty() ? QString("Skill command failed (exit %1)").arg(rc)
                                                                    : cleanOut)
                                              : cleanErr),
                                  std::move(done));
                           return;
                       }
                       QJsonParseError parseErr;
                       const QJsonDocument doc = QJsonDocument::fromJson(cleanOut.toUtf8(), &parseErr);
                       if (parseErr.error == QJsonParseError::NoError && !doc.isNull()) {
                           QJsonValue val = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
                           finish(makeOk("skill", QString("Ran %1 command").arg(skillName), val), std::move(done));
                       } else {
                           finish(makeOk("skill", cleanOut.isEmpty() ? QString("Ran %1 command").arg(skillName) : cleanOut),
                                  std::move(done));
                       }
                   });
        return;
    }

    // Convenience: if caller passed just "<skill_name>", return its compact cheat sheet.
    if (const SkillProfile *skill = findSkill(trimmed)) {
        finish(makeOk("skill", QString("Skill '%1' commands").arg(skill->name), skill->toCompactJson({}, 22)),
               std::move(done));
        return;
    }
    finish(makeErr("skill", "Use: list, read <skill> [filter], or run <skill> <command>"), std::move(done));
}

void ActionRunner::handlePower(const QString &action, Callback done) {
    if (action == "lock") {
        runCommand({"omarchy", "system", "lock"}, {}, true, 3000,
                   [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("lock", "Locked Omarchy desktop") : makeErr("lock", err),
                              std::move(done));
                   });
        return;
    }
    if (action == "wake") {
        runCommand({"omarchy", "system", "wake"}, {}, false, 3000,
                   [this, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                       finish(rc == 0 ? makeOk("wake", "Woke displays")
                                      : makeErr("wake", err.isEmpty() ? "wake failed" : err),
                              std::move(done));
                   });
        return;
    }
    if (!m_allowDestructive) {
        finish(makeErr(action, QString("'%1' is disabled (enable destructive power actions in config)").arg(action)),
               std::move(done));
        return;
    }
    runCommand({"omarchy", "system", action}, {}, true, 3000,
               [this, action, done = std::move(done)](int rc, const QString &, const QString &err) mutable {
                   finish(rc == 0 ? makeOk(action, "Triggered " + action) : makeErr(action, err), std::move(done));
               });
}
