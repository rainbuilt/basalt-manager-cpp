#include "core/SystemdUser.h"

#include "core/AppConfig.h"
#include "core/XdgPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

namespace bm {

CmdResult SystemdUser::run(const QString &program, const QStringList &args,
                           const QProcessEnvironment &env, int timeoutMs) {
    CmdResult res;
    QProcess proc;
    proc.setProcessEnvironment(env);
    proc.start(program, args);
    if (!proc.waitForStarted(3000)) {
        res.stdErr = proc.errorString();
        return res;
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(2000);
        res.exitCode = 124;
        res.stdErr = QStringLiteral("Timed out waiting for %1").arg(program);
        return res;
    }
    res.exitCode = (proc.exitStatus() == QProcess::NormalExit) ? proc.exitCode() : -1;
    res.stdOut = QString::fromUtf8(proc.readAllStandardOutput());
    res.stdErr = QString::fromUtf8(proc.readAllStandardError());
    return res;
}

QProcessEnvironment SystemdUser::runtimeEnv(const AppConfig &cfg) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), XdgPaths::configHome());
    env.insert(QStringLiteral("XDG_DATA_HOME"), XdgPaths::dataHome());
    env.insert(QStringLiteral("XDG_STATE_HOME"), XdgPaths::stateHome());
    env.insert(QStringLiteral("XDG_CACHE_HOME"), XdgPaths::cacheHome());

    const QString libDir = cfg.effectiveLibDir();
    const QString existing = env.value(QStringLiteral("LD_LIBRARY_PATH"));
    if (!existing.split(QLatin1Char(':'), Qt::SkipEmptyParts).contains(libDir)) {
        env.insert(QStringLiteral("LD_LIBRARY_PATH"),
                   existing.isEmpty() ? libDir : (libDir + QLatin1Char(':') + existing));
    }
    return env;
}

QString SystemdUser::serviceState(const QString &unitName) {
    const auto r = run(QStringLiteral("systemctl"),
                       {QStringLiteral("--user"), QStringLiteral("is-active"), unitName},
                       QProcessEnvironment::systemEnvironment(), 5000);
    const QString st = r.stdOut.trimmed();
    if (st == QStringLiteral("active") || st == QStringLiteral("inactive") ||
        st == QStringLiteral("failed") || st == QStringLiteral("activating") ||
        st == QStringLiteral("deactivating")) {
        return st;
    }
    return r.ok() ? QStringLiteral("active") : QStringLiteral("inactive");
}

bool SystemdUser::isServiceEnabled(const QString &unitName) {
    const auto r = run(QStringLiteral("systemctl"),
                       {QStringLiteral("--user"), QStringLiteral("is-enabled"), unitName},
                       QProcessEnvironment::systemEnvironment(), 5000);
    return r.ok() && r.stdOut.trimmed() == QStringLiteral("enabled");
}

bool SystemdUser::unitFileExists(const QString &unitName) {
    return QFileInfo::exists(XdgPaths::systemdUnitFile(unitName));
}

CmdResult SystemdUser::start(const QString &unitName) {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), unitName},
               QProcessEnvironment::systemEnvironment(), 30000);
}

CmdResult SystemdUser::stop(const QString &unitName) {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("stop"), unitName},
               QProcessEnvironment::systemEnvironment(), 30000);
}

CmdResult SystemdUser::restart(const QString &unitName) {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("restart"), unitName},
               QProcessEnvironment::systemEnvironment(), 30000);
}

CmdResult SystemdUser::enable(const QString &unitName) {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("enable"), unitName},
               QProcessEnvironment::systemEnvironment(), 10000);
}

CmdResult SystemdUser::disable(const QString &unitName) {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("disable"), unitName},
               QProcessEnvironment::systemEnvironment(), 10000);
}

CmdResult SystemdUser::daemonReload() {
    return run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("daemon-reload")},
               QProcessEnvironment::systemEnvironment(), 10000);
}

QString SystemdUser::fetchJournalTail(const QString &unitName, int lines) {
    const auto r = run(
        QStringLiteral("journalctl"),
        {
            QStringLiteral("--user"),
            QStringLiteral("-u"), unitName,
            QStringLiteral("-n"), QString::number(qBound(10, lines, 5000)),
            QStringLiteral("--no-pager"),
            QStringLiteral("-o"), QStringLiteral("short-iso"),
        },
        QProcessEnvironment::systemEnvironment(),
        8000
    );
    if (!r.ok() && !r.stdErr.trimmed().isEmpty()) {
        return r.stdErr.trimmed();
    }
    return r.stdOut.trimmed();
}

