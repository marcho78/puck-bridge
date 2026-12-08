#include "appcatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonObject>
#include <QPainter>
#include <QRectF>
#include <QSet>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <vector>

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

int editDistance(const QString &a, const QString &b) {
    const qsizetype m = a.size();
    const qsizetype n = b.size();
    if (std::abs(m - n) > 2) {
        return 3;
    }
    std::vector<int> prev(static_cast<size_t>(n + 1));
    std::vector<int> curr(static_cast<size_t>(n + 1));
    for (qsizetype j = 0; j <= n; ++j) {
        prev[static_cast<size_t>(j)] = static_cast<int>(j);
    }
    for (qsizetype i = 1; i <= m; ++i) {
        curr[0] = static_cast<int>(i);
        int rowMin = curr[0];
        for (qsizetype j = 1; j <= n; ++j) {
            const int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            curr[static_cast<size_t>(j)] = std::min({
                prev[static_cast<size_t>(j)] + 1,
                curr[static_cast<size_t>(j - 1)] + 1,
                prev[static_cast<size_t>(j - 1)] + cost,
            });
            rowMin = std::min(rowMin, curr[static_cast<size_t>(j)]);
        }
        if (rowMin > 2) {
            return 3;
        }
        std::swap(prev, curr);
    }
    return prev[static_cast<size_t>(n)];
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
    QString iconName;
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
        } else if (key == "Icon") {
            iconName = val;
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
    app.iconName = iconName;
    app.keywords = keywords;
    return app;
}

