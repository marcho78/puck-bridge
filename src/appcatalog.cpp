#include "appcatalog.h"

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <algorithm>

namespace {

QString compactKey(const QString &text) {
    QString out;
    out.reserve(text.size());
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber()) {
            out.append(c);
        }
    }
    return out;
}

} // namespace

AppCatalog::AppCatalog(const QStringList &searchDirs, QObject *parent)
    : QObject(parent), m_dirs(searchDirs.isEmpty() ? defaultSearchDirs() : searchDirs) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &AppCatalog::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() { m_debounce.start(); });
    reload();
}

QStringList AppCatalog::defaultSearchDirs() {
    QStringList dirs;
    const QString home = QDir::homePath();
    dirs << (home + "/.local/share/applications");
    dirs << (home + "/.local/share/flatpak/exports/share/applications");

    const QString xdgData = qEnvironmentVariable("XDG_DATA_DIRS");
    const QStringList bases = xdgData.isEmpty() ? QStringList{"/usr/local/share", "/usr/share"}
                                                : xdgData.split(':', Qt::SkipEmptyParts);
    for (const QString &base : bases) {
        const QString appsDir = QDir::cleanPath(base + "/applications");
        if (!dirs.contains(appsDir)) {
            dirs << appsDir;
        }
    }
    const QString flatpakSystem("/var/lib/flatpak/exports/share/applications");
    if (!dirs.contains(flatpakSystem)) {
        dirs << flatpakSystem;
    }
    return dirs;
}

std::optional<DesktopApp> AppCatalog::parseDesktopFile(const QString &path, const QString &id, bool *hiddenOut) {
    if (hiddenOut) {
        *hiddenOut = false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return std::nullopt;
    }

    bool inDesktopEntry = false;
    QString type;
    QString name;
    QString genericName;
    QString wmClass;
    QString execVal;
    QStringList keywords;
    bool hidden = false;

    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[') && line.endsWith(']')) {
            if (inDesktopEntry) {
                break;
            }
            inDesktopEntry = (line == "[Desktop Entry]");
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }
        const qsizetype eq = line.indexOf('=');
        if (eq <= 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();

        if (key == "Type") {
            type = val;
        } else if (key == "Name") {
            name = val;
        } else if (key == "GenericName") {
            genericName = val;
        } else if (key == "StartupWMClass") {
            wmClass = val;
        } else if (key == "Exec") {
            execVal = val;
        } else if (key == "Keywords") {
            for (const QString &kw : val.split(';', Qt::SkipEmptyParts)) {
                const QString trimmed = kw.trimmed();
                if (!trimmed.isEmpty()) {
                    keywords << trimmed;
                }
            }
        } else if ((key == "NoDisplay" || key == "Hidden") && val.compare("true", Qt::CaseInsensitive) == 0) {
            hidden = true;
        }
    }

    if (hidden) {
        if (hiddenOut) {
            *hiddenOut = true;
        }
        return std::nullopt;
    }
    if (type != "Application" || name.isEmpty() || execVal.isEmpty()) {
        return std::nullopt;
    }

    DesktopApp app;
    app.id = id;
    app.stem = id.endsWith(".desktop") ? id.left(id.size() - 8) : id;
    app.name = name;
    app.genericName = genericName;
    app.wmClass = wmClass;
    app.keywords = keywords;
    return app;
}

