#include "backend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTcpSocket>
#include <QUrl>
#include <algorithm>
#include <cstdio>

#include "theme.h"

namespace {

QStringList defaultCidrs() {
    return {"192.168.0.0/16", "10.0.0.0/8", "172.16.0.0/12", "127.0.0.1/8", "::1/128"};
}

QMap<QString, QStringList> defaultShortcuts() {
    return {
        {"focus", {"omarchy", "toggle", "notification", "silencing"}},
        {"bg_next", {"omarchy", "theme", "bg", "next"}},
        {"terminal", {"omarchy", "launch", "terminal"}},
        {"browser", {"omarchy", "launch", "browser"}},
    };
}

} // namespace

Backend::Backend(Theme *theme, const QString &configPath, const QString &hyprlandEvents, bool autoStart,
                 const QStringList &appSearchDirs, QObject *parent)
    : QObject(parent),
      m_theme(theme),
      m_configPath(configPath.isEmpty() ? defaultConfigPath() : configPath),
      m_hyprlandEventsPath(hyprlandEvents.isNull() ? defaultHyprlandEventsPath() : hyprlandEvents),
      m_lanIp(detectLanIp()),
      m_allowedCidrs(defaultCidrs()),
      m_deckDefault(ActionRunner::defaultDeckTiles()),
      m_deckContexts(ActionRunner::defaultDeckContexts()),
      m_appCatalog(appSearchDirs, this),
      m_runner(this),
      m_server(
          &m_runner,
          [this]() { return currentContext(); },
          [this]() { return ActionRunner::buildDeckJson(currentContext(), m_deckDefault, m_deckContexts); },
          this) {
    m_runner.setAppCatalog(&m_appCatalog);
    connect(&m_appCatalog, &AppCatalog::changed, this, &Backend::installedAppsChanged);
    connect(this, &Backend::shortcutsChanged, this, &Backend::profilesChanged);
    connect(this, &Backend::skillsChanged, this, &Backend::profilesChanged);
    connect(this, &Backend::installedAppsChanged, this, &Backend::profilesChanged);
    m_bannerTimer.setSingleShot(true);
    connect(&m_bannerTimer, &QTimer::timeout, this, [this]() {
        m_banner.clear();
        emit bannerChanged();
    });

    connect(&m_server, &BridgeServer::runningChanged, this, &Backend::runningChanged);
    connect(&m_server, &BridgeServer::requestLogged, this,
            [this](const QString &ip, const QString &action, const QString &arg, bool ok, const QString &message) {
                fprintf(stdout, "[puck] %s %s \"%s\" -> %s: %s\n",
                        ip.toUtf8().constData(),
                        action.toUtf8().constData(),
                        arg.toUtf8().constData(),
                        ok ? "OK" : "ERR",
                        message.toUtf8().constData());
                fflush(stdout);
                recordActivity(ip, action, arg, ok, message);
            });

    loadConfig();
    m_availableSkills = SkillCatalog::discover();
    m_server.setSecret(m_secret);
    m_server.setAllowedCidrs(m_allowedCidrs);
    m_server.setMachineName(m_machineName);

    m_configDebounce.setSingleShot(true);
    m_configDebounce.setInterval(120);
    connect(&m_configDebounce, &QTimer::timeout, this, [this]() {
        QFile f(m_configPath);
        if (!f.open(QIODevice::ReadOnly)) {
            watchConfigFile();
            return;
        }
        const QByteArray current = f.readAll();
        if (current == m_lastConfigPayload) {
            watchConfigFile();
            return;
        }
        loadConfig();
        m_server.setSecret(m_secret);
        m_server.setAllowedCidrs(m_allowedCidrs);
        m_server.setMachineName(m_machineName);
        if (m_server.isListening()) {
            m_server.sendBeaconNow();
        }
        watchConfigFile();
        emit configChanged();
        emit shortcutsChanged();
        emit skillsChanged();
        emit installedAppsChanged();
    });
    connect(&m_configWatcher, &QFileSystemWatcher::fileChanged, this, [this]() { m_configDebounce.start(); });
    connect(&m_configWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() { m_configDebounce.start(); });
    watchConfigFile();

    connect(&m_hyprSocket, &QLocalSocket::readyRead, this, [this]() {
        m_hyprBuffer.append(m_hyprSocket.readAll());
        while (true) {
            const qsizetype nl = m_hyprBuffer.indexOf('\n');
            if (nl < 0) {
                break;
            }
            const QString line = QString::fromUtf8(m_hyprBuffer.left(nl)).trimmed();
            m_hyprBuffer.remove(0, nl + 1);
            if (!line.isEmpty()) {
                handleHyprlandLine(line);
            }
        }
    });
    m_hyprReconnect.setSingleShot(true);
    connect(&m_hyprReconnect, &QTimer::timeout, this, &Backend::connectHyprlandEvents);
    connect(&m_hyprSocket, &QLocalSocket::disconnected, this, [this]() {
        if (!m_hyprlandEventsPath.isEmpty()) {
            m_hyprReconnect.start(3000);
        }
    });
    connect(&m_hyprSocket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (!m_hyprlandEventsPath.isEmpty()) {
            m_hyprReconnect.start(3000);
        }
    });
    if (!m_hyprlandEventsPath.isEmpty()) {
        connectHyprlandEvents();
    }

    if (autoStart) {
        startServer();
    }
}

Backend::~Backend() {
    m_hyprReconnect.stop();
    m_hyprSocket.abort();
    m_server.stop();
}

QString Backend::defaultConfigPath() {
    const QString env = qEnvironmentVariable("PUCK_CONFIG");
    if (!env.isEmpty()) {
        return env;
    }
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/puck/config.json";
}

QString Backend::defaultHyprlandEventsPath() {
    const QString sig = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (sig.isEmpty() || runtime.isEmpty()) {
        return {};
    }
    return runtime + "/hypr/" + sig + "/.socket2.sock";
}

