#pragma once

#include <QIcon>
#include <QString>

namespace bm {

class TrayIconRenderer {
public:
    static QString resolveTheme(const QString &pref);
    static QString buildSvg(const QString &themePref, bool active, bool failed,
                            bool spinning, int spinStep, bool hasUpdate);
    static QIcon renderIcon(const QString &themePref, bool active, bool failed,
                            bool spinning, int spinStep, bool hasUpdate);
    static QIcon renderAppIcon();
    static bool exportAppIconPngs(const QString &hicolorDir);
    static QIcon makeDotIcon(const QString &hexColor, int size = 16);
};

} // namespace bm
