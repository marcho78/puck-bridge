#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

struct SkillCommand {
    QString cmd;
    QString desc;

    QJsonObject toJson() const {
        return QJsonObject{{"cmd", cmd}, {"desc", desc}};
    }
};

struct SkillProfile {
    QString name;        // e.g. "program-guide"
    QString app;         // Optional linked app name, e.g. "Uber TV"
    QString path;        // Absolute path to SKILL.md
    QString description; // Compact summary (first ~260 chars)
    QStringList prefixes; // Allowlisted CLI command prefixes, e.g. "omarchy-shell om-pg"
    QList<SkillCommand> commands;

    bool isCommandAllowed(const QStringList &argv) const;
    QJsonObject toSummaryJson() const;
    QJsonObject toCompactJson(const QString &filter = {}, int maxCommands = 24) const;
    QJsonObject toConfigJson() const;
    static std::optional<SkillProfile> fromConfigJson(const QJsonObject &obj);
};

// Discovers and parses SKILL.md files (frontmatter, command tables, and safe CLI prefixes)
// so desktop app skills can be attached to Puck shortcut profiles and invoked safely by SI Puck.
class SkillCatalog {
public:
    static QStringList defaultSearchDirs();
    static QList<SkillProfile> discover(const QStringList &dirs = {});
    static std::optional<SkillProfile> parseFile(const QString &path, const QString &appOverride = {});
    static bool isSafePrefix(const QStringList &tokens);
};