QString Backend::generateSecret() {
    QByteArray raw(24, '\0');
    auto *rng = QRandomGenerator::system();
    for (int i = 0; i < raw.size(); i += 4) {
        const quint32 word = rng->generate();
        raw[i] = static_cast<char>(word & 0xFF);
        raw[i + 1] = static_cast<char>((word >> 8) & 0xFF);
        raw[i + 2] = static_cast<char>((word >> 16) & 0xFF);
        raw[i + 3] = static_cast<char>((word >> 24) & 0xFF);
    }
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString Backend::detectLanIp() {
    const auto interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &iface : interfaces) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning)
            || flags.testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }
        const QString name = iface.name().toLower();
        if (name.startsWith("docker") || name.startsWith("br-") || name.startsWith("veth") || name.startsWith("virbr")
            || name.startsWith("tailscale") || name.startsWith("wg") || name.startsWith("tun") || name.startsWith("zt")
            || !flags.testFlag(QNetworkInterface::CanBroadcast)) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol && !ip.isLoopback()) {
                return ip.toString();
            }
        }
    }
    return "127.0.0.1";
}

QString Backend::machineName() const {
    return m_machineName.isEmpty() ? QSysInfo::machineHostName() : m_machineName;
}

QString Backend::bridgeUrl() const {
    return QString("http://%1:%2/action").arg(m_lanIp).arg(port());
}

QString Backend::maskedSecret() const {
    if (m_secret.size() <= 8) {
        return QString(m_secret.size(), QChar(0x2022));
    }
    return m_secret.left(4) + "••••••••" + m_secret.right(4);
}

bool Backend::serviceInstalled() const {
    const QString unit = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                         + "/systemd/user/puck.service";
    return QFile::exists(unit);
}

QString Backend::resolveShortcutApp(const QStringList &argv) const {
    if (argv.isEmpty()) {
        return "Custom";
    }
    if (argv.size() >= 3 && argv[0] == "@app") {
        const QString stem = argv[1];
        if (auto found = m_appCatalog.findBestMatch(stem)) {
            return found->name;
        }
        return stem.isEmpty() ? QString("Active Window") : stem.left(1).toUpper() + stem.mid(1);
    }
    if (argv[0] == "wtype") {
        return "Active Window";
    }
    if (argv[0] == "omarchy") {
        return "Omarchy";
    }
    const auto attached = m_runner.skills();
    for (auto it = attached.constBegin(); it != attached.constEnd(); ++it) {
        if (it.value().isCommandAllowed(argv)) {
            return it.value().app.isEmpty() ? it.value().name : it.value().app;
        }
    }
    for (const SkillProfile &sp : m_availableSkills) {
        if (sp.isCommandAllowed(argv)) {
            return sp.app.isEmpty() ? sp.name : sp.app;
        }
    }
    if (auto found = m_appCatalog.findBestMatch(argv[0])) {
        return found->name;
    }
    return "Custom";
}

QVariantList Backend::shortcuts() const {
    QVariantList list;
    const auto map = m_runner.shortcuts();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const QStringList &argv = it.value();
        const QString appName = resolveShortcutApp(argv);
        QString rawApp;
        QStringList cleanArgv = argv;
        if (cleanArgv.size() >= 3 && cleanArgv[0] == "@app") {
            rawApp = cleanArgv[1];
            cleanArgv = cleanArgv.mid(2);
        }
        const bool isHk = !cleanArgv.isEmpty() && cleanArgv.first() == "wtype";
        const QString shortDisp = ActionRunner::formatShortcutDisplay(cleanArgv);
        QString combo;
        if (isHk) {
            combo = shortDisp;
            combo.replace(" + ", "+");
        }
        QVariantMap item;
        item["name"] = it.key();
        item["app"] = appName;
        item["rawApp"] = rawApp;
        item["command"] = ActionRunner::formatShortcutDisplay(argv);
        item["shortCommand"] = shortDisp;
        item["rawCommand"] = cleanArgv.join(' ');
        item["combo"] = combo;
        item["isHotkey"] = isHk;
        list.append(item);
    }
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        const auto ma = a.toMap();
        const auto mb = b.toMap();
        const int cmp = ma.value("app").toString().compare(mb.value("app").toString(), Qt::CaseInsensitive);
        if (cmp != 0) return cmp < 0;
        return ma.value("name").toString().compare(mb.value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    return list;
}

QVariantList Backend::appProfiles() const {
    QMap<QString, QVariantList> grouped;
    QMap<QString, SkillProfile> attachedByApp;

    for (const QVariant &v : shortcuts()) {
        const QVariantMap item = v.toMap();
        grouped[item.value("app").toString()].append(item);
    }

    // Ensure EVERY attached skill gets an App Profile even if it has 0 manual shortcuts yet,
    // merging into an existing app group if the skill governs its commands (e.g. omarchy -> Omarchy).
    const auto attached = m_runner.skills();
    for (auto it = attached.constBegin(); it != attached.constEnd(); ++it) {
        const SkillProfile &sp = it.value();
        QString appTitle = sp.app.isEmpty() ? sp.name : sp.app;
        if (sp.name == "omarchy" && (appTitle == "Omarchy Skill" || grouped.contains("Omarchy"))) {
            appTitle = "Omarchy";
        }
        attachedByApp.insert(appTitle, sp);
        if (!grouped.contains(appTitle)) {
            grouped.insert(appTitle, QVariantList{});
        }
    }

    QStringList keys = grouped.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });

    QVariantList out;
    for (const QString &app : keys) {
        QVariantMap profile;
        profile["app"] = app;
        profile["shortcutCount"] = static_cast<int>(grouped[app].size());
        profile["shortcuts"] = grouped[app];

        if (attachedByApp.contains(app)) {
            const SkillProfile &sp = attachedByApp[app];
            QVariantList cmds;
            for (const SkillCommand &sc : sp.commands) {
                cmds.append(QVariantMap{{"cmd", sc.cmd}, {"desc", sc.desc}});
            }
            profile["skillFound"] = true;
            profile["skillAttached"] = true;
            profile["skillName"] = sp.name;
            profile["skillPath"] = sp.path;
            profile["skillPrefixes"] = sp.prefixes.join(", ");
            profile["skillDescription"] = sp.description;
            profile["skillCommands"] = static_cast<int>(sp.commands.size());
            profile["skillCommandList"] = cmds;
        } else {
            const QVariantMap sk = findSkillForApp(app, app);
            profile["skillFound"] = sk.value("found").toBool();
            profile["skillAttached"] = sk.value("attached").toBool();
            profile["skillName"] = sk.value("name").toString();
            profile["skillPath"] = sk.value("path").toString();
            profile["skillPrefixes"] = sk.value("prefixes").toString();
            profile["skillDescription"] = QString();
            profile["skillCommands"] = sk.value("commandCount").toInt();
            profile["skillCommandList"] = QVariantList{};
        }
        out.append(profile);
    }
    return out;
}

