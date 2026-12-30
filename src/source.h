#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QMetaType>
#include <QString>

struct Source {
    QString key, name, channel, description;
    quint32 nodeId = 0, portId = 0;
    quint64 serial = 0;
    int slot = -1;
    bool rawArray = false;
    bool calibrated = false;
    int bits = 0;
    QString format;

    QString title() const;
    QString filename() const { return key + ".wav"; }
    float gain() const;
    QJsonObject json() const;
    static Source fromJson(const QJsonObject &obj);
    bool operator==(const Source &) const = default;
};
using Sources = QList<Source>;
Q_DECLARE_METATYPE(Sources)

namespace Devices {
inline constexpr auto Array = "omarchy.cs42l75.array";
inline constexpr auto Bottom = "alsa_input.platform-sound.HiFi__Mic__source";
inline constexpr auto Rear = "omarchy.cs42l75.rear";
inline constexpr auto Front = "omarchy.cs42l75.front";
inline constexpr auto BottomRight = "omarchy.cs42l75.bottom-right";

using Properties = QMap<QString, QString>;
using Objects = QMap<quint32, Properties>;
Sources list(const Objects &nodes, const Objects &ports);
int precision(const Source &source, QString format);
QString activePcm(const Properties &props, const QString &asound = QStringLiteral("/proc/asound"));
} // namespace Devices
