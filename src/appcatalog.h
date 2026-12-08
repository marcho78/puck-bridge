#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QHash>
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
    QString iconName;    // Icon= from [Desktop Entry]
    QString iconPath;    // Resolved absolute path to PNG/SVG/etc. (empty if none found)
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
    std::optional<DesktopApp> findById(const QString &id) const;
    std::optional<DesktopApp> findBestMatch(const QString &query) const;
    QList<DesktopApp> search(const QString &query, int limit = 15) const;
    QJsonArray toJson(const QString &query = {}, int limit = 30) const;

    // Renders an app's desktop icon (PNG/SVG/etc.) into raw LVGL v9 RGB565A8 pixels
    // (size*size*2 bytes little-endian RGB565 followed by size*size bytes A8 alpha).
    // Returns empty QByteArray if the app has no renderable icon.
    QByteArray renderIconRgb565A8(const QString &id, int size = 56) const;

    static QStringList defaultSearchDirs();
    static QString resolveIconPath(const QString &iconName, const QStringList &extraIconDirs = {});

signals:
    void changed();

private:
    static std::optional<DesktopApp> parseDesktopFile(const QString &path, const QString &id, bool *hiddenOut);
    static int scoreMatch(const DesktopApp &app, const QString &query);

    QStringList m_dirs;
    QList<DesktopApp> m_apps;
    mutable QHash<QString, QByteArray> m_iconCache;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