QStringList Backend::shortcutApps() const {
    QSet<QString> apps;
    for (const QVariant &v : shortcuts()) {
        apps.insert(v.toMap().value("app").toString());
    }
    QStringList sorted = apps.values();
    std::sort(sorted.begin(), sorted.end(), [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return sorted;
}

QVariantList Backend::shortcutGroups(const QString &appFilter) const {
    const QString filt = appFilter.trimmed();
    QMap<QString, QVariantList> grouped;
    for (const QVariant &v : shortcuts()) {
        const QVariantMap item = v.toMap();
        const QString app = item.value("app").toString();
        if (!filt.isEmpty() && app.compare(filt, Qt::CaseInsensitive) != 0) {
            continue;
        }
        grouped[app].append(item);
    }
    QStringList keys = grouped.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const QString &app : keys) {
        const QVariantMap sk = findSkillForApp(app, app);
        out.append(QVariantMap{
            {"app", app},
            {"count", static_cast<int>(grouped[app].size())},
            {"items", grouped[app]},
            {"skillFound", sk.value("found").toBool()},
            {"skillAttached", sk.value("attached").toBool()},
            {"skillName", sk.value("name").toString()},
            {"skillPath", sk.value("path").toString()},
            {"skillCommands", sk.value("commandCount").toInt()},
        });
    }
    return out;
}

QVariantList Backend::installedApps() const {
    QVariantList out;
    out.append(QVariantMap{{"id", ""}, {"name", "Active Window (Any App)"}, {"category", "any"}});
    out.append(QVariantMap{{"id", "system"}, {"name", "System / Omarchy"}, {"category", "system"}});

    auto classify = [](const DesktopApp &app) -> QString {
        const QString h = (app.stem + " " + app.name + " " + app.wmClass + " " + app.genericName).toLower();
        if (h.contains("chrom") || h.contains("brave") || h.contains("firefox") || h.contains("zen")
            || h.contains("vivaldi") || h.contains("helium") || h.contains("browser") || h.contains("epiphany")) {
            return "browser";
        }
        if (h.contains("ghostty") || h.contains("alacritty") || h.contains("kitty") || h.contains("foot")
            || h.contains("wezterm") || h.contains("konsole") || h.contains("terminal")) {
            return "terminal";
        }
        if (h.contains("vscode") || h.contains("code") || h.contains("cursor") || h.contains("zed")
            || h.contains("nvim") || h.contains("neovim") || h.contains("helix") || h.contains("sublime")
            || h.contains("antigravity") || h.contains("windsurf")) {
            return "editor";
        }
        if (h.contains("discord") || h.contains("vesktop") || h.contains("slack") || h.contains("telegram")
            || h.contains("signal") || h.contains("zoom") || h.contains("teams") || h.contains("meet")) {
            return "chat";
        }
        if (h.contains("spotify") || h.contains("vlc") || h.contains("mpv") || h.contains("music")
            || h.contains("amberol") || h.contains("rhythmbox")) {
            return "media";
        }
        if (h.contains("obs") || h.contains("obsproject")) {
            return "obs";
        }
        if (h.contains("nautilus") || h.contains("thunar") || h.contains("dolphin") || h.contains("files")
            || h.contains("yazi")) {
            return "files";
        }
        return "generic";
    };

    // Track which skills are already covered by an installed .desktop app so we never show duplicates.
    QSet<QString> coveredSkills;
    QList<DesktopApp> sorted = m_appCatalog.apps();
    std::sort(sorted.begin(), sorted.end(), [](const DesktopApp &a, const DesktopApp &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    QVariantList skillDesktopEntries;
    QVariantList regularDesktopEntries;
    QSet<QString> seenNames;
    for (const DesktopApp &app : sorted) {
        const QString normName = app.name.trimmed();
        if (normName.isEmpty() || seenNames.contains(normName.toLower())) {
            continue;
        }
        seenNames.insert(normName.toLower());
        const QVariantMap sk = findSkillForApp(app.stem, normName);
        const bool hasSkill = sk.value("found").toBool();
        QVariantMap item{
            {"id", app.stem},
            {"name", hasSkill ? QString("%1 (Skill)").arg(normName) : normName},
            {"category", classify(app)},
            {"skillName", hasSkill ? sk.value("name").toString() : QString()},
        };
        if (hasSkill) {
            coveredSkills.insert(sk.value("name").toString());
            skillDesktopEntries.append(item);
        } else {
            regularDesktopEntries.append(item);
        }
    }

    // Put skill-backed apps & shell plugins (e.g. Uber Notebook, Uber TV) right after System so they're easy to find.
    for (const QVariant &entry : skillDesktopEntries) {
        out.append(entry);
    }
    QSet<QString> seenSkills;
    const auto skills = m_runner.skills();
    for (auto it = skills.constBegin(); it != skills.constEnd(); ++it) {
        const SkillProfile &sp = it.value();
        if (coveredSkills.contains(sp.name) || seenSkills.contains(sp.name)) continue;
        seenSkills.insert(sp.name);
        const QString disp = sp.app.isEmpty() ? sp.name : QString("%1 (Skill)").arg(sp.app);
        out.append(QVariantMap{
            {"id", "skill:" + sp.name},
            {"name", disp},
            {"category", "skill:" + sp.name},
            {"skillName", sp.name},
        });
    }
    for (const SkillProfile &sp : m_availableSkills) {
        if (coveredSkills.contains(sp.name) || seenSkills.contains(sp.name)
            || sp.prefixes.isEmpty() || sp.commands.isEmpty()) {
            continue;
        }
        seenSkills.insert(sp.name);
        const QString disp = sp.app.isEmpty() ? sp.name : QString("%1 (Skill)").arg(sp.app);
        out.append(QVariantMap{
            {"id", "skill:" + sp.name},
            {"name", disp},
            {"category", "skill:" + sp.name},
            {"skillName", sp.name},
        });
    }
    for (const QVariant &entry : regularDesktopEntries) {
        out.append(entry);
    }
    return out;
}

QVariantList Backend::presetsForApp(const QString &category, const QString &skillName) const {
    auto keyPreset = [](const QString &slug, const QString &label, const QString &combo) {
        QString display;
        ActionRunner::buildHotkeyCommand(combo, &display);
        return QVariantMap{
            {"slug", slug}, {"label", label}, {"combo", combo},
            {"badge", display.isEmpty() ? combo : display}, {"command", ""}, {"isCommand", false},
        };
    };
    auto cmdPreset = [](const QString &slug, const QString &label, const QString &cmd, const QString &badge) {
        return QVariantMap{
            {"slug", slug}, {"label", label}, {"combo", ""},
            {"badge", badge}, {"command", cmd}, {"isCommand", true},
        };
    };

    const QString cat = category.trimmed().toLower();
    const QString resolvedSkill = !skillName.trimmed().isEmpty()
        ? skillName.trimmed().toLower()
        : (cat.startsWith("skill:") ? cat.mid(6) : QString());
    if (!resolvedSkill.isEmpty()) {
        const auto skills = m_runner.skills();
        const SkillProfile *spPtr = nullptr;
        const auto skIt = skills.constFind(resolvedSkill);
        if (skIt != skills.constEnd()) {
            spPtr = &skIt.value();
        } else {
            for (const SkillProfile &cand : m_availableSkills) {
                if (cand.name == resolvedSkill) {
                    spPtr = &cand;
                    break;
                }
            }
        }
        if (spPtr) {
            const SkillProfile &sp = *spPtr;
            QVariantList list;
            for (const SkillCommand &sc : sp.commands) {
                if (list.size() >= 10) break;
                if (sc.cmd.contains('<') || sc.cmd.contains('[')) continue;
                const QStringList toks = QProcess::splitCommand(sc.cmd);
                QString slug = toks.isEmpty() ? sp.name : toks.last().toLower();
                slug.replace(QRegularExpression("[^a-z0-9_-]"), "_");
                if (slug.size() < 2) slug = sp.name + "_" + slug;
                QString label = sc.desc.isEmpty() ? sc.cmd : sc.desc.left(28);
                list.append(cmdPreset(slug.left(28), label, sc.cmd, sp.name));
            }
            if (!list.isEmpty()) return list;
        }
    }
    if (cat == "browser") {
        return {
            keyPreset("new_tab", "New Tab", "Ctrl+T"),
            keyPreset("close_tab", "Close Tab", "Ctrl+W"),
            keyPreset("reopen_tab", "Reopen Tab", "Ctrl+Shift+T"),
            keyPreset("next_tab", "Next Tab", "Ctrl+Tab"),
            keyPreset("prev_tab", "Prev Tab", "Ctrl+Shift+Tab"),
            keyPreset("address_bar", "Address Bar", "Ctrl+L"),
            keyPreset("reload", "Reload", "Ctrl+R"),
            keyPreset("go_back", "Back", "Alt+Left"),
            keyPreset("find_page", "Find", "Ctrl+F"),
            keyPreset("incognito", "Incognito", "Ctrl+Shift+N"),
        };
    }
    if (cat == "terminal") {
        return {
            keyPreset("term_new_tab", "New Tab", "Ctrl+Shift+T"),
            keyPreset("term_close_tab", "Close Tab", "Ctrl+Shift+W"),
            keyPreset("term_split", "Split Pane", "Ctrl+Shift+O"),
            keyPreset("term_clear", "Clear", "Ctrl+L"),
            keyPreset("term_copy", "Copy", "Ctrl+Shift+C"),
            keyPreset("term_paste", "Paste", "Ctrl+Shift+V"),
            keyPreset("term_stop", "Stop Process", "Ctrl+C"),
            keyPreset("term_zoom_in", "Zoom In", "Ctrl+="),
        };
    }
    if (cat == "editor") {
        return {
            keyPreset("cmd_palette", "Command Palette", "Ctrl+Shift+P"),
            keyPreset("quick_open", "Quick Open", "Ctrl+P"),
            keyPreset("save_file", "Save", "Ctrl+S"),
            keyPreset("toggle_term", "Toggle Terminal", "Ctrl+`"),
            keyPreset("toggle_sidebar", "Toggle Sidebar", "Ctrl+B"),
            keyPreset("search_files", "Find in Files", "Ctrl+Shift+F"),
            keyPreset("format_doc", "Format", "Ctrl+Shift+I"),
            keyPreset("close_editor", "Close Tab", "Ctrl+W"),
        };
    }
    if (cat == "chat") {
        return {
            keyPreset("toggle_mute", "Toggle Mute", "Ctrl+Shift+M"),
            keyPreset("toggle_deafen", "Toggle Deafen", "Ctrl+Shift+D"),
            keyPreset("quick_switch", "Quick Switcher", "Ctrl+K"),
            keyPreset("chat_search", "Search", "Ctrl+F"),
            keyPreset("mark_read", "Mark Read", "Shift+Esc"),
            keyPreset("next_unread", "Next Unread", "Alt+Shift+Down"),
        };
    }
    if (cat == "media") {
        return {
            keyPreset("play_pause", "Play / Pause", "Space"),
            keyPreset("next_track", "Next Track", "Ctrl+Right"),
            keyPreset("prev_track", "Previous Track", "Ctrl+Left"),
            keyPreset("media_search", "Search", "Ctrl+K"),
            keyPreset("media_vol_up", "Volume Up", "Ctrl+Up"),
            keyPreset("media_vol_down", "Volume Down", "Ctrl+Down"),
        };
    }
    if (cat == "obs") {
        return {
            keyPreset("obs_record", "Start / Stop Rec", "Ctrl+Shift+R"),
            keyPreset("obs_stream", "Start / Stop Stream", "Ctrl+Shift+S"),
            keyPreset("obs_pause", "Pause Rec", "Ctrl+Shift+P"),
            keyPreset("obs_studio", "Studio Mode", "Ctrl+Shift+M"),
        };
    }
    if (cat == "files") {
        return {
            keyPreset("new_folder", "New Folder", "Ctrl+Shift+N"),
            keyPreset("new_window", "New Window", "Ctrl+N"),
            keyPreset("find_files", "Search", "Ctrl+F"),
            keyPreset("show_hidden", "Show Hidden", "Ctrl+H"),
            keyPreset("files_back", "Back", "Alt+Left"),
            keyPreset("files_path", "Location Bar", "Ctrl+L"),
        };
    }
    if (cat == "system") {
        return {
            cmdPreset("dnd", "Toggle DND", "omarchy toggle notification silencing", "Omarchy"),
            cmdPreset("nightlight", "Toggle Nightlight", "omarchy toggle nightlight", "Omarchy"),
            cmdPreset("bg_next", "Next Wallpaper", "omarchy theme bg next", "Omarchy"),
            cmdPreset("terminal", "Launch Terminal", "omarchy launch terminal", "Omarchy"),
            cmdPreset("browser", "Launch Browser", "omarchy launch browser", "Omarchy"),
            cmdPreset("screenshot", "Screenshot", "omarchy screenshot", "Omarchy"),
        };
    }
    return {
        keyPreset("save", "Save", "Ctrl+S"),
        keyPreset("undo", "Undo", "Ctrl+Z"),
        keyPreset("find", "Find", "Ctrl+F"),
        keyPreset("new_item", "New", "Ctrl+N"),
        keyPreset("close_win", "Close", "Ctrl+W"),
        keyPreset("copy", "Copy", "Ctrl+C"),
        keyPreset("paste", "Paste", "Ctrl+V"),
        keyPreset("fullscreen", "Fullscreen", "F11"),
    };
}

void Backend::loadConfig() {
    QFile file(m_configPath);
    if (!file.exists()) {
        m_secret = generateSecret();
        m_runner.setShortcuts(defaultShortcuts());
        saveConfig();
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        m_secret = generateSecret();
        m_runner.setShortcuts(defaultShortcuts());
        return;
    }
    m_lastConfigPayload = file.readAll();
    const QJsonObject root = QJsonDocument::fromJson(m_lastConfigPayload).object();
    if (const QString h = root.value("host").toString().trimmed(); !h.isEmpty()) {
        m_host = h;
    }
    if (const int p = root.value("port").toInt(0); p >= 0 && p <= 65535) {
        m_port = p;
    }
    m_secret = root.value("secret").toString().trimmed();
    if (m_secret.isEmpty()) {
        m_secret = generateSecret();
    }
    m_machineName = root.value("name").toString().trimmed().left(28);
    m_puckIp = root.value("puck_ip").toString().trimmed();
    m_runner.setAllowDestructive(root.value("allow_destructive").toBool(false));
    m_runner.setNotifyOnAction(root.value("notify_on_action").toBool(false));

    if (root.contains("allowed_cidrs") && root.value("allowed_cidrs").isArray()) {
        QStringList cidrs;
        for (const auto &v : root.value("allowed_cidrs").toArray()) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty()) {
                cidrs << s;
            }
        }
        m_allowedCidrs = cidrs;
    }

    if (root.contains("shortcuts") && root.value("shortcuts").isObject()) {
        QMap<QString, QStringList> map;
        const auto scObj = root.value("shortcuts").toObject();
        for (auto it = scObj.constBegin(); it != scObj.constEnd(); ++it) {
            QStringList argv;
            for (const auto &tok : it.value().toArray()) {
                argv << tok.toString();
            }
            if (!it.key().trimmed().isEmpty() && !argv.isEmpty()) {
                map.insert(it.key().trimmed().toLower(), argv);
            }
        }
        m_runner.setShortcuts(map);
    } else {
        m_runner.setShortcuts(defaultShortcuts());
    }

    QMap<QString, SkillProfile> skills;
    for (const QJsonValue &sv : root.value("skills").toArray()) {
        if (auto parsed = SkillProfile::fromConfigJson(sv.toObject())) {
            skills.insert(parsed->name, *parsed);
        }
    }
    m_runner.setSkills(skills);
}

bool Backend::saveConfig() {
    const QFileInfo info(m_configPath);
    QDir().mkpath(info.absolutePath());

    QJsonObject root;
    root["host"] = m_host;
    root["port"] = m_port;
    root["secret"] = m_secret;
    root["name"] = m_machineName;
    root["puck_ip"] = m_puckIp;
    root["allow_destructive"] = m_runner.allowDestructive();
    root["notify_on_action"] = m_runner.notifyOnAction();
    root["allowed_cidrs"] = QJsonArray::fromStringList(m_allowedCidrs);

    QJsonObject scObj;
    const auto map = m_runner.shortcuts();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        scObj[it.key()] = QJsonArray::fromStringList(it.value());
    }
    root["shortcuts"] = scObj;

    QJsonArray skillsArr;
    const auto skillsMap = m_runner.skills();
    for (auto it = skillsMap.constBegin(); it != skillsMap.constEnd(); ++it) {
        skillsArr.append(it.value().toConfigJson());
    }
    root["skills"] = skillsArr;

    // Atomic save via QSaveFile so a failed write never truncates config.json.
    QSaveFile out(m_configPath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (out.write(payload) != payload.size()) {
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        return false;
    }
    m_lastConfigPayload = payload;
    QFile::setPermissions(m_configPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    watchConfigFile();
    return true;
}

void Backend::watchConfigFile() {
    if (!m_configWatcher.files().isEmpty()) {
        m_configWatcher.removePaths(m_configWatcher.files());
    }
    if (!m_configWatcher.directories().isEmpty()) {
        m_configWatcher.removePaths(m_configWatcher.directories());
    }
    const QFileInfo fi(m_configPath);
    if (fi.exists()) {
        m_configWatcher.addPath(fi.absoluteFilePath());
    }
    if (fi.dir().exists()) {
        m_configWatcher.addPath(fi.absolutePath());
    }
}

void Backend::probeExternalBridge(int portToCheck) {
    if (portToCheck <= 0) {
        return;
    }
    auto *sock = new QTcpSocket(this);
    auto buf = std::make_shared<QByteArray>();
    auto *timer = new QTimer(sock);
    timer->setSingleShot(true);
    auto settled = std::make_shared<bool>(false);

    auto finishProbe = [this, sock, timer, settled](bool isPuckBridge) {
        if (*settled) {
            return;
        }
        *settled = true;
        timer->stop();
        sock->abort();
        sock->deleteLater();
        if (isPuckBridge) {
            m_externalRunning = true;
            if (!m_statusError.isEmpty()) {
                m_statusError.clear();
                emit statusErrorChanged();
            }
            emit runningChanged();
            emit configChanged();
        }
    };

    connect(timer, &QTimer::timeout, sock, [finishProbe]() { finishProbe(false); });
    connect(sock, &QTcpSocket::errorOccurred, sock, [finishProbe](QAbstractSocket::SocketError) { finishProbe(false); });
    connect(sock, &QTcpSocket::connected, sock, [sock]() {
        sock->write("GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        sock->flush();
    });
    connect(sock, &QTcpSocket::readyRead, sock, [sock, buf, finishProbe]() {
        buf->append(sock->readAll());
        const qsizetype sep = buf->indexOf("\r\n\r\n");
        if (sep < 0) {
            return;
        }
        const auto obj = QJsonDocument::fromJson(buf->mid(sep + 4)).object();
        if (obj.value("ok").toBool() && obj.value("service").toString() == "puck") {
            finishProbe(true);
        }
    });
    connect(sock, &QTcpSocket::disconnected, sock, [buf, finishProbe]() {
        const qsizetype sep = buf->indexOf("\r\n\r\n");
        const auto obj = sep >= 0 ? QJsonDocument::fromJson(buf->mid(sep + 4)).object() : QJsonObject{};
        finishProbe(obj.value("ok").toBool() && obj.value("service").toString() == "puck");
    });

    timer->start(1200);
    sock->connectToHost(QHostAddress::LocalHost, static_cast<quint16>(portToCheck));
}

DesktopContext Backend::currentContext() const {
    DesktopContext ctx;
    ctx.windowClass = m_activeWindowClass;
    ctx.windowTitle = m_activeWindowTitle;
    ctx.workspace = m_activeWorkspace;
    if (m_theme) {
        ctx.themeName = m_theme->light() ? "light" : "dark";
        QJsonObject colors;
        colors["accent"] = m_theme->accent().name();
        colors["background"] = m_theme->background().name();
        colors["foreground"] = m_theme->foreground().name();
        const auto all = m_theme->colors();
        for (const char *rawKey : {"red", "green", "blue", "yellow", "selection", "muted"}) {
            const QString k = QString::fromLatin1(rawKey);
            if (all.contains(k)) {
                colors[k] = all.value(k).value<QColor>().name();
            }
        }
        ctx.themeColors = colors;
    }
    return ctx;
}

bool Backend::startServer(const QString &hostOverride, int portOverride) {
    if (!hostOverride.isEmpty()) {
        m_bindHost = hostOverride;
    }
    if (portOverride >= 0) {
        m_bindPort = portOverride;
    }
    const QString h = !m_bindHost.isEmpty() ? m_bindHost : m_host;
    const int p = m_bindPort >= 0 ? m_bindPort : m_port;
    QHostAddress addr(h);
    if (addr.isNull()) {
        addr = QHostAddress::AnyIPv4;
    }
    QString err;
    if (!m_server.start(addr, static_cast<quint16>(p), &err)) {
        m_statusError = err;
        emit statusErrorChanged();
        if (p > 0) {
            probeExternalBridge(p);
        }
        return false;
    }
    if (m_externalRunning) {
        m_externalRunning = false;
        emit runningChanged();
    }
    if (!m_statusError.isEmpty()) {
        m_statusError.clear();
        emit statusErrorChanged();
    }
    emit configChanged();
    return true;
}

void Backend::stopServer() {
    if (m_server.isListening()) {
        m_server.stop();
        return;
    }
    if (m_externalRunning) {
        auto *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc](int, QProcess::ExitStatus) {
                    proc->deleteLater();
                    m_externalRunning = false;
                    emit runningChanged();
                });
        proc->start("systemctl", {"--user", "stop", "puck.service"});
    }
}

void Backend::toggleServer() {
    if (running()) {
        stopServer();
    } else if (serviceInstalled() && m_bindPort < 0) {
        restartBridge();
    } else {
        startServer();
    }
}

void Backend::restartBridge() {
    if (m_externalRunning || (serviceInstalled() && m_bindPort < 0)) {
        if (m_server.isListening()) {
            m_server.stop();
        }
        auto *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc](int exitCode, QProcess::ExitStatus) {
                    proc->deleteLater();
                    if (exitCode == 0) {
                        setBanner("bridge_restarted");
                        QTimer::singleShot(450, this, [this]() { probeExternalBridge(m_port); });
                    } else {
                        m_externalRunning = false;
                        emit runningChanged();
                        startServer();
                    }
                });
        proc->start("systemctl", {"--user", "restart", "puck.service"});
        return;
    }

    stopServer();
    if (startServer()) {
        setBanner("bridge_restarted");
    }
}

