#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

#include "skillcatalog.h"

class AppCatalog;

struct ActionResult {
    bool ok = false;
    QString action;
    QString message;
    QJsonValue data;
    int httpStatus = 200;

    QJsonObject toJson() const {
        QJsonObject obj;
        obj["ok"] = ok;
        obj["action"] = action;
        if (ok) {
            obj["message"] = message;
        } else {
            obj["error"] = message;
        }
        if (!data.isUndefined() && !data.isNull()) {
            obj["data"] = data;
        }
        return obj;
    }
};

struct DeckTile {
    QString label;
    QString action;
    QString arg;
    QString icon;
    QString accent;

    QJsonObject toJson() const {
        QJsonObject obj;
        obj["label"] = label;
        obj["action"] = action;
        obj["arg"] = arg;
        obj["icon"] = icon;
        obj["accent"] = accent;
        return obj;
    }
};

struct DesktopContext {
    QString windowClass;
    QString windowTitle;
    QString workspace;
    QString themeName;
    QJsonObject themeColors;
};

// Executes allowlisted Omarchy, Hyprland, PipeWire, MPRIS, clipboard, and
// user-configured shortcut actions asynchronously without blocking the UI.
class ActionRunner : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(ActionResult)>;
    // Test hook: (argv, stdinData, detached, callback(exitCode, stdout, stderr)).
    using CommandHook = std::function<void(const QStringList &, const QByteArray &, bool,
                                           std::function<void(int, QString, QString)>)>;

    explicit ActionRunner(QObject *parent = nullptr);

    void setShortcuts(const QMap<QString, QStringList> &shortcuts) { m_shortcuts = shortcuts; }
    QMap<QString, QStringList> shortcuts() const { return m_shortcuts; }

    void setSkills(const QMap<QString, SkillProfile> &skills) { m_skills = skills; }
    QMap<QString, SkillProfile> skills() const { return m_skills; }

    void setAllowDestructive(bool allow) { m_allowDestructive = allow; }
    bool allowDestructive() const { return m_allowDestructive; }

    void setNotifyOnAction(bool notify) { m_notifyOnAction = notify; }
    bool notifyOnAction() const { return m_notifyOnAction; }

    void setCommandHook(CommandHook hook) { m_commandHook = std::move(hook); }

    void setAppCatalog(AppCatalog *catalog) { m_appCatalog = catalog; }
    AppCatalog *appCatalog() const { return m_appCatalog; }

    void dispatch(const QString &action, const QString &arg, const DesktopContext &ctx, Callback done);

    static QStringList supportedActions();
    static QStringList buildHotkeyCommand(const QString &combo, QString *displayOut = nullptr);
    static QString formatShortcutDisplay(const QStringList &argv);
    static QList<DeckTile> defaultDeckTiles();
    static QMap<QString, QList<DeckTile>> defaultDeckContexts();
    static QJsonObject buildDeckJson(const DesktopContext &ctx, const QList<DeckTile> &fallback,
                                     const QMap<QString, QList<DeckTile>> &contexts);

private:
    void runCommand(const QStringList &argv, const QByteArray &stdinData, bool detached, int timeoutMs,
                    std::function<void(int, QString, QString)> done);
    void finish(const ActionResult &result, Callback done);

    void handleWorkspace(const QString &arg, Callback done);
    void handleWindow(const QString &arg, Callback done);
    void handleApps(const QString &arg, Callback done);
    void handleLaunch(const QString &arg, Callback done);
    void handleMedia(const QString &arg, Callback done);
    void handleVolume(const QString &arg, Callback done);
    void handleMic(const QString &arg, Callback done);
    void handleTheme(const QString &arg, const DesktopContext &ctx, Callback done);
    void handleToggle(const QString &arg, Callback done);
    void handleReminder(const QString &arg, Callback done);
    void handleClipboard(const QString &arg, Callback done);
    void handleDictate(const QString &arg, Callback done);
    void handleHotkey(const QString &arg, Callback done);
    void handleScreenshot(const QString &arg, Callback done);
    void handleRecord(const QString &arg, Callback done);
    void handleShortcut(const QString &arg, Callback done);
    void handleSkill(const QString &arg, Callback done);
    void handlePower(const QString &action, Callback done);

    QMap<QString, QStringList> m_shortcuts;
    QMap<QString, SkillProfile> m_skills;
    bool m_allowDestructive = false;
    bool m_notifyOnAction = false;
    AppCatalog *m_appCatalog = nullptr;
    CommandHook m_commandHook;
};
