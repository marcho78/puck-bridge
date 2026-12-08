#include "skillcatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace {

bool isForbiddenBinary(const QString &bin) {
    static const QSet<QString> forbidden = {
        "sh",      "bash",   "zsh",     "fish",   "dash",   "ksh",   "csh",    "env",
        "sudo",    "su",     "doas",    "pkexec", "rm",     "rmdir", "dd",     "mkfs",
        "fdisk",   "parted", "chmod",   "chown",  "kill",   "killall", "pkill",
        "reboot",  "poweroff", "shutdown", "halt", "curl",  "wget",  "nc",     "ncat",
        "ssh",     "scp",    "rsync",   "python", "python3", "node", "perl",   "ruby",
        "php",     "lua",    "eval",    "exec",   "xargs",  "find",  "tee",    "cat",
    };
    const QString base = QFileInfo(bin).fileName().toLower();
    return base.isEmpty() || forbidden.contains(base);
}

bool isLiteralToken(const QString &tok) {
    if (tok.isEmpty() || tok.startsWith('-') || tok.startsWith('<') || tok.startsWith('[')
        || tok.startsWith('{') || tok.contains('|') || tok.contains('*') || tok.contains('$')
        || tok.contains('`') || tok.contains(';') || tok.contains('&') || tok.contains('>')) {
        return false;
    }
    static const QRegularExpression re("^[A-Za-z0-9._:/-]+$");
    return re.match(tok).hasMatch();
}

QString cleanHeadingApp(const QString &body) {
    static const QRegularExpression h1Re("^#\\s+(.+)$", QRegularExpression::MultilineOption);
    const auto m = h1Re.match(body);
    return m.hasMatch() ? m.captured(1).trimmed().left(48) : QString();
}

QString truncateClean(const QString &s, qsizetype maxLen) {
    const QString collapsed = s.simplified();
    if (collapsed.size() <= maxLen) {
        return collapsed;
    }
    return collapsed.left(maxLen - 1).trimmed() + QStringLiteral("…");
}

} // namespace

bool SkillCatalog::isSafePrefix(const QStringList &tokens) {
    if (tokens.isEmpty() || tokens.size() > 3) {
        return false;
    }
    if (!isLiteralToken(tokens[0]) || isForbiddenBinary(tokens[0])) {
        return false;
    }
    for (qsizetype i = 1; i < tokens.size(); ++i) {
        if (!isLiteralToken(tokens[i])) {
            return false;
        }
    }
    return true;
}