void Backend::rotateSecret() {
    m_secret = generateSecret();
    m_server.setSecret(m_secret);
    saveConfig();
    emit configChanged();
    setBanner("secret_rotated");
}

void Backend::copyUrl() {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(bridgeUrl());
    }
    setBanner("url_copied");
}

void Backend::copySecret() {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(m_secret);
    }
    setBanner("secret_copied");
}

void Backend::copyFirewallRule() {
    const QString cmd = QString("sudo ufw allow from 192.168.0.0/16 to any port %1 proto tcp comment 'Puck OS bridge'")
                            .arg(port());
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(cmd);
    }
    setBanner("firewall_copied");
}

void Backend::runAction(const QString &action, const QString &arg) {
    m_runner.dispatch(action, arg, currentContext(), [this, action, arg](const ActionResult &res) {
        recordActivity("local", action, arg, res.ok, res.message);
    });
}

QString Backend::saveShortcut(const QString &oldName, const QString &name, bool isHotkey, const QString &combo,
                              const QString &commandLine, const QString &targetApp) {
    QString key = name.trimmed().toLower();
    key.replace(QRegularExpression("\\s+"), "_");
    static const QRegularExpression nameRe("^[a-z0-9_-]{1,32}$");
    if (key.isEmpty()) {
        return "Enter a shortcut name";
    }
    if (!nameRe.match(key).hasMatch()) {
        return "Use letters, numbers, spaces, - or _ in the name";
    }

    QStringList argv;
    if (isHotkey) {
        argv = ActionRunner::buildHotkeyCommand(combo);
        if (argv.isEmpty()) {
            return "Choose a key (e.g. T, M, Enter, F5)";
        }
        const QString cleanApp = targetApp.trimmed();
        if (!cleanApp.isEmpty() && cleanApp != "system" && !cleanApp.startsWith("skill:")) {
            argv.prepend(cleanApp);
            argv.prepend("@app");
        }
    } else {
        argv = QProcess::splitCommand(commandLine.trimmed());
        if (argv.isEmpty()) {
            return "Enter a command to run";
        }
    }

    auto map = m_runner.shortcuts();
    const QString oldKey = oldName.trimmed().toLower();
    if (!oldKey.isEmpty() && oldKey != key) {
        map.remove(oldKey);
    }
    map.insert(key, argv);
    m_runner.setShortcuts(map);
    if (!saveConfig()) {
        return "Could not save config.json";
    }
    emit shortcutsChanged();
    setBanner("shortcut_saved");
    return {};
}

