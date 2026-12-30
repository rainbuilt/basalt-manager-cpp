#include "core/XdgPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStandardPaths>

namespace bm {

namespace {

QString envOrDefault(const char *varName, const QString &fallbackRel) {
    const QString val = qEnvironmentVariable(varName).trimmed();
    if (!val.isEmpty() && QDir::isAbsolutePath(val)) {
        return QDir::cleanPath(val);
    }
    return QDir::cleanPath(QDir::homePath() + QLatin1Char('/') + fallbackRel);
}

} // namespace

QString XdgPaths::home() {
    return QDir::homePath();
}

QString XdgPaths::configHome() {
    return envOrDefault("XDG_CONFIG_HOME", QStringLiteral(".config"));
}

QString XdgPaths::dataHome() {
    return envOrDefault("XDG_DATA_HOME", QStringLiteral(".local/share"));
}

QString XdgPaths::stateHome() {
    return envOrDefault("XDG_STATE_HOME", QStringLiteral(".local/state"));
}

QString XdgPaths::cacheHome() {
    return envOrDefault("XDG_CACHE_HOME", QStringLiteral(".cache"));
}

QString XdgPaths::runtimeDir() {
    const QString val = qEnvironmentVariable("XDG_RUNTIME_DIR").trimmed();
    if (!val.isEmpty() && QDir(val).exists()) {
        return QDir::cleanPath(val);
    }
    return QDir::tempPath();
}

QString XdgPaths::localBinDir() {
    return QDir::cleanPath(home() + QStringLiteral("/.local/bin"));
}

QString XdgPaths::basaltConfigDir() {
    return configHome() + QStringLiteral("/basalt");
}

QString XdgPaths::basaltConfigFile() {
    return basaltConfigDir() + QStringLiteral("/basalt_config.json");
}

QString XdgPaths::basaltDataDir() {
    return dataHome() + QStringLiteral("/basalt");
}

QString XdgPaths::basaltRuntimeDir() {
    return basaltDataDir() + QStringLiteral("/runtime");
}

QString XdgPaths::basaltLibDir() {
    return basaltDataDir() + QStringLiteral("/lib");
}

QString XdgPaths::basaltModelsDir() {
    return basaltDataDir() + QStringLiteral("/models");
}

QString XdgPaths::basaltCacheDir() {
    return cacheHome() + QStringLiteral("/basalt");
}

QString XdgPaths::basaltBinPath() {
    return basaltRuntimeDir() + QStringLiteral("/bin/basalt");
}

QString XdgPaths::basaltBenchBinPath() {
    return basaltRuntimeDir() + QStringLiteral("/bin/basalt-bench");
}

QString XdgPaths::basaltProbeBinPath() {
    return basaltRuntimeDir() + QStringLiteral("/bin/basalt-probe");
}

QString XdgPaths::systemdUserDir() {
    return configHome() + QStringLiteral("/systemd/user");
}

QString XdgPaths::systemdUnitFile(const QString &serviceName) {
    QString unit = serviceName.trimmed();
    if (unit.isEmpty()) {
        unit = QStringLiteral("basalt");
    }
    if (!unit.endsWith(QStringLiteral(".service"))) {
        unit += QStringLiteral(".service");
    }
    return systemdUserDir() + QLatin1Char('/') + unit;
}

QString XdgPaths::autostartDesktopFile() {
    return configHome() + QStringLiteral("/autostart/basalt-manager.desktop");
}

QString XdgPaths::applicationsDir() {
    return dataHome() + QStringLiteral("/applications");
}

QString XdgPaths::managerConfigDir() {
    return configHome() + QStringLiteral("/basalt-manager");
}

QString XdgPaths::managerConfigFile() {
    return managerConfigDir() + QStringLiteral("/config.json");
}

QString XdgPaths::managerStateDir() {
    return stateHome() + QStringLiteral("/basalt-manager");
}

QString XdgPaths::partialsStateFile() {
    return managerStateDir() + QStringLiteral("/partials.json");
}

QString XdgPaths::benchHistoryFile() {
    return managerStateDir() + QStringLiteral("/bench_history.json");
}

QString XdgPaths::managerCacheDir() {
    return cacheHome() + QStringLiteral("/basalt-manager");
}

QString XdgPaths::singleInstanceLockFile() {
    return runtimeDir() + QStringLiteral("/basalt-manager.lock");
}

QString XdgPaths::expandPath(const QString &path) {
    QString p = path.trimmed();
    if (p.isEmpty()) {
        return p;
    }
    if (p == QStringLiteral("~")) {
        return home();
    }
    if (p.startsWith(QStringLiteral("~/"))) {
        return QDir::cleanPath(home() + p.mid(1));
    }
    return QDir::cleanPath(p);
}

QStringList XdgPaths::localeSearchDirs(const QString &customDir) {
    QStringList dirs;
    auto appendIfDir = [&dirs](const QString &candidate) {
        if (candidate.isEmpty()) {
            return;
        }
        const QString clean = QDir::cleanPath(expandPath(candidate));
        if (QDir(clean).exists() && !dirs.contains(clean)) {
            dirs.append(clean);
        }
    };

    // Lower priority first, higher priority overrides later
    const QString exeDir = QCoreApplication::applicationDirPath();
    appendIfDir(exeDir + QStringLiteral("/../share/basalt-manager/locales"));
    appendIfDir(exeDir + QStringLiteral("/locales"));
    appendIfDir(QDir::currentPath() + QStringLiteral("/locales"));
    appendIfDir(dataHome() + QStringLiteral("/basalt-manager/locales"));
    appendIfDir(customDir);

    const QString envOverride = qEnvironmentVariable("BASALT_LOCALES").trimmed();
    appendIfDir(envOverride);

    return dirs;
}

QString XdgPaths::formatBytes(qint64 bytes) {
    if (bytes < 0) {
        return QStringLiteral("—");
    }
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = kKiB * 1024.0;
    constexpr double kGiB = kMiB * 1024.0;
    constexpr double kTiB = kGiB * 1024.0;

    const double v = static_cast<double>(bytes);
    if (v >= kTiB) {
        return QString::number(v / kTiB, 'f', 2) + QStringLiteral(" TiB");
    }
    if (v >= kGiB) {
        return QString::number(v / kGiB, 'f', 2) + QStringLiteral(" GiB");
    }
    if (v >= kMiB) {
        return QString::number(v / kMiB, 'f', 1) + QStringLiteral(" MiB");
    }
    if (v >= kKiB) {
        return QString::number(v / kKiB, 'f', 1) + QStringLiteral(" KiB");
    }
    return QString::number(bytes) + QStringLiteral(" B");
}

} // namespace bm
