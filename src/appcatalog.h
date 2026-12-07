#pragma once

#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <optional>

struct DesktopApp {
    QString id;          // Desktop file id, e.g. "obsidian.desktop"
    QString stem;        // Filename without .desktop, e.g. "obsidian"
    QString name;        // Name=
    QString genericName; // GenericName=
    QString wmClass;     // StartupWMClass=
    QStringList keywords;
};

// Dynamically discovers installed GUI apps, TUIs, and Omarchy web apps from
// standard XDG .desktop directories and refreshes automatically when apps are
// installed or removed (event-driven via QFileSystemWatcher, zero polling).
class AppCatalog : public QObject {
    Q_OBJECT

public:
    explicit AppCatalog(const QStringList &searchDirs = {}, QObject *parent = nullptr);

    void reload();
    QList<DesktopApp> apps() const { return m_apps; }
    std::optional<DesktopApp> findBestMatch(const QString &query) const;
    QList<DesktopApp> search(const QString &query, int limit = 15) const;
    QJsonArray toJson(const QString &query = {}, int limit = 30) const;

    static QStringList defaultSearchDirs();

signals:
    void changed();

private:
    static std::optional<DesktopApp> parseDesktopFile(const QString &path, const QString &id, bool *hiddenOut);
    static int scoreMatch(const DesktopApp &app, const QString &query);

    QStringList m_dirs;
    QList<DesktopApp> m_apps;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
