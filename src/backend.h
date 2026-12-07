#pragma once

#include <QFileSystemWatcher>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "actions.h"
#include "appcatalog.h"
#include "bridgeserver.h"

class Theme;

// Owns Puck's LAN HTTP bridge, atomic config persistence, live Hyprland
// window/workspace tracking, shortcuts, and activity log for the QML UI.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool backgroundRunning READ backgroundRunning NOTIFY runningChanged)
    Q_PROPERTY(bool serviceInstalled READ serviceInstalled NOTIFY runningChanged)
    Q_PROPERTY(int port READ port NOTIFY configChanged)
    Q_PROPERTY(QString lanIp READ lanIp NOTIFY configChanged)
    Q_PROPERTY(QString machineName READ machineName NOTIFY configChanged)
    Q_PROPERTY(QString bridgeUrl READ bridgeUrl NOTIFY configChanged)
    Q_PROPERTY(QString maskedSecret READ maskedSecret NOTIFY configChanged)
    Q_PROPERTY(QString statusError READ statusError NOTIFY statusErrorChanged)
    Q_PROPERTY(QString activeWorkspace READ activeWorkspace NOTIFY contextChanged)
    Q_PROPERTY(QString activeWindowClass READ activeWindowClass NOTIFY contextChanged)
    Q_PROPERTY(QString activeWindowTitle READ activeWindowTitle NOTIFY contextChanged)
    Q_PROPERTY(QString puckIp READ puckIp NOTIFY configChanged)
    Q_PROPERTY(bool allowDestructive READ allowDestructive WRITE setAllowDestructive NOTIFY configChanged)
    Q_PROPERTY(bool notifyOnAction READ notifyOnAction WRITE setNotifyOnAction NOTIFY configChanged)
    Q_PROPERTY(QVariantList activity READ activity NOTIFY activityChanged)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QStringList shortcutApps READ shortcutApps NOTIFY shortcutsChanged)
    Q_PROPERTY(QVariantList appProfiles READ appProfiles NOTIFY profilesChanged)
    Q_PROPERTY(QVariantList attachedSkills READ attachedSkills NOTIFY skillsChanged)
    Q_PROPERTY(QVariantList availableSkills READ availableSkills NOTIFY skillsChanged)
    Q_PROPERTY(QVariantList installedApps READ installedApps NOTIFY installedAppsChanged)
    Q_PROPERTY(int requestCount READ requestCount NOTIFY activityChanged)
    Q_PROPERTY(QString banner READ banner NOTIFY bannerChanged)