bool Backend::addShortcut(const QString &name, const QString &commandLine) {
    return saveShortcut({}, name, false, {}, commandLine, {}).isEmpty();
}

bool Backend::addHotkeyShortcut(const QString &name, const QString &combo, const QString &targetApp) {
    return saveShortcut({}, name, true, combo, {}, targetApp).isEmpty();
}

bool Backend::removeShortcut(const QString &name) {
    const QString key = name.trimmed().toLower();
    auto map = m_runner.shortcuts();
    if (!map.remove(key)) {
        return false;
    }
    m_runner.setShortcuts(map);
    saveConfig();
    emit shortcutsChanged();
    return true;
}

QVariantList Backend::attachedSkills() const {
    QVariantList list;
    const auto skills = m_runner.skills();
    for (auto it = skills.constBegin(); it != skills.constEnd(); ++it) {
        const SkillProfile &sp = it.value();
        list.append(QVariantMap{
            {"name", sp.name},
            {"app", sp.app},
            {"path", sp.path},
            {"description", sp.description},
            {"prefixes", sp.prefixes.join(", ")},
            {"commandCount", static_cast<int>(sp.commands.size())},
        });
    }
    return list;
}

QVariantList Backend::availableSkills() const {
    QVariantList list;
    const auto attached = m_runner.skills();
    for (const SkillProfile &sp : m_availableSkills) {
        list.append(QVariantMap{
            {"name", sp.name},
            {"app", sp.app},
            {"path", sp.path},
            {"description", sp.description},
            {"prefixes", sp.prefixes.join(", ")},
            {"commandCount", static_cast<int>(sp.commands.size())},
            {"attached", attached.contains(sp.name)},
        });
    }
    return list;
}

