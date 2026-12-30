#pragma once

#include <QString>
#include <QStringList>

namespace bm {

struct XdgPaths {
    static QString home();
    static QString configHome();
    static QString dataHome();
    static QString stateHome();
    static QString cacheHome();
    static QString runtimeDir();
    static QString localBinDir();

    // Basalt engine & models layout (strict XDG)
    static QString basaltConfigDir();      // $XDG_CONFIG_HOME/basalt
    static QString basaltConfigFile();     // $XDG_CONFIG_HOME/basalt/basalt_config.json
    static QString basaltDataDir();        // $XDG_DATA_HOME/basalt
    static QString basaltRuntimeDir();     // $XDG_DATA_HOME/basalt/runtime
    static QString basaltLibDir();         // $XDG_DATA_HOME/basalt/lib (isolated CUDA 13 libs)
    static QString basaltModelsDir();      // $XDG_DATA_HOME/basalt/models
    static QString basaltCacheDir();       // $XDG_CACHE_HOME/basalt
    static QString basaltBinPath();        // $XDG_DATA_HOME/basalt/runtime/bin/basalt
    static QString basaltBenchBinPath();   // $XDG_DATA_HOME/basalt/runtime/bin/basalt-bench
    static QString basaltProbeBinPath();   // $XDG_DATA_HOME/basalt/runtime/bin/basalt-probe

    // systemd --user unit & desktop integration
    static QString systemdUserDir();       // $XDG_CONFIG_HOME/systemd/user
    static QString systemdUnitFile(const QString &serviceName = QStringLiteral("basalt"));
    static QString autostartDesktopFile(); // $XDG_CONFIG_HOME/autostart/basalt-manager.desktop
    static QString applicationsDir();      // $XDG_DATA_HOME/applications

    // Manager app config / state / cache
    static QString managerConfigDir();     // $XDG_CONFIG_HOME/basalt-manager
    static QString managerConfigFile();    // $XDG_CONFIG_HOME/basalt-manager/config.json
    static QString managerStateDir();      // $XDG_STATE_HOME/basalt-manager
    static QString partialsStateFile();    // $XDG_STATE_HOME/basalt-manager/partials.json
    static QString benchHistoryFile();     // $XDG_STATE_HOME/basalt-manager/bench_history.json
    static QString managerCacheDir();      // $XDG_CACHE_HOME/basalt-manager
    static QString singleInstanceLockFile();

    // Utilities
    static QString expandPath(const QString &path);
    static QStringList localeSearchDirs(const QString &customDir = QString());
    static QString formatBytes(qint64 bytes);
};

} // namespace bm