void AppCatalog::reload() {
    if (!m_watcher.directories().isEmpty()) {
        m_watcher.removePaths(m_watcher.directories());
    }

    QList<DesktopApp> found;
    QSet<QString> seenIds;

    for (const QString &dirPath : m_dirs) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        m_watcher.addPath(dirPath);
        const auto entries = dir.entryInfoList({"*.desktop"}, QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo &fi : entries) {
            const QString id = fi.fileName();
            if (seenIds.contains(id)) {
                continue;
            }
            bool hidden = false;
            const auto parsed = parseDesktopFile(fi.filePath(), id, &hidden);
            // A user-level Hidden/NoDisplay override masks lower-priority system entries.
            if (hidden || parsed.has_value()) {
                seenIds.insert(id);
            }
            if (parsed.has_value()) {
                found.append(*parsed);
            }
        }
    }

    std::sort(found.begin(), found.end(), [](const DesktopApp &a, const DesktopApp &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    m_apps = std::move(found);
    emit changed();
}

int AppCatalog::scoreMatch(const DesktopApp &app, const QString &query) {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) {
        return 1;
    }
    const QString qCompact = compactKey(q);
    const QString nameLow = app.name.toLower();
    const QString nameCompact = compactKey(app.name);
    const QString stemLow = app.stem.toLower();
    const QString stemCompact = compactKey(app.stem);
    const QString shortStem = stemLow.section('.', -1);
    const QString genericLow = app.genericName.toLower();
    const QString wmLow = app.wmClass.toLower();

    if (nameLow == q || stemLow == q || shortStem == q || wmLow == q) {
        return 100;
    }
    if (!qCompact.isEmpty() && (nameCompact == qCompact || stemCompact == qCompact || compactKey(shortStem) == qCompact)) {
        return 95;
    }
    if (nameLow.startsWith(q) || shortStem.startsWith(q)) {
        return 88;
    }
    if (!qCompact.isEmpty() && (nameCompact.startsWith(qCompact) || compactKey(shortStem).startsWith(qCompact))) {
        return 84;
    }
    if (nameLow.contains(q) || stemLow.contains(q) || (!wmLow.isEmpty() && wmLow.contains(q))) {
        return 76;
    }
    if (!genericLow.isEmpty() && (genericLow == q || genericLow.contains(q))) {
        return 66;
    }
    for (const QString &kw : app.keywords) {
        const QString kwLow = kw.toLower();
        if (kwLow == q) {
            return 64;
        }
        if (kwLow.contains(q)) {
            return 56;
        }
    }

    // Multi-word token match across all metadata fields (e.g. "obs studio" or "screen recorder").
    const QStringList tokens = q.split(' ', Qt::SkipEmptyParts);
    if (tokens.size() > 1) {
        const QString hay = nameLow + " " + stemLow + " " + genericLow + " " + wmLow + " "
                            + app.keywords.join(' ').toLower();
        bool allMatch = true;
        for (const QString &tok : tokens) {
            if (!hay.contains(tok)) {
                allMatch = false;
                break;
            }
        }
        if (allMatch) {
            return 52;
        }
    }
    return 0;
}

QList<DesktopApp> AppCatalog::search(const QString &query, int limit) const {
    const QString q = query.trimmed();
    if (q.isEmpty()) {
        return m_apps.mid(0, limit);
    }

    QList<QPair<int, DesktopApp>> scored;
    for (const DesktopApp &app : m_apps) {
        const int s = scoreMatch(app, q);
        if (s > 0) {
            scored.append({s, app});
        }
    }
    std::sort(scored.begin(), scored.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first) {
            return a.first > b.first;
        }
        if (a.second.name.size() != b.second.name.size()) {
            return a.second.name.size() < b.second.name.size();
        }
        return a.second.name.compare(b.second.name, Qt::CaseInsensitive) < 0;
    });

    QList<DesktopApp> out;
    const int n = std::min<int>(limit, scored.size());
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        out.append(scored[i].second);
    }
    return out;
}

std::optional<DesktopApp> AppCatalog::findBestMatch(const QString &query) const {
    const auto matches = search(query, 1);
    if (matches.isEmpty()) {
        return std::nullopt;
    }
    return matches.first();
}

QJsonArray AppCatalog::toJson(const QString &query, int limit) const {
    QJsonArray arr;
    const auto list = search(query, limit);
    for (const DesktopApp &app : list) {
        QJsonObject obj;
        obj["name"] = app.name;
        obj["id"] = app.id;
        if (!app.genericName.isEmpty()) {
            obj["generic"] = app.genericName;
        }
        arr.append(obj);
    }
    return arr;
}