void Backend::refreshAvailableSkills() {
    m_availableSkills = SkillCatalog::discover();
    emit skillsChanged();
}

QVariantMap Backend::findSkillForApp(const QString &appId, const QString &appName) const {
    const QString idLow = appId.trimmed().toLower();
    const QString nameLow = appName.trimmed().toLower();
    if (idLow.isEmpty() && nameLow.isEmpty()) {
        return {};
    }
    const auto attached = m_runner.skills();
    auto toMap = [&](const SkillProfile &sp) {
        return QVariantMap{
            {"found", true},
            {"name", sp.name},
            {"app", sp.app},
            {"path", sp.path},
            {"prefixes", sp.prefixes.join(", ")},
            {"commandCount", static_cast<int>(sp.commands.size())},
            {"attached", attached.contains(sp.name)},
        };
    };

    if (idLow.startsWith("skill:")) {
        const QString skName = idLow.mid(6);
        if (attached.contains(skName)) {
            return toMap(attached.value(skName));
        }
        for (const SkillProfile &cand : m_availableSkills) {
            if (cand.name == skName) {
                return toMap(cand);
            }
        }
    }

    QStringList needles;
    if (!idLow.isEmpty() && idLow != "system") needles << idLow;
    if (!nameLow.isEmpty() && nameLow != "active window (any app)") needles << nameLow;

    for (const SkillProfile &sp : m_availableSkills) {
        const QString hay = (sp.name + " " + sp.app + " " + sp.description.left(180)).toLower();
        for (const QString &n : needles) {
            if (n.size() >= 3 && hay.contains(n)) {
                return toMap(sp);
            }
        }
    }

    // Also probe standard per-app install locations for a bundled SKILL.md (e.g. /usr/share/<app>/SKILL.md
    // or next to the installed binary for CLI/mise tools).
    const QString home = QDir::homePath();
    QSet<QString> stems;
    for (const QString &n : needles) {
        QString s = n;
        s.replace(' ', '-');
        s.remove(QRegularExpression("[^a-z0-9._-]"));
        if (s.size() >= 2) stems.insert(s);
    }
    for (const QString &stem : stems) {
        QStringList candidates{
            home + "/.local/share/" + stem + "/SKILL.md",
            home + "/.local/share/" + stem + "/skills/" + stem + "/SKILL.md",
            home + "/.config/" + stem + "/SKILL.md",
            home + "/.config/" + stem + "/skills/" + stem + "/SKILL.md",
            "/usr/share/" + stem + "/SKILL.md",
            "/usr/share/" + stem + "/skills/" + stem + "/SKILL.md",
        };
        const QString exe = QStandardPaths::findExecutable(stem);
        if (!exe.isEmpty()) {
            const QDir exeDir = QFileInfo(exe).dir();
            candidates << exeDir.filePath("SKILL.md")
                       << exeDir.filePath("../SKILL.md")
                       << exeDir.filePath("../share/" + stem + "/SKILL.md");
        }
        for (const QString &cand : candidates) {
            if (QFileInfo::exists(cand)) {
                if (auto parsed = SkillCatalog::parseFile(cand, appName.trimmed())) {
                    return toMap(*parsed);
                }
            }
        }
    }
    return {};
}