QString AppCatalog::resolveIconPath(const QString &iconName, const QStringList &extraIconDirs) {
    const QString trimmed = iconName.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    // 1. Direct absolute path (common for custom Omarchy plugins & Electron/AppImage apps).
    if (trimmed.startsWith('/')) {
        if (QFileInfo::exists(trimmed) && QFileInfo(trimmed).isFile()) {
            return trimmed;
        }
        return {};
    }

    // Strip extension if an icon name included one (e.g. "foo.png"), while keeping exact match first.
    QString baseName = trimmed;
    for (const char *ext : {".png", ".svg", ".svgz", ".webp", ".xpm", ".ico", ".jpg", ".jpeg"}) {
        if (baseName.endsWith(QLatin1String(ext), Qt::CaseInsensitive)) {
            baseName.chop(static_cast<qsizetype>(strlen(ext)));
            break;
        }
    }

    static const QStringList exts = {".svg", ".png", ".webp", ".xpm", ".ico", ".jpg"};
    auto tryDir = [&](const QString &dirPath) -> QString {
        if (dirPath.isEmpty()) {
            return {};
        }
        const QString direct = dirPath + "/" + trimmed;
        if (QFileInfo::exists(direct) && QFileInfo(direct).isFile()) {
            return direct;
        }
        for (const QString &ext : exts) {
            const QString cand = dirPath + "/" + baseName + ext;
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
                return cand;
            }
        }
        return {};
    };

    // Caller-provided directories (e.g. adjacent icon folders in tests or custom installs).
    for (const QString &d : extraIconDirs) {
        if (const QString hit = tryDir(d); !hit.isEmpty()) {
            return hit;
        }
    }

    const QString home = QDir::homePath();
    // User-level icon directories first so Omarchy theme overrides win over system defaults.
    static const QStringList sizeOrder = {
        "scalable", "128x128", "64x64", "256x256", "48x48", "96x96", "512x512", "32x32",
    };

    QStringList searchDirs;
    searchDirs << (home + "/.local/share/applications/icons");
    searchDirs << (home + "/.local/share/icons");
    for (const QString &sz : sizeOrder) {
        searchDirs << (home + "/.local/share/icons/hicolor/" + sz + "/apps");
    }

    // System XDG icon themes & hicolor + pixmaps + Flatpak exports.
    const QString xdgData = qEnvironmentVariable("XDG_DATA_DIRS");
    QStringList dataBases = xdgData.isEmpty() ? QStringList{"/usr/local/share", "/usr/share"}
                                              : xdgData.split(':', Qt::SkipEmptyParts);
    if (!dataBases.contains("/usr/share")) {
        dataBases << "/usr/share";
    }
    dataBases << (home + "/.local/share/flatpak/exports/share");
    dataBases << "/var/lib/flatpak/exports/share";

    static const QStringList themes = {"hicolor", "Papirus-Dark", "Papirus", "Adwaita", "breeze-dark", "Yaru"};
    for (const QString &base : dataBases) {
        const QString cleanBase = QDir::cleanPath(base);
        for (const QString &th : themes) {
            for (const QString &sz : sizeOrder) {
                searchDirs << (cleanBase + "/icons/" + th + "/" + sz + "/apps");
            }
        }
        searchDirs << (cleanBase + "/pixmaps");
    }
    // Secondary category lookup for utility/system apps (e.g. preferences, utilities-terminal).
    for (const QString &th : themes) {
        for (const char *cat : {"categories", "devices", "places", "mimetypes"}) {
            searchDirs << (QString("/usr/share/icons/%1/scalable/%2").arg(th, cat));
            searchDirs << (QString("/usr/share/icons/%1/48x48/%2").arg(th, cat));
        }
    }

    for (const QString &d : searchDirs) {
        if (const QString hit = tryDir(d); !hit.isEmpty()) {
            return hit;
        }
    }
    return {};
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
                DesktopApp app = *parsed;
                const QStringList extraDirs = {dirPath + "/icons", dirPath};
                const QString iconKey = app.iconName.isEmpty() ? app.stem : app.iconName;
                app.iconPath = resolveIconPath(iconKey, extraDirs);
                found.append(std::move(app));
            }
        }
    }

    std::sort(found.begin(), found.end(), [](const DesktopApp &a, const DesktopApp &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    m_apps = std::move(found);
    m_iconCache.clear();
    emit changed();
}

std::optional<DesktopApp> AppCatalog::findById(const QString &id) const {
    const QString clean = id.trimmed();
    if (clean.isEmpty()) {
        return std::nullopt;
    }
    for (const DesktopApp &app : m_apps) {
        if (app.id.compare(clean, Qt::CaseInsensitive) == 0
            || app.stem.compare(clean, Qt::CaseInsensitive) == 0) {
            return app;
        }
    }
    return std::nullopt;
}

QByteArray AppCatalog::renderIconRgb565A8(const QString &id, int size) const {
    const int dim = std::clamp(size, 24, 96);
    const auto appOpt = findById(id);
    if (!appOpt.has_value() || appOpt->iconPath.isEmpty()) {
        return {};
    }

    const QString cacheKey = appOpt->id + "@" + QString::number(dim);
    if (const auto it = m_iconCache.constFind(cacheKey); it != m_iconCache.constEnd()) {
        return it.value();
    }

    const QString path = appOpt->iconPath;
    QImage canvas(dim, dim, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    bool rendered = false;
    if (path.endsWith(".svg", Qt::CaseInsensitive) || path.endsWith(".svgz", Qt::CaseInsensitive)) {
        QSvgRenderer svg(path);
        if (svg.isValid()) {
            QSizeF srcSize = svg.defaultSize();
            if (srcSize.width() <= 0 || srcSize.height() <= 0) {
                srcSize = QSizeF(dim, dim);
            }
            const qreal scale = std::min(static_cast<qreal>(dim) / srcSize.width(),
                                         static_cast<qreal>(dim) / srcSize.height());
            const qreal w = srcSize.width() * scale;
            const qreal h = srcSize.height() * scale;
            const QRectF target((dim - w) * 0.5, (dim - h) * 0.5, w, h);

            QPainter painter(&canvas);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            svg.render(&painter, target);
            painter.end();
            rendered = true;
        }
    } else {
        QImage src(path);
        if (!src.isNull()) {
            const QImage scaled = src.scaled(dim, dim, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QPainter painter(&canvas);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter.drawImage((dim - scaled.width()) / 2, (dim - scaled.height()) / 2, scaled);
            painter.end();
            rendered = true;
        }
    }

    if (!rendered) {
        return {};
    }

    // Convert to straight (non-premultiplied) RGBA8888 for LVGL v9 RGB565A8 planar layout:
    // Plane 0: dim * dim * 2 bytes little-endian RGB565
    // Plane 1: dim * dim * 1 byte A8 alpha
    const QImage rgba = canvas.convertToFormat(QImage::Format_RGBA8888);
    const int pxCount = dim * dim;
    QByteArray out;
    out.resize(pxCount * 3);
    auto *rgbPlane = reinterpret_cast<quint16 *>(out.data());
    auto *alphaPlane = reinterpret_cast<quint8 *>(out.data() + pxCount * 2);

    for (int y = 0; y < dim; ++y) {
        const uchar *line = rgba.constScanLine(y);
        for (int x = 0; x < dim; ++x) {
            const int idx = y * dim + x;
            const quint8 r = line[x * 4 + 0];
            const quint8 g = line[x * 4 + 1];
            const quint8 b = line[x * 4 + 2];
            const quint8 a = line[x * 4 + 3];
            rgbPlane[idx] = static_cast<quint16>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
            alphaPlane[idx] = a;
        }
    }

    if (m_iconCache.size() >= 256) {
        m_iconCache.clear();
    }
    m_iconCache.insert(cacheKey, out);
    return out;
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

    if (app.id.compare(q, Qt::CaseInsensitive) == 0) {
        return 105;
    }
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

    // Common real-world browser/app aliases (e.g. voice says "google-chrome" or "chrome" on Omarchy Chromium).
    if (qCompact == "googlechrome" || qCompact == "chrome") {
        if (nameCompact == "chromium" || stemCompact == "chromium" || nameCompact == "googlechrome"
            || stemCompact == "googlechrome") {
            return 90;
        }
        if (stemCompact == "omarchybrowser" || nameCompact == "browser" || nameCompact == "brave") {
            return 72;
        }
    }

    // Typo / voice-transcription fuzzy match (e.g. "herder" -> "herdr", "obsidan" -> "obsidian").
    if (qCompact.size() >= 4) {
        const QString shortCompact = compactKey(shortStem);
        const int maxDist = (qCompact.size() >= 6) ? 2 : 1;
        const int dName = editDistance(qCompact, nameCompact);
        const int dStem = shortCompact.isEmpty() ? 99 : editDistance(qCompact, shortCompact);
        const int best = std::min(dName, dStem);
        if (best > 0 && best <= maxDist) {
            return (best == 1) ? 74 : 58;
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
        obj["hasIcon"] = !app.iconPath.isEmpty();
        if (!app.genericName.isEmpty()) {
            obj["generic"] = app.genericName;
        }
        arr.append(obj);
    }
    return arr;
}
