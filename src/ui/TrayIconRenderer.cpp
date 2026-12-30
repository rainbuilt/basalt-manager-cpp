#include "ui/TrayIconRenderer.h"

#include <QApplication>
#include <QDir>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>
#include <cmath>

namespace bm {

namespace {

QString svgArc(double cx, double cy, double r, double startDeg, double sweepDeg) {
    constexpr double kPi = 3.14159265358979323846;
    const double a1 = startDeg * kPi / 180.0;
    const double a2 = (startDeg + sweepDeg) * kPi / 180.0;
    const double x1 = cx + r * std::cos(a1);
    const double y1 = cy + r * std::sin(a1);
    const double x2 = cx + r * std::cos(a2);
    const double y2 = cy + r * std::sin(a2);
    const int largeArc = (std::abs(sweepDeg) > 180.0) ? 1 : 0;
    const int sweepFlag = (sweepDeg >= 0.0) ? 1 : 0;
    return QStringLiteral("M %1,%2 A %3,%3 0 %4 %5 %6,%7")
        .arg(x1, 0, 'f', 2)
        .arg(y1, 0, 'f', 2)
        .arg(r, 0, 'f', 2)
        .arg(largeArc)
        .arg(sweepFlag)
        .arg(x2, 0, 'f', 2)
        .arg(y2, 0, 'f', 2);
}

QPixmap renderSvgBytesAtSize(const QByteArray &svgBytes, int size) {
    QSvgRenderer renderer(svgBytes);
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    if (renderer.isValid()) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&p, QRectF(0, 0, size, size));
        p.end();
    }
    return pm;
}

QPixmap renderSvgResourceAtSize(const QString &resPath, int size) {
    QSvgRenderer renderer(resPath);
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    if (renderer.isValid()) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&p, QRectF(0, 0, size, size));
        p.end();
    }
    return pm;
}

} // namespace

QString TrayIconRenderer::resolveTheme(const QString &pref) {
    const QString p = pref.trimmed().toLower();
    if (p == QStringLiteral("color") || p == QStringLiteral("dark") || p == QStringLiteral("light")) {
        return p;
    }
    return QStringLiteral("color");
}

