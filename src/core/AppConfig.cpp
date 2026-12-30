#include "core/AppConfig.h"

#include "core/XdgPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace bm {

AppConfig AppConfig::load(const QString &path) {
    AppConfig cfg;
    const QString filePath = path.isEmpty() ? XdgPaths::managerConfigFile() : XdgPaths::expandPath(path);
    QFile f(filePath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        return cfg;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return cfg;
    }
    const QJsonObject o = doc.object();
    auto str = [&](const char *k, const QString &def) {
        return o.contains(QLatin1String(k)) ? o.value(QLatin1String(k)).toString(def) : def;
    };
    cfg.serviceName = str("service_name", cfg.serviceName);
    cfg.runtimeDir = str("runtime_dir", QString());
    cfg.libDir = str("lib_dir", QString());
    cfg.modelsDir = str("models_dir", QString());
    cfg.basaltConfigPath = str("basalt_config", QString());
    cfg.hfOwner = str("hf_owner", cfg.hfOwner);
    cfg.engineRepo = str("engine_repo", cfg.engineRepo);
    cfg.language = str("language", cfg.language);
    cfg.localesDir = str("locales_dir", QString());
    cfg.trayIconTheme = str("tray_icon_theme", cfg.trayIconTheme);
    cfg.trayClickAction = str("tray_click_action", cfg.trayClickAction);
    cfg.autostartApp = o.value(QStringLiteral("autostart_app")).toBool(isAutostartInstalled());
    cfg.autostartEngine = o.value(QStringLiteral("autostart_engine")).toBool(false);
    cfg.autostartModel = str("autostart_model", QString());
    cfg.autoCheckUpdates = o.value(QStringLiteral("auto_check_updates")).toBool(true);
    cfg.updateCheckHours = qBound(1, o.value(QStringLiteral("update_check_hours")).toInt(24), 720);
    cfg.keepPrevVersions = qBound(0, o.value(QStringLiteral("keep_prev_versions")).toInt(1), 10);
    cfg.minimizeToTrayOnClose = o.value(QStringLiteral("minimize_to_tray")).toBool(true);
    cfg.showSystemdNotifications = o.value(QStringLiteral("notifications")).toBool(true);
    cfg.pinnedVersion = str("pinned_version", QString());
    return cfg;
}

bool AppConfig::save(const QString &path, QString *errorOut) const {
    const QString filePath = path.isEmpty() ? XdgPaths::managerConfigFile() : XdgPaths::expandPath(path);
    QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());

    QJsonObject o;
    o.insert(QStringLiteral("service_name"), serviceName);
    o.insert(QStringLiteral("runtime_dir"), runtimeDir);
    o.insert(QStringLiteral("lib_dir"), libDir);
    o.insert(QStringLiteral("models_dir"), modelsDir);
    o.insert(QStringLiteral("basalt_config"), basaltConfigPath);
    o.insert(QStringLiteral("hf_owner"), hfOwner);
    o.insert(QStringLiteral("engine_repo"), engineRepo);
    o.insert(QStringLiteral("language"), language);
    o.insert(QStringLiteral("locales_dir"), localesDir);
    o.insert(QStringLiteral("tray_icon_theme"), trayIconTheme);
    o.insert(QStringLiteral("tray_click_action"), trayClickAction);
    o.insert(QStringLiteral("autostart_app"), autostartApp);
    o.insert(QStringLiteral("autostart_engine"), autostartEngine);
    o.insert(QStringLiteral("autostart_model"), autostartModel);
    o.insert(QStringLiteral("auto_check_updates"), autoCheckUpdates);
    o.insert(QStringLiteral("update_check_hours"), updateCheckHours);
    o.insert(QStringLiteral("keep_prev_versions"), keepPrevVersions);
    o.insert(QStringLiteral("minimize_to_tray"), minimizeToTrayOnClose);
    o.insert(QStringLiteral("notifications"), showSystemdNotifications);
    o.insert(QStringLiteral("pinned_version"), pinnedVersion);

    QSaveFile sf(filePath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    sf.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    return true;
}

QString AppConfig::effectiveRuntimeDir() const {
    return runtimeDir.trimmed().isEmpty() ? XdgPaths::basaltRuntimeDir() : XdgPaths::expandPath(runtimeDir);
}

QString AppConfig::effectiveLibDir() const {
    return libDir.trimmed().isEmpty() ? XdgPaths::basaltLibDir() : XdgPaths::expandPath(libDir);
}

QString AppConfig::effectiveModelsDir() const {
    return modelsDir.trimmed().isEmpty() ? XdgPaths::basaltModelsDir() : XdgPaths::expandPath(modelsDir);
}

QString AppConfig::effectiveBasaltConfigPath() const {
    return basaltConfigPath.trimmed().isEmpty() ? XdgPaths::basaltConfigFile() : XdgPaths::expandPath(basaltConfigPath);
}

QString AppConfig::effectiveServiceUnit() const {
    QString s = serviceName.trimmed();
    if (s.isEmpty()) s = QStringLiteral("basalt");
    if (!s.endsWith(QStringLiteral(".service"))) s += QStringLiteral(".service");
    return s;
}

bool AppConfig::isAutostartInstalled() {
    return QFileInfo::exists(XdgPaths::autostartDesktopFile());
}

bool AppConfig::setAutostartInstalled(bool enabled, const QString &execPath, QString *errorOut) {
    const QString desktopPath = XdgPaths::autostartDesktopFile();
    if (!enabled) {
        if (!QFileInfo::exists(desktopPath)) return true;
        if (!QFile::remove(desktopPath)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to remove autostart desktop file.");
            return false;
        }
        return true;
    }
    QDir().mkpath(QFileInfo(desktopPath).absolutePath());
    QSaveFile sf(desktopPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    const QString iconPng = XdgPaths::dataHome() + QStringLiteral("/icons/hicolor/256x256/apps/basalt-manager.png");
    const QString iconVal = QFileInfo::exists(iconPng) ? iconPng : QStringLiteral("basalt-manager");
    const QString content = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Basalt Manager\n"
        "Comment=Tray and control center for the Basalt local LLM inference engine\n"
        "Exec=%1 --tray\n"
        "Icon=%2\n"
        "Terminal=false\n"
        "Categories=Utility;Development;\n"
        "StartupWMClass=basalt-manager\n"
        "X-GNOME-Autostart-enabled=true\n"
    ).arg(execPath, iconVal);
    sf.write(content.toUtf8());
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    return true;
}

} // namespace bm