bool Backend::attachSkill(const QString &path, const QString &appName) {
    return updateSkill({}, path, appName, {}).isEmpty();
}

QString Backend::updateSkill(const QString &oldName, const QString &path, const QString &appName,
                             const QString &prefixesCsv) {
    QString cleanPath = path.trimmed();
    if (cleanPath.startsWith("file://")) {
        cleanPath = QUrl(cleanPath).toLocalFile();
    }
    if (cleanPath.startsWith("~/")) {
        cleanPath = QDir::homePath() + cleanPath.mid(1);
    }
    if (cleanPath.isEmpty()) {
        return "Enter a path to a SKILL.md file";
    }
    auto parsed = SkillCatalog::parseFile(cleanPath, appName);
    if (!parsed) {
        return "Could not read SKILL.md at that path";
    }
    if (!prefixesCsv.trimmed().isEmpty()) {
        QStringList customPrefixes;
        for (const QString &raw : prefixesCsv.split(',', Qt::SkipEmptyParts)) {
            const QString p = raw.trimmed();
            const QStringList toks = QProcess::splitCommand(p);
            if (!SkillCatalog::isSafePrefix(toks)) {
                return QString("Unsafe or invalid command prefix: %1").arg(p);
            }
            if (!customPrefixes.contains(p)) {
                customPrefixes.append(p);
            }
        }
        if (!customPrefixes.isEmpty()) {
            parsed->prefixes = customPrefixes;
        }
    }
    auto skills = m_runner.skills();
    const QString oldKey = oldName.trimmed().toLower();
    if (!oldKey.isEmpty() && oldKey != parsed->name) {
        skills.remove(oldKey);
    }
    skills.insert(parsed->name, *parsed);
    m_runner.setSkills(skills);
    if (!saveConfig()) {
        return "Could not save config.json";
    }
    emit skillsChanged();
    emit installedAppsChanged();
    setBanner(oldKey.isEmpty() ? "skill_attached" : "skill_updated");
    return {};
}