QString TrayIconRenderer::buildSvg(const QString &themePref, bool active, bool failed,
                                   bool spinning, int spinStep, bool hasUpdate) {
    const QString mode = resolveTheme(themePref);
    QStringList ring;
    QString idleH2;
    QString center;
    QString hexStroke;

    if (mode == QStringLiteral("dark")) {
        ring = {QStringLiteral("#F8FAFC"), QStringLiteral("#CBD5E1"), QStringLiteral("#94A3B8"),
                QStringLiteral("#64748B"), QStringLiteral("#94A3B8"), QStringLiteral("#CBD5E1")};
        idleH2 = QStringLiteral("#E2E8F0");
        center = failed ? QStringLiteral("#EF4444") : (active ? QStringLiteral("#22C55E") : QStringLiteral("#F59E0B"));
        hexStroke = QStringLiteral("#0F172A");
    } else if (mode == QStringLiteral("light")) {
        ring = {QStringLiteral("#0F172A"), QStringLiteral("#334155"), QStringLiteral("#475569"),
                QStringLiteral("#64748B"), QStringLiteral("#94A3B8"), QStringLiteral("#334155")};
        idleH2 = QStringLiteral("#1E293B");
        center = failed ? QStringLiteral("#DC2626") : (active ? QStringLiteral("#16A34A") : QStringLiteral("#EA580C"));
        hexStroke = QStringLiteral("#FFFFFF");
    } else {
        // High-contrast color palette readable on both dark and light Plasma panels
        ring = {QStringLiteral("#FFC566"), QStringLiteral("#F59E0B"), QStringLiteral("#F2662B"),
                QStringLiteral("#EA580C"), QStringLiteral("#64748B"), QStringLiteral("#475569")};
        idleH2 = QStringLiteral("#334155");
        center = failed ? QStringLiteral("#EF4444") : (active ? QStringLiteral("#22C55E") : QStringLiteral("url(#ember)"));
        hexStroke = QStringLiteral("#E2E8F0");
    }

    QString h[6];
    if (spinning) {
        const int shift = ((spinStep % 6) + 6) % 6;
        for (int i = 0; i < 6; ++i) {
            h[i] = ring[(shift + i) % 6];
        }
    } else if (mode == QStringLiteral("color")) {
        h[0] = ring[4];
        h[1] = idleH2;
        h[2] = ring[4];
        h[3] = ring[5];
        h[4] = ring[3];
        h[5] = ring[4];
    } else {
        h[0] = ring[1];
        h[1] = idleH2;
        h[2] = ring[1];
        h[3] = ring[2];
        h[4] = ring[0];
        h[5] = ring[1];
    }

    QString defs;
    if (center == QStringLiteral("url(#ember)")) {
        defs = QStringLiteral(
            "<defs><linearGradient id=\"ember\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\">"
            "<stop offset=\"0\" stop-color=\"#FFC566\"/>"
            "<stop offset=\"0.55\" stop-color=\"#F2662B\"/>"
            "<stop offset=\"1\" stop-color=\"#C9461C\"/>"
            "</linearGradient></defs>");
    }

    QString overlay;
    if (spinning) {
        const QString stroke = active ? QStringLiteral("#22C55E") : QStringLiteral("#F59E0B");
        const double angle = ((spinStep % 6) * 60.0) - 55.0;
        overlay += QStringLiteral(
            "<circle cx=\"32.0\" cy=\"32.0\" r=\"14.5\" fill=\"none\" stroke=\"%1\" stroke-width=\"2.2\" stroke-opacity=\"0.35\"/>"
            "<path d=\"%2\" fill=\"none\" stroke=\"%1\" stroke-width=\"3.0\" stroke-linecap=\"round\" stroke-opacity=\"0.95\"/>")
                       .arg(stroke, svgArc(32.0, 32.0, 14.5, angle, 110.0));
    }
    if (hasUpdate) {
        overlay += QStringLiteral(
            "<circle cx=\"53.5\" cy=\"10.5\" r=\"8.5\" fill=\"#3B82F6\" stroke=\"#FFFFFF\" stroke-width=\"2.0\"/>");
    }

    return QStringLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\" width=\"64\" height=\"64\">"
        "%1"
        "<g stroke=\"%9\" stroke-opacity=\"0.35\" stroke-width=\"1.0\" stroke-linejoin=\"round\">"
        "<polygon points=\"42.27,3.70 51.52,9.04 51.52,19.72 42.27,25.06 33.02,19.72 33.02,9.04\" fill=\"%2\"/>"
        "<polygon points=\"52.55,21.50 61.80,26.84 61.80,37.52 52.55,42.86 43.30,37.52 43.30,26.84\" fill=\"%3\"/>"
        "<polygon points=\"42.27,39.30 51.52,44.64 51.52,55.32 42.27,60.66 33.02,55.32 33.02,44.64\" fill=\"%4\"/>"
        "<polygon points=\"21.73,39.30 30.98,44.64 30.98,55.32 21.73,60.66 12.48,55.32 12.48,44.64\" fill=\"%5\"/>"
        "<polygon points=\"11.45,21.50 20.70,26.84 20.70,37.52 11.45,42.86 2.20,37.52 2.20,26.84\" fill=\"%6\"/>"
        "<polygon points=\"21.73,3.70 30.98,9.04 30.98,19.72 21.73,25.06 12.48,19.72 12.48,9.04\" fill=\"%7\"/>"
        "<polygon points=\"32.00,21.50 41.25,26.84 41.25,37.52 32.00,42.86 22.75,37.52 22.75,26.84\" fill=\"%8\"/>"
        "</g>"
        "%10"
        "</svg>")
        .arg(defs, h[0], h[1], h[2], h[3], h[4], h[5], center, hexStroke)
        .arg(overlay);
}

QIcon TrayIconRenderer::renderIcon(const QString &themePref, bool active, bool failed,
                                   bool spinning, int spinStep, bool hasUpdate) {
    const QByteArray svg = buildSvg(themePref, active, failed, spinning, spinStep, hasUpdate).toUtf8();
    QIcon icon;
    for (int sz : {16, 22, 24, 32, 48, 64, 128}) {
        icon.addPixmap(renderSvgBytesAtSize(svg, sz));
    }
    return icon;
}

QIcon TrayIconRenderer::renderAppIcon() {
    QIcon icon;
    for (int sz : {16, 24, 32, 48, 64, 128, 256}) {
        icon.addPixmap(renderSvgResourceAtSize(QStringLiteral(":/icons/app-icon.svg"), sz));
    }
    return icon;
}

bool TrayIconRenderer::exportAppIconPngs(const QString &hicolorDir) {
    bool allOk = true;
    for (int sz : {16, 22, 24, 32, 48, 64, 128, 256, 512}) {
        const QString dirPath = QStringLiteral("%1/%2x%2/apps").arg(hicolorDir).arg(sz);
        QDir().mkpath(dirPath);
        const QPixmap pm = renderSvgResourceAtSize(QStringLiteral(":/icons/app-icon.svg"), sz);
        if (pm.isNull() || !pm.save(dirPath + QStringLiteral("/basalt-manager.png"), "PNG")) {
            allOk = false;
        }
    }
    return allOk;
}

QIcon TrayIconRenderer::makeDotIcon(const QString &hexColor, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(hexColor));
    const int margin = qMax(2, size / 5);
    p.drawEllipse(margin, margin, size - 2 * margin, size - 2 * margin);
    p.end();
    return QIcon(pm);
}

} // namespace bm