public:
    explicit Backend(Theme *theme = nullptr, const QString &configPath = {}, const QString &hyprlandEvents = {},
                     bool autoStart = true, const QStringList &appSearchDirs = {}, QObject *parent = nullptr);
    ~Backend() override;

    bool running() const { return m_server.isListening() || m_externalRunning; }
    bool backgroundRunning() const { return !m_server.isListening() && m_externalRunning; }
    bool serviceInstalled() const;
    int port() const { return m_server.isListening() ? static_cast<int>(m_server.serverPort()) : m_port; }
    QString lanIp() const { return m_lanIp; }
    QString machineName() const;
    QString bridgeUrl() const;
    QString maskedSecret() const;
    QString secret() const { return m_secret; }
    QString statusError() const { return m_statusError; }
    QString activeWorkspace() const { return m_activeWorkspace; }
    QString activeWindowClass() const { return m_activeWindowClass; }
    QString activeWindowTitle() const { return m_activeWindowTitle; }
    QString puckIp() const { return m_puckIp; }
    bool allowDestructive() const { return m_runner.allowDestructive(); }
    bool notifyOnAction() const { return m_runner.notifyOnAction(); }
    QVariantList activity() const { return m_activity; }
    QVariantList shortcuts() const;
    QStringList shortcutApps() const;
    QVariantList appProfiles() const;
    QVariantList attachedSkills() const;
    QVariantList availableSkills() const;
    QVariantList installedApps() const;
    int requestCount() const { return m_requestCount; }
    QString banner() const { return m_banner; }

    void setAllowDestructive(bool allow);
    void setNotifyOnAction(bool notify);

    ActionRunner *actionRunner() { return &m_runner; }
    AppCatalog *appCatalog() { return &m_appCatalog; }
    BridgeServer *bridgeServer() { return &m_server; }

    Q_INVOKABLE bool startServer(const QString &hostOverride = {}, int portOverride = -1);
    Q_INVOKABLE void stopServer();
    Q_INVOKABLE void toggleServer();
    Q_INVOKABLE void restartBridge();
    Q_INVOKABLE void rotateSecret();
    Q_INVOKABLE void copyUrl();
    Q_INVOKABLE void copySecret();
    Q_INVOKABLE void copyFirewallRule();
    Q_INVOKABLE void runAction(const QString &action, const QString &arg = {});
    Q_INVOKABLE bool addShortcut(const QString &name, const QString &commandLine);
    Q_INVOKABLE bool addHotkeyShortcut(const QString &name, const QString &combo, const QString &targetApp = {});
    Q_INVOKABLE QString saveShortcut(const QString &oldName, const QString &name, bool isHotkey, const QString &combo,
                                     const QString &commandLine, const QString &targetApp = {});
    Q_INVOKABLE bool attachSkill(const QString &path, const QString &appName = {});
    Q_INVOKABLE QString updateSkill(const QString &oldName, const QString &path, const QString &appName,
                                    const QString &prefixesCsv = {});
    Q_INVOKABLE bool detachSkill(const QString &name);
    Q_INVOKABLE void refreshAvailableSkills();
    Q_INVOKABLE QVariantMap findSkillForApp(const QString &appId, const QString &appName) const;
    Q_INVOKABLE QVariantList shortcutGroups(const QString &appFilter = {}) const;
    Q_INVOKABLE QVariantList presetsForApp(const QString &category, const QString &skillName = {}) const;
    Q_INVOKABLE bool removeShortcut(const QString &name);
    Q_INVOKABLE void clearActivity();
    Q_INVOKABLE void setPuckIp(const QString &ip);
    Q_INVOKABLE void setMachineName(const QString &name);
    Q_INVOKABLE void openPuckConsole();
    Q_INVOKABLE void openPuckMirror();

    DesktopContext currentContext() const;

signals:
    void runningChanged();
    void configChanged();
    void statusErrorChanged();
    void contextChanged();
    void activityChanged();
    void shortcutsChanged();
    void skillsChanged();
    void profilesChanged();
    void installedAppsChanged();
    void bannerChanged();

private:
    static QString generateSecret();
    static QString detectLanIp();
    static QString defaultConfigPath();
    static QString defaultHyprlandEventsPath();

    QString resolveShortcutApp(const QStringList &argv) const;
    void loadConfig();
    bool saveConfig();
    void watchConfigFile();
    void probeExternalBridge(int portToCheck);
    void recordActivity(const QString &source, const QString &action, const QString &arg, bool ok,
                        const QString &message);
    void setBanner(const QString &code);
    void connectHyprlandEvents();
    void handleHyprlandLine(const QString &line);

    Theme *m_theme = nullptr;
    QString m_configPath;
    QString m_hyprlandEventsPath;
    QString m_host = "0.0.0.0";
    int m_port = 8765;
    QString m_bindHost;
    int m_bindPort = -1;
    QString m_secret;
    QString m_lanIp;
    QString m_machineName;
    QString m_puckIp;
    QStringList m_allowedCidrs;
    QString m_statusError;
    QString m_banner;
    QTimer m_bannerTimer;
    bool m_externalRunning = false;
    QFileSystemWatcher m_configWatcher;
    QTimer m_configDebounce;
    QByteArray m_lastConfigPayload;
    QList<SkillProfile> m_availableSkills;

    QString m_activeWorkspace = "1";
    QString m_activeWindowClass;
    QString m_activeWindowTitle;
    QLocalSocket m_hyprSocket;
    QByteArray m_hyprBuffer;
    QTimer m_hyprReconnect;

    QList<DeckTile> m_deckDefault;
    QMap<QString, QList<DeckTile>> m_deckContexts;
    AppCatalog m_appCatalog;
    ActionRunner m_runner;
    BridgeServer m_server;

    QVariantList m_activity;
    int m_requestCount = 0;
};