bool Backend::detachSkill(const QString &name) {
    const QString key = name.trimmed().toLower();
    auto skills = m_runner.skills();
    if (!skills.remove(key)) {
        return false;
    }
    m_runner.setSkills(skills);
    saveConfig();
    emit skillsChanged();
    emit installedAppsChanged();
    return true;
}

void Backend::clearActivity() {
    if (m_activity.isEmpty()) {
        return;
    }
    m_activity.clear();
    emit activityChanged();
}

void Backend::setPuckIp(const QString &ip) {
    const QString cleaned = ip.trimmed();
    if (cleaned == m_puckIp) {
        return;
    }
    m_puckIp = cleaned;
    saveConfig();
    emit configChanged();
}

void Backend::setMachineName(const QString &name) {
    const QString cleaned = name.trimmed().left(28);
    if (cleaned == m_machineName) {
        return;
    }
    m_machineName = cleaned;
    m_server.setMachineName(m_machineName);
    saveConfig();
    if (m_server.isListening()) {
        m_server.sendBeaconNow();
    }
    emit configChanged();
    setBanner("name_saved");
}

void Backend::setAllowDestructive(bool allow) {
    if (m_runner.allowDestructive() == allow) {
        return;
    }
    m_runner.setAllowDestructive(allow);
    saveConfig();
    emit configChanged();
}

void Backend::setNotifyOnAction(bool notify) {
    if (m_runner.notifyOnAction() == notify) {
        return;
    }
    m_runner.setNotifyOnAction(notify);
    saveConfig();
    emit configChanged();
}

void Backend::openPuckConsole() {
    if (m_puckIp.isEmpty()) {
        return;
    }
    QProcess::startDetached("omarchy", {"launch", "browser", QString("http://%1/").arg(m_puckIp)});
}

void Backend::openPuckMirror() {
    if (m_puckIp.isEmpty()) {
        return;
    }
    QProcess::startDetached("omarchy", {"launch", "browser", QString("http://%1/mirror").arg(m_puckIp)});
}

void Backend::recordActivity(const QString &source, const QString &action, const QString &arg, bool ok,
                             const QString &message) {
    QVariantMap entry;
    entry["time"] = QDateTime::currentDateTime().toString("HH:mm:ss");
    entry["source"] = source;
    entry["action"] = action;
    entry["arg"] = arg;
    entry["ok"] = ok;
    entry["message"] = message;
    m_activity.prepend(entry);
    while (m_activity.size() > 60) {
        m_activity.removeLast();
    }
    ++m_requestCount;
    emit activityChanged();
}

void Backend::setBanner(const QString &code) {
    m_banner = code;
    emit bannerChanged();
    m_bannerTimer.start(2600);
}

void Backend::connectHyprlandEvents() {
    if (m_hyprlandEventsPath.isEmpty()) {
        return;
    }
    m_hyprSocket.abort();
    m_hyprSocket.connectToServer(m_hyprlandEventsPath);
}

void Backend::handleHyprlandLine(const QString &line) {
    const qsizetype sep = line.indexOf(">>");
    if (sep < 0) {
        return;
    }
    const QString event = line.left(sep);
    const QString payload = line.mid(sep + 2);
    if (event == "activewindow") {
        const qsizetype comma = payload.indexOf(',');
        const QString cls = comma >= 0 ? payload.left(comma) : payload;
        const QString title = comma >= 0 ? payload.mid(comma + 1) : QString();
        if (cls != m_activeWindowClass || title != m_activeWindowTitle) {
            m_activeWindowClass = cls.left(64);
            m_activeWindowTitle = title.left(96);
            emit contextChanged();
        }
    } else if (event == "workspace" || event == "workspacev2") {
        const QString ws = event == "workspacev2" ? payload.section(',', 0, 0) : payload;
        if (!ws.isEmpty() && ws != m_activeWorkspace) {
            m_activeWorkspace = ws.left(32);
            emit contextChanged();
        }
    }
}
