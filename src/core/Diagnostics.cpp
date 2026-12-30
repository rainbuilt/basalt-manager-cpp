#include "core/Diagnostics.h"

#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"

#include <QFileInfo>

namespace bm {

DiagnosticResult Diagnostics::runDoctor(const AppConfig &cfg) {
    const QString runtimeDir = cfg.effectiveRuntimeDir();
    const QString bin = runtimeDir + QStringLiteral("/bin/basalt");
    const auto env = SystemdUser::runtimeEnv(cfg);

    if (QFileInfo::exists(bin)) {
        const auto native = SystemdUser::run(bin, {QStringLiteral("doctor")}, env, 25000);
        const QString combined = (native.stdOut + QLatin1Char('\n') + native.stdErr).trimmed();
        if (native.ok() && !combined.contains(QStringLiteral("unknown"), Qt::CaseInsensitive) &&
            !combined.contains(QStringLiteral("usage:"), Qt::CaseInsensitive)) {
            return {true, combined};
        }
    }

    // Comprehensive fallback doctor (supports Basalt v0.7.x and missing installs)
    QStringList lines;
    bool allOk = true;

    if (!QFileInfo::exists(bin)) {
        allOk = false;
        lines.append(QStringLiteral("[FAIL] Basalt binary missing: %1").arg(bin));
    } else {
        const QString ver = SystemdUser::detectLocalEngineVersion(cfg);
        lines.append(QStringLiteral("[OK] Basalt binary: %1 (%2)").arg(bin, ver.isEmpty() ? QStringLiteral("unknown version") : ver));

        const auto ldd = SystemdUser::run(QStringLiteral("ldd"), {bin}, env, 8000);
        QStringList missing;
        for (const QString &l : ldd.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (l.contains(QStringLiteral("not found"))) missing.append(l.trimmed());
        }
        if (ldd.ok() && missing.isEmpty()) {
            lines.append(QStringLiteral("[OK] Shared libraries (CUDA 13 / cuBLAS 13): all resolved"));
        } else {
            allOk = false;
            lines.append(QStringLiteral("[FAIL] Missing shared libraries: %1").arg(missing.join(QStringLiteral(", "))));
        }
    }

    const HardwareInfo hw = HardwareInfo::detect();
    if (!hw.gpus.isEmpty()) {
        for (const auto &g : hw.gpus) {
            lines.append(QStringLiteral("[OK] GPU %1: %2 (%3 / %4 VRAM, sm %5, %6°C)")
                             .arg(g.index)
                             .arg(g.name,
                                  XdgPaths::formatBytes(g.vramUsedBytes),
                                  XdgPaths::formatBytes(g.vramTotalBytes),
                                  g.computeCap.isEmpty() ? QStringLiteral("?") : g.computeCap)
                             .arg(g.tempC));
        }
    } else {
        allOk = false;
        lines.append(QStringLiteral("[FAIL] GPU: nvidia-smi unavailable"));
    }

    const QString venvPy = runtimeDir + QStringLiteral("/.venv/bin/python");
    if (QFileInfo::exists(venvPy)) {
        const auto py = SystemdUser::run(venvPy, {QStringLiteral("-c"), QStringLiteral("import numpy, jinja2; print('ok')")}, env, 10000);
        if (py.ok()) {
            lines.append(QStringLiteral("[OK] Runtime Python .venv: %1").arg(venvPy));
        } else {
            allOk = false;
            lines.append(QStringLiteral("[FAIL] Runtime Python .venv check failed: %1").arg(py.stdErr.trimmed()));
        }
    } else {
        allOk = false;
        lines.append(QStringLiteral("[FAIL] Missing runtime Python .venv: %1").arg(venvPy));
    }

    const auto ff = SystemdUser::run(QStringLiteral("ldconfig"), {QStringLiteral("-p")}, QProcessEnvironment::systemEnvironment(), 5000);
    if (ff.ok() && ff.stdOut.contains(QStringLiteral("libavformat"))) {
        lines.append(QStringLiteral("[OK] FFmpeg runtime libraries: detected"));
    } else {
        lines.append(QStringLiteral("[WARN] FFmpeg runtime libraries not detected (video input disabled)"));
    }

    const QString unitPath = XdgPaths::systemdUnitFile(cfg.serviceName);
    if (QFileInfo::exists(unitPath)) {
        lines.append(QStringLiteral("[OK] systemd --user unit: %1 (state=%2)")
                         .arg(unitPath, SystemdUser::serviceState(cfg.effectiveServiceUnit())));
    } else {
        allOk = false;
        lines.append(QStringLiteral("[FAIL] systemd --user unit missing: %1").arg(unitPath));
    }

    const QString bCfgPath = cfg.effectiveBasaltConfigPath();
    const BasaltConfig bCfg = BasaltConfig::load(bCfgPath);
    if (bCfg.models.isEmpty()) {
        lines.append(QStringLiteral("[WARN] No models registered in %1").arg(bCfgPath));
    } else {
        for (const auto &m : bCfg.models) {
            const QString alias = m.value(QStringLiteral("alias")).toString();
            const QString mp = bCfg.resolveModelPath(m.value(QStringLiteral("model")).toString(), bCfgPath);
            QFileInfo fi(mp);
            if (fi.exists()) {
                lines.append(QStringLiteral("[OK] Model '%1': %2 (%3)").arg(alias, fi.fileName(), XdgPaths::formatBytes(fi.size())));
            } else {
                allOk = false;
                lines.append(QStringLiteral("[FAIL] Model '%1' missing: %2").arg(alias, mp));
            }
        }
    }

    return {allOk, lines.join(QLatin1Char('\n'))};
}

DiagnosticResult Diagnostics::runConfigCheck(const AppConfig &cfg) {
    const QString runtimeDir = cfg.effectiveRuntimeDir();
    const QString bin = runtimeDir + QStringLiteral("/bin/basalt");
    const QString cfgPath = cfg.effectiveBasaltConfigPath();
    auto env = SystemdUser::runtimeEnv(cfg);
    env.insert(QStringLiteral("PYTHONPATH"), runtimeDir);

    // 1. Native `basalt config check <file>` (v0.8.0+)
    if (QFileInfo::exists(bin)) {
        const auto native = SystemdUser::run(bin, {QStringLiteral("config"), QStringLiteral("check"), cfgPath}, env, 25000);
        const QString combined = (native.stdOut + QLatin1Char('\n') + native.stdErr).trimmed();
        if (!combined.contains(QStringLiteral("unknown command"), Qt::CaseInsensitive) &&
            !combined.contains(QStringLiteral("invalid choice"), Qt::CaseInsensitive) &&
            !combined.isEmpty()) {
            return {native.ok(), combined};
        }
    }

    // 2. Fallback Python serve.config validation (v0.7.x)
    const QString venvPy = runtimeDir + QStringLiteral("/.venv/bin/python");
    if (QFileInfo::exists(venvPy)) {
        const QString script = QStringLiteral(R"PY(
import sys
from serve.config import build_parser, model_settings, engine_flags_of, check_engine_flags
from serve.server import model_file_problems, check_settings, check_model_cache

cfg_path, engine_bin = sys.argv[1], sys.argv[2]
ap = build_parser()
try:
    settings = model_settings(ap, ["--config", cfg_path, "--engine-bin", engine_bin])
except ValueError as e:
    print(f"CONFIG ERROR: {e}")
    sys.exit(2)
problems = model_file_problems(settings)
if problems:
    for p in problems:
        print(f"FILE ERROR: {p}")
    sys.exit(2)
known = engine_flags_of(engine_bin)
for m, _, file_engine, cli_engine in settings:
    check_settings(m, file_engine, cli_engine)
    if known is not None:
        check_engine_flags(file_engine, known, f"--config {cfg_path}")
if settings:
    check_model_cache(settings[0][0], len(settings))
print(f"OK: {len(settings)} model(s) validated against Basalt engine flags.")
for m, _, _, _ in settings:
    print(f"  - {m.alias}: file={m.model} gpu={m.gpu} vision={m.vision}")
)PY");
        const auto res = SystemdUser::run(venvPy, {QStringLiteral("-c"), script, cfgPath, bin}, env, 30000);
        return {res.ok(), (res.stdOut + QLatin1Char('\n') + res.stdErr).trimmed()};
    }

    // 3. Pure C++ structural JSON validation fallback
    QString err;
    const BasaltConfig b = BasaltConfig::load(cfgPath, &err);
    if (!err.isEmpty()) {
        return {false, err};
    }
    return {true, QStringLiteral("JSON syntax OK (%1 model(s) in %2)").arg(b.models.size()).arg(cfgPath)};
}

} // namespace bm
