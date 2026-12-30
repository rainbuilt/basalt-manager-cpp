#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

namespace bm {

struct LanguageCatalog {
    QString code;
    QString name;
    QHash<QString, QString> strings;
};

class I18n : public QObject {
    Q_OBJECT
public:
    static I18n &instance();

    int loadCatalogs(const QString &customLocalesDir = QString());
    QVector<QPair<QString, QString>> availableLanguages() const; // (code, displayName) sorted by displayName

    QString detectSystemLang() const;
    QString resolveLang(const QString &pref) const;
    QString setLanguage(const QString &pref, const QString &customLocalesDir = QString());
    QString currentLang() const { return m_currentCode; }
    QString currentPreference() const { return m_preference; }

    QString tr(const QString &englishKey) const;
    QString trFmt(const QString &englishKey, const QMap<QString, QString> &args) const;

signals:
    void languageChanged(const QString &langCode);

private:
    explicit I18n(QObject *parent = nullptr);

    QMap<QString, LanguageCatalog> m_catalogs; // keyed by lowercase code
    QString m_preference = QStringLiteral("auto");
    QString m_currentCode = QStringLiteral("en");
};

// Convenience free functions matching gettext-style call sites
inline QString T(const char *key) {
    return I18n::instance().tr(QString::fromUtf8(key));
}

inline QString T(const QString &key) {
    return I18n::instance().tr(key);
}

inline QString TF(const char *key, const QMap<QString, QString> &args) {
    return I18n::instance().trFmt(QString::fromUtf8(key), args);
}

// Escapes literal '&' as '&&' for Qt buttons, tabs, menus, and group box titles
inline QString TQ(const char *key) {
    QString s = T(key);
    s.replace(QLatin1Char('&'), QStringLiteral("&&"));
    return s;
}

} // namespace bm
