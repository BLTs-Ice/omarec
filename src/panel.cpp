#include "panel.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>

Panel Panel::match(const QByteArray &compatibles, const QJsonObject &table) {
    if (table["schema"].toInt(1) != 1) return {};
    const QJsonArray screens = table["screens"].toArray();
    // Device tree puts the most specific match first. An older Orchard table
    // may have a scale but no dimensions for a perfectly usable display.
    for (const auto &name : compatibles.split('\0')) {
        if (name.isEmpty()) continue;
        for (const auto &item : screens) {
            const auto entry = item.toObject();
            if (entry["compatible"].toString() != QString::fromLatin1(name)) continue;
            Panel panel;
            panel.compatible = entry["compatible"].toString();
            panel.touch = true;
            const double scale = entry["scale"].toDouble();
            if (scale >= 1 && scale <= 4) panel.scale = scale;
            const int w = entry["width"].toInt(), h = entry["height"].toInt();
            if (w >= 320 && h >= w && h <= 8192) panel.pixels = {w, h};
            panel.notch = qCeil(qBound(0., entry["notch"].toObject()["bottom"].toDouble() / panel.scale, 64.));
            panel.corner = qCeil(qBound(0., entry["corner_radius"].toDouble(), 64.));
            return panel;
        }
    }
    return {};
}

Panel Panel::current() {
    // These are the same two overrides used by omarchy-panel-scale.
    QFile screens(qEnvironmentVariable("OMARCHY_SCREENS_FILE", "/usr/lib/orchard/screens.json"));
    QFile dt(qEnvironmentVariable("OMARCHY_COMPATIBLE_FILE", "/sys/firmware/devicetree/base/compatible"));
    Panel panel;
    if (screens.open(QFile::ReadOnly) && dt.open(QFile::ReadOnly))
        panel = match(dt.read(4096), QJsonDocument::fromJson(screens.read(4 * 1024 * 1024)).object());
    panel.touch |= qEnvironmentVariableIntValue("OMARCHY_TOUCH_MODE") == 1;
    return panel;
}

QVariantMap Panel::layout(QSize available) const {
    // Wayland already reports logical coordinates including the user's scale.
    // The panel's factory scale is a fallback, never a second multiplier.
    if (available.isEmpty()) available = pixels.isValid() ? pixels / scale : QSize(432, 732);
    const int width = touch ? available.width() : qMin(940, available.width());
    const int height = touch ? available.height() : qMin(660, available.height());
    return {{"touch", touch},           {"width", width},
            {"height", height},         {"fullHeight", pixels.isValid() ? qRound(pixels.height() / scale) : 0},
            {"notch", notch},           {"corner", corner},
            {"compatible", compatible}, {"scale", scale}};
}