bool SkillProfile::isCommandAllowed(const QStringList &argv) const {
    if (argv.isEmpty() || isForbiddenBinary(argv[0])) {
        return false;
    }
    for (const QString &pref : prefixes) {
        const QStringList prefTokens = QProcess::splitCommand(pref.trimmed());
        if (!SkillCatalog::isSafePrefix(prefTokens) || argv.size() < prefTokens.size()) {
            continue;
        }
        bool match = true;
        for (qsizetype i = 0; i < prefTokens.size(); ++i) {
            if (argv[i] != prefTokens[i]) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

QJsonObject SkillProfile::toSummaryJson() const {
    return QJsonObject{
        {"name", name},
        {"app", app},
        {"description", truncateClean(description, 160)},
        {"prefixes", QJsonArray::fromStringList(prefixes)},
        {"command_count", static_cast<int>(commands.size())},
    };
}

QJsonObject SkillProfile::toCompactJson(const QString &filter, int maxCommands) const {
    const QString needle = filter.trimmed().toLower();
    QJsonArray cmdArr;
    int totalMatched = 0;
    for (const SkillCommand &c : commands) {
        const bool hit = needle.isEmpty() || c.cmd.toLower().contains(needle) || c.desc.toLower().contains(needle);
        if (!hit) {
            continue;
        }
        ++totalMatched;
        if (cmdArr.size() < maxCommands) {
            cmdArr.append(QJsonObject{{"cmd", c.cmd}, {"desc", truncateClean(c.desc, 90)}});
        }
    }
    QJsonObject obj;
    obj["name"] = name;
    obj["app"] = app;
    obj["description"] = truncateClean(description, 240);
    obj["prefixes"] = QJsonArray::fromStringList(prefixes);
    obj["commands"] = cmdArr;
    obj["total_commands"] = static_cast<int>(commands.size());
    obj["matched_commands"] = totalMatched;
    obj["usage"] = QString("Run via action='skill', arg='run %1 <command>'").arg(name);
    return obj;
}

QJsonObject SkillProfile::toConfigJson() const {
    QJsonArray cmdArr;
    for (const SkillCommand &c : commands) {
        cmdArr.append(c.toJson());
    }
    return QJsonObject{
        {"name", name},
        {"app", app},
        {"path", path},
        {"description", description},
        {"prefixes", QJsonArray::fromStringList(prefixes)},
        {"commands", cmdArr},
    };
}

std::optional<SkillProfile> SkillProfile::fromConfigJson(const QJsonObject &obj) {
    const QString path = obj.value("path").toString().trimmed();
    const QString app = obj.value("app").toString().trimmed();
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        if (auto reparsed = SkillCatalog::parseFile(path, app)) {
            if (!obj.value("name").toString().trimmed().isEmpty()) {
                reparsed->name = obj.value("name").toString().trimmed();
            }
            return reparsed;
        }
    }
    SkillProfile p;
    p.name = obj.value("name").toString().trimmed();
    p.app = app;
    p.path = path;
    p.description = obj.value("description").toString().trimmed();
    for (const QJsonValue &v : obj.value("prefixes").toArray()) {
        const QString pref = v.toString().trimmed();
        if (SkillCatalog::isSafePrefix(QProcess::splitCommand(pref)) && !p.prefixes.contains(pref)) {
            p.prefixes.append(pref);
        }
    }
    for (const QJsonValue &v : obj.value("commands").toArray()) {
        const QJsonObject co = v.toObject();
        const QString cmd = co.value("cmd").toString().trimmed();
        if (!cmd.isEmpty()) {
            p.commands.append(SkillCommand{cmd, co.value("desc").toString().trimmed()});
        }
    }
    if (p.name.isEmpty()) {
        return std::nullopt;
    }
    return p;
}

QStringList SkillCatalog::defaultSearchDirs() {
    const QString home = QDir::homePath();
    QStringList dirs{
        home + "/.agents/skills",
        home + "/.gemini/config/skills",
        home + "/.claude/skills",
        home + "/.codex/skills",
        "/usr/share/omarchy/default/agents/skills",
    };
    // Also scan every Omarchy shell plugin's skills/ directory (e.g. Uber TV, Uber Notebook).
    QDir pluginsDir(home + "/.config/omarchy/plugins");
    if (pluginsDir.exists()) {
        for (const QFileInfo &plug : pluginsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString skDir = plug.absoluteFilePath() + "/skills";
            if (QDir(skDir).exists()) {
                dirs.append(skDir);
            }
        }
    }
    return dirs;
}

std::optional<SkillProfile> SkillCatalog::parseFile(const QString &path, const QString &appOverride) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return std::nullopt;
    }
    const QString content = QString::fromUtf8(file.read(256 * 1024));
    if (content.trimmed().isEmpty()) {
        return std::nullopt;
    }

    QString frontmatter;
    QString body = content;
    if (content.startsWith("---\n") || content.startsWith("---\r\n")) {
        const qsizetype endIdx = content.indexOf("\n---", 3);
        if (endIdx > 0) {
            frontmatter = content.mid(4, endIdx - 4);
            body = content.mid(endIdx + 4);
        }
    }

    SkillProfile prof;
    prof.path = QFileInfo(path).canonicalFilePath();
    if (prof.path.isEmpty()) {
        prof.path = QFileInfo(path).absoluteFilePath();
    }

    // Parse YAML frontmatter name & description (supports single-line and folded '>'/'|' blocks).
    const QStringList fmLines = frontmatter.split('\n');
    bool inDesc = false;
    QStringList descLines;
    for (const QString &rawLine : fmLines) {
        const QString line = rawLine.endsWith('\r') ? rawLine.left(rawLine.size() - 1) : rawLine;
        if (inDesc) {
            if (line.startsWith(' ') || line.startsWith('\t') || line.trimmed().isEmpty()) {
                if (!line.trimmed().isEmpty()) {
                    descLines.append(line.trimmed());
                }
                continue;
            }
            inDesc = false;
        }
        if (line.startsWith("name:")) {
            prof.name = line.mid(5).trimmed();
            prof.name.remove('"');
            prof.name.remove('\'');
        } else if (line.startsWith("description:")) {
            const QString rest = line.mid(12).trimmed();
            if (rest == ">" || rest == "|" || rest == ">-" || rest == "|-" || rest.isEmpty()) {
                inDesc = true;
            } else {
                QString clean = rest;
                clean.remove('"');
                descLines.append(clean);
            }
        }
    }
    prof.description = truncateClean(descLines.join(' '), 280);

    if (prof.name.isEmpty()) {
        prof.name = QFileInfo(QFileInfo(path).dir().path()).fileName().toLower();
    }
    prof.name = prof.name.toLower();
    prof.app = appOverride.trimmed().isEmpty() ? cleanHeadingApp(body) : appOverride.trimmed();
    if (prof.app.isEmpty()) {
        prof.app = prof.name;
    }

    // Extract commands from:
    //  1. Markdown tables: | `cmd args` | description |
    //  2. Bullet lines: - `cmd args` — description
    //  3. Fenced shell code blocks (```sh / ```bash / ```zsh / ```shell): cmd args # description
    static const QRegularExpression tableRe("^\\|\\s*`([^`\\n]+)`\\s*\\|\\s*([^|\\n]+)\\|?");
    static const QRegularExpression bulletRe("^\\s*[-*]\\s*`([^`\\n]+)`\\s*(?:[:—–-]|\\s)+(.+)$");
    static const QRegularExpression headingRe("^#{1,3}\\s+(.+)$");

    QSet<QString> seenCmds;
    QMap<QString, int> twoTokCounts;
    QMap<QString, int> oneTokCounts;

    bool inShellFence = false;
    QString currentHeading;

    auto stripInlineComment = [](const QString &line, QString *commentOut) -> QString {
        bool inSingle = false;
        bool inDouble = false;
        for (qsizetype i = 0; i < line.size(); ++i) {
            const QChar c = line[i];
            if (c == '\'' && !inDouble) {
                inSingle = !inSingle;
            } else if (c == '"' && !inSingle) {
                inDouble = !inDouble;
            } else if (c == '#' && !inSingle && !inDouble && (i == 0 || line[i - 1].isSpace())) {
                if (commentOut) {
                    *commentOut = line.mid(i + 1).trimmed();
                }
                return line.left(i).trimmed();
            }
        }
        return line.trimmed();
    };

    const QStringList bodyLines = body.split('\n');
    for (const QString &rawLine : bodyLines) {
        const QString line = rawLine.trimmed();
        if (line.startsWith("```")) {
            if (inShellFence) {
                inShellFence = false;
            } else {
                const QString lang = line.mid(3).trimmed().toLower();
                inShellFence = (lang == "sh" || lang == "bash" || lang == "zsh" || lang == "shell");
            }
            continue;
        }

        if (!inShellFence) {
            if (const auto hm = headingRe.match(line); hm.hasMatch()) {
                currentHeading = hm.captured(1).trimmed();
                continue;
            }
        }

        QString cmd;
        QString desc;
        if (inShellFence) {
            if (line.isEmpty() || line.startsWith('#') || line.endsWith('\\')) {
                continue;
            }
            QString cleaned = line;
            if (cleaned.startsWith("$ ")) {
                cleaned = cleaned.mid(2).trimmed();
            }
            cmd = stripInlineComment(cleaned, &desc);
            if (desc.isEmpty()) {
                desc = currentHeading;
            }
        } else {
            auto tm = tableRe.match(line);
            if (tm.hasMatch()) {
                cmd = tm.captured(1).trimmed();
                desc = tm.captured(2).trimmed();
            } else {
                auto bm = bulletRe.match(line);
                if (bm.hasMatch()) {
                    cmd = bm.captured(1).trimmed();
                    desc = bm.captured(2).trimmed();
                }
            }
        }
        if (cmd.isEmpty() || cmd.contains('\n') || cmd.contains("&&") || cmd.contains("||")
            || cmd.contains(';') || cmd.contains('|')) {
            continue;
        }
        const QStringList toks = QProcess::splitCommand(cmd);
        if (toks.isEmpty() || !isLiteralToken(toks[0]) || isForbiddenBinary(toks[0])) {
            continue;
        }
        // Only treat as a CLI command if it has at least 2 tokens (binary + subcommand/arg)
        // or starts with an explicit known CLI binary (contains '-' or looks like a command).
        if (toks.size() < 2) {
            continue;
        }
        if (!seenCmds.contains(cmd) && prof.commands.size() < 80) {
            seenCmds.insert(cmd);
            prof.commands.append(SkillCommand{cmd, truncateClean(desc, 120)});
        }
        oneTokCounts[toks[0]] += 1;
        if (toks.size() >= 2 && isLiteralToken(toks[1])) {
            twoTokCounts[toks[0] + " " + toks[1]] += 1;
        }
    }

    // Infer safe allowlisted prefixes: prefer tight 2-token prefixes (e.g. "omarchy-shell om-pg")
    // when virtually all commands for a binary share one subcommand (>=85%); otherwise allow the
    // safe binary itself (e.g. "herdr-app" for ls/status/commands/do).
    QSet<QString> binariesWithTightPrefix;
    for (auto it = twoTokCounts.constBegin(); it != twoTokCounts.constEnd(); ++it) {
        const QStringList toks = it.key().split(' ');
        if (it.value() >= 2 && isSafePrefix(toks)) {
            const int binTotal = oneTokCounts.value(toks[0]);
            if (binTotal > 0 && it.value() * 100 >= binTotal * 85) {
                if (!prof.prefixes.contains(it.key())) {
                    prof.prefixes.append(it.key());
                }
                binariesWithTightPrefix.insert(toks[0]);
            }
        }
    }
    for (auto it = oneTokCounts.constBegin(); it != oneTokCounts.constEnd(); ++it) {
        if (binariesWithTightPrefix.contains(it.key())) {
            continue;
        }
        if (isSafePrefix({it.key()}) && !prof.prefixes.contains(it.key())) {
            prof.prefixes.append(it.key());
        }
    }
    prof.prefixes.sort();
    return prof;
}

QList<SkillProfile> SkillCatalog::discover(const QStringList &dirs) {
    const QStringList searchDirs = dirs.isEmpty() ? defaultSearchDirs() : dirs;
    QList<SkillProfile> result;
    QSet<QString> seenNames;

    for (const QString &dirPath : searchDirs) {
        QDir root(dirPath);
        if (!root.exists()) {
            continue;
        }
        const QFileInfoList subdirs = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &sub : subdirs) {
            const QString skillFile = sub.absoluteFilePath() + "/SKILL.md";
            if (!QFileInfo::exists(skillFile)) {
                continue;
            }
            if (auto prof = parseFile(skillFile)) {
                if (!prof->name.isEmpty() && !seenNames.contains(prof->name)) {
                    seenNames.insert(prof->name);
                    result.append(*prof);
                }
            }
        }
    }

    std::sort(result.begin(), result.end(), [](const SkillProfile &a, const SkillProfile &b) {
        // Put executable CLI skills (with extracted commands/prefixes) first!
        const bool aExec = !a.prefixes.isEmpty() && !a.commands.isEmpty();
        const bool bExec = !b.prefixes.isEmpty() && !b.commands.isEmpty();
        if (aExec != bExec) {
            return aExec > bExec;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return result;
}
