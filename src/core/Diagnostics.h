#pragma once

#include "core/AppConfig.h"

#include <QString>

namespace bm {

struct DiagnosticResult {
    bool ok = false;
    QString output;
};

class Diagnostics {
public:
    static DiagnosticResult runDoctor(const AppConfig &cfg);
    static DiagnosticResult runConfigCheck(const AppConfig &cfg);
};

} // namespace bm