QString SystemdUser::renderUnitFile(const AppConfig &cfg) {
    const QString bin = cfg.effectiveRuntimeDir() + QStringLiteral("/bin/basalt");
    const QString conf = cfg.effectiveBasaltConfigPath();
    const QString libDir = cfg.effectiveLibDir();
    const QString runtimeDir = cfg.effectiveRuntimeDir();

    return QStringLiteral(
        "[Unit]\n"
        "Description=Basalt Local LLM Inference Server (XDG User Service)\n"
        "Documentation=https://github.com/jesdga95/basalt\n"
        "After=network-online.target\n"
        "\n"
        "[Service]\n"
        "Type=simple\n"
        "WorkingDirectory=%1\n"
        "Environment=XDG_CONFIG_HOME=%2\n"
        "Environment=XDG_DATA_HOME=%3\n"
        "Environment=XDG_STATE_HOME=%4\n"
        "Environment=XDG_CACHE_HOME=%5\n"
        "Environment=LD_LIBRARY_PATH=%6\n"
        "Environment=PYTHONUNBUFFERED=1\n"
        "ExecStart=%7 serve --config %8\n"
        "Restart=on-failure\n"
        "RestartSec=5\n"
        "TimeoutStopSec=30\n"
        "\n"
        "[Install]\n"
        "WantedBy=default.target\n"
    ).arg(runtimeDir,
          XdgPaths::configHome(),
          XdgPaths::dataHome(),
          XdgPaths::stateHome(),
          XdgPaths::cacheHome(),
          libDir,
          bin,
          conf);
}

bool SystemdUser::writeUnitFileAndReload(const AppConfig &cfg, QString *errorOut) {
    const QString unitPath = XdgPaths::systemdUnitFile(cfg.serviceName);
    QDir().mkpath(QFileInfo(unitPath).absolutePath());
    QSaveFile sf(unitPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    sf.write(renderUnitFile(cfg).toUtf8());
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    const auto r = daemonReload();
    if (!r.ok() && errorOut) {
        *errorOut = r.stdErr.trimmed();
        return false;
    }
    return true;
}

bool SystemdUser::installCliWrappers(const AppConfig &cfg, QString *errorOut) {
    const QString binDir = XdgPaths::localBinDir();
    QDir().mkpath(binDir);
    const QString runtimeDir = cfg.effectiveRuntimeDir();
    const QString libDir = cfg.effectiveLibDir();

    const QStringList tools = {
        QStringLiteral("basalt"),
        QStringLiteral("basalt-bench"),
        QStringLiteral("basalt-probe"),
    };

    for (const QString &tool : tools) {
        const QString targetBin = runtimeDir + QStringLiteral("/bin/") + tool;
        if (!QFileInfo::exists(targetBin)) {
            continue;
        }
        const QString wrapperPath = binDir + QLatin1Char('/') + tool;
        const QString script = QStringLiteral(
            "#!/usr/bin/env bash\n"
            "set -euo pipefail\n"
            "export LD_LIBRARY_PATH=\"%1${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\"\n"
            "exec \"%2\" \"$@\"\n"
        ).arg(libDir, targetBin);

        QSaveFile sf(wrapperPath);
        if (!sf.open(QIODevice::WriteOnly)) {
            if (errorOut) *errorOut = sf.errorString();
            return false;
        }
        sf.write(script.toUtf8());
        if (!sf.commit()) {
            if (errorOut) *errorOut = sf.errorString();
            return false;
        }
        QFile::setPermissions(
            wrapperPath,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                QFileDevice::ReadOther | QFileDevice::ExeOther
        );
    }
    return true;
}

QString SystemdUser::detectLocalEngineVersion(const AppConfig &cfg) {
    const QString runtimeDir = cfg.effectiveRuntimeDir();
    static const QRegularExpression verRe(QStringLiteral("(v?\\d+\\.\\d+\\.\\d+(?:[-+][0-9A-Za-z.-]+)?)"));

    // 1. Check VERSION file if present
    QFile verFile(runtimeDir + QStringLiteral("/VERSION"));
    if (verFile.exists() && verFile.open(QIODevice::ReadOnly)) {
        const auto m = verRe.match(QString::fromUtf8(verFile.readAll()));
        if (m.hasMatch()) return m.captured(1);
    }

    // 2. Query binary directly with runtime LD_LIBRARY_PATH
    const QString bin = runtimeDir + QStringLiteral("/bin/basalt");
    if (QFileInfo::exists(bin)) {
        const auto env = runtimeEnv(cfg);
        const auto r = run(bin, {QStringLiteral("--version")}, env, 4000);
        const QString combined = r.stdOut + QLatin1Char('\n') + r.stdErr;
        const auto m = verRe.match(combined);
        if (m.hasMatch()) return m.captured(1);
    }

    // 3. Fallback: pyproject.toml version
    QFile pyproject(runtimeDir + QStringLiteral("/pyproject.toml"));
    if (pyproject.exists() && pyproject.open(QIODevice::ReadOnly)) {
        const auto m = QRegularExpression(QStringLiteral("version\\s*=\\s*\"([^\"]+)\""))
                           .match(QString::fromUtf8(pyproject.readAll()));
        if (m.hasMatch()) return QStringLiteral("v") + m.captured(1);
    }
    return {};
}

} // namespace bm
