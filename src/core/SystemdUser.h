#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace bm {

struct AppConfig;

struct CmdResult {
    int exitCode = -1;
    QString stdOut;
    QString stdErr;
    bool ok() const { return exitCode == 0; }
};

class SystemdUser {
public:
    static CmdResult run(const QString &program, const QStringList &args,
                         const QProcessEnvironment &env = QProcessEnvironment::systemEnvironment(),
                         int timeoutMs = 15000);

    static QProcessEnvironment runtimeEnv(const AppConfig &cfg);

    static QString serviceState(const QString &unitName);   // active / inactive / failed / activating / deactivating
    static bool isServiceEnabled(const QString &unitName);
    static bool unitFileExists(const QString &unitName);

    static CmdResult start(const QString &unitName);
    static CmdResult stop(const QString &unitName);
    static CmdResult restart(const QString &unitName);
    static CmdResult enable(const QString &unitName);
    static CmdResult disable(const QString &unitName);
    static CmdResult daemonReload();

    static QString fetchJournalTail(const QString &unitName, int lines = 200);

    // XDG unit + CLI wrappers generation (zero sudo!)
    static QString renderUnitFile(const AppConfig &cfg);
    static bool writeUnitFileAndReload(const AppConfig &cfg, QString *errorOut = nullptr);
    static bool installCliWrappers(const AppConfig &cfg, QString *errorOut = nullptr);
    static QString detectLocalEngineVersion(const AppConfig &cfg);
};

} // namespace bm
