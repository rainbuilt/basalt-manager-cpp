#pragma once

#include <QJsonObject>
#include <QString>

namespace bm {

struct AppConfig {
    QString serviceName = QStringLiteral("basalt");
    QString runtimeDir;        // default: ~/.local/share/basalt/runtime
    QString libDir;            // default: ~/.local/share/basalt/lib
    QString modelsDir;         // default: ~/.local/share/basalt/models
    QString basaltConfigPath;  // default: ~/.config/basalt/basalt_config.json
    QString hfOwner = QStringLiteral("jesdga");
    QString engineRepo = QStringLiteral("https://github.com/jesdga95/basalt");
    QString language = QStringLiteral("auto");
    QString localesDir;
    QString trayIconTheme = QStringLiteral("auto"); // auto, color, dark, light
    QString trayClickAction = QStringLiteral("dashboard"); // dashboard, models, logs, web_console, menu
    bool autostartApp = false;
    bool autostartEngine = false;
    QString autostartModel; // empty = none, or alias
    bool autoCheckUpdates = true;
    int updateCheckHours = 24;
    int keepPrevVersions = 1;
    bool minimizeToTrayOnClose = true;
    bool showSystemdNotifications = true;
    QString pinnedVersion; // non-empty when user explicitly downgraded

    static AppConfig load(const QString &path = QString());
    bool save(const QString &path = QString(), QString *errorOut = nullptr) const;

    QString effectiveRuntimeDir() const;
    QString effectiveLibDir() const;
    QString effectiveModelsDir() const;
    QString effectiveBasaltConfigPath() const;
    QString effectiveServiceUnit() const;

    static bool isAutostartInstalled();
    static bool setAutostartInstalled(bool enabled, const QString &execPath, QString *errorOut = nullptr);
};

} // namespace bm
