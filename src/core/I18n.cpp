#include "core/I18n.h"

#include "core/XdgPaths.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <algorithm>

namespace bm {

I18n::I18n(QObject *parent) : QObject(parent) {}

I18n &I18n::instance() {
    static I18n s_instance;
    return s_instance;
}

int I18n::loadCatalogs(const QString &customLocalesDir) {
    m_catalogs.clear();

    // Built-in English catalog
    LanguageCatalog en;
    en.code = QStringLiteral("en");
    en.name = QStringLiteral("English");
    m_catalogs.insert(en.code, en);

    const QStringList dirs = XdgPaths::localeSearchDirs(customLocalesDir);
    for (const QString &dirPath : dirs) {
        QDir dir(dirPath);
        const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Name);
        for (const QString &fileName : files) {
            QFile f(dir.filePath(fileName));
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject()) {
                continue;
            }
            const QJsonObject root = doc.object();
            const QString code = root.value(QStringLiteral("code")).toString().trimmed().toLower();
            const QString name = root.value(QStringLiteral("name")).toString().trimmed();
            const QJsonObject stringsObj = root.value(QStringLiteral("strings")).toObject();
            if (code.isEmpty() || stringsObj.isEmpty()) {
                continue;
            }

            LanguageCatalog &cat = m_catalogs[code];
            cat.code = code;
            if (!name.isEmpty()) {
                cat.name = name;
            } else if (cat.name.isEmpty()) {
                cat.name = code;
            }
            for (auto it = stringsObj.begin(); it != stringsObj.end(); ++it) {
                if (it.value().isString()) {
                    cat.strings.insert(it.key(), it.value().toString());
                }
            }
        }
    }

    return m_catalogs.size();
}

QVector<QPair<QString, QString>> I18n::availableLanguages() const {
    QVector<QPair<QString, QString>> out;
    out.reserve(m_catalogs.size());
    for (auto it = m_catalogs.constBegin(); it != m_catalogs.constEnd(); ++it) {
        out.append({it.value().code, it.value().name});
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
        return a.second.compare(b.second, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QString I18n::detectSystemLang() const {
    QString envLang = qEnvironmentVariable("LC_ALL");
    if (envLang.isEmpty()) envLang = qEnvironmentVariable("LC_MESSAGES");
    if (envLang.isEmpty()) envLang = qEnvironmentVariable("LANG");
    if (envLang.isEmpty()) envLang = QLocale::system().name();

    QString norm = envLang.section(QLatin1Char('.'), 0, 0).section(QLatin1Char('@'), 0, 0);
    norm.replace(QLatin1Char('_'), QLatin1Char('-'));
    const QString lower = norm.toLower();
    if (m_catalogs.contains(lower)) {
        return lower;
    }
    const QString base = lower.section(QLatin1Char('-'), 0, 0);
    if (m_catalogs.contains(base)) {
        return base;
    }
    return QStringLiteral("en");
}

QString I18n::resolveLang(const QString &pref) const {
    const QString p = pref.trimmed().toLower();
    if (p.isEmpty() || p == QStringLiteral("auto")) {
        return detectSystemLang();
    }
    if (m_catalogs.contains(p)) {
        return p;
    }
    const QString base = p.section(QLatin1Char('-'), 0, 0);
    if (m_catalogs.contains(base)) {
        return base;
    }
    return QStringLiteral("en");
}

QString I18n::setLanguage(const QString &pref, const QString &customLocalesDir) {
    if (!customLocalesDir.isEmpty() || m_catalogs.isEmpty()) {
        loadCatalogs(customLocalesDir);
    }
    m_preference = pref.trimmed().isEmpty() ? QStringLiteral("auto") : pref.trimmed();
    const QString resolved = resolveLang(m_preference);
    const bool changed = (resolved != m_currentCode);
    m_currentCode = resolved;
    if (changed) {
        emit languageChanged(m_currentCode);
    }
    return m_currentCode;
}

QString I18n::tr(const QString &englishKey) const {
    if (m_currentCode == QStringLiteral("en")) {
        return englishKey;
    }
    auto it = m_catalogs.constFind(m_currentCode);
    if (it != m_catalogs.constEnd()) {
        auto sIt = it->strings.constFind(englishKey);
        if (sIt != it->strings.constEnd() && !sIt->isEmpty()) {
            return *sIt;
        }
    }
    return englishKey;
}

QString I18n::trFmt(const QString &englishKey, const QMap<QString, QString> &args) const {
    QString text = tr(englishKey);
    for (auto it = args.constBegin(); it != args.constEnd(); ++it) {
        text.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value());
    }
    return text;
}

} // namespace bm
