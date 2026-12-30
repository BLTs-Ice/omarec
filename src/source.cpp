#include "source.h"

#include <QFile>
#include <QObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
// Match each raw channel to its processed alias, even in a partial registry.
struct Input {
    const char *key, *node, *channel;
    float gainDb;
};
constexpr Input inputs[]{
    {"bottom", Devices::Bottom, "AUX0", 37},
    {"rear", Devices::Rear, "AUX1", 41},
    {"front", Devices::Front, "AUX2", 33},
    {"bottom-right", Devices::BottomRight, "AUX3", 38},
};

bool yes(const QString &value) {
    return value == "true" || value == "1";
}

int inputSlot(const Source &source) {
    for (int i = 0; i < std::ssize(inputs); ++i) {
        if (source.rawArray ? source.channel == inputs[i].channel : source.name == inputs[i].node) return i;
    }
    return -1;
}
} // namespace

QString Source::title() const {
    if (slot == 0) return name == Devices::Array || calibrated ? QObject::tr("Bottom left") : QObject::tr("Bottom");
    if (slot == 1) return QObject::tr("Rear");
    if (slot == 2) return QObject::tr("Front");
    if (slot == 3) return QObject::tr("Bottom right");
    return description.isEmpty() ? name : description;
}

float Source::gain() const {
    // Only lift raw channels in the listening mix. Processed sources already have gain.
    if (!rawArray || calibrated || slot < 0 || slot >= std::ssize(inputs)) return 1.f;
    return std::pow(10.f, inputs[slot].gainDb / 20.f);
}

QJsonObject Source::json() const {
    return {{"key", key},
            {"node", name},
            {"channel", channel},
            {"description", description},
            {"slot", slot},
            {"rawArray", rawArray},
            {"gainApplied", calibrated},
            {"sourceBits", bits ? QJsonValue(bits) : QJsonValue::Null},
            {"sourceFormat", format},
            {"storage", bits ? QString("PCM_%1").arg(bits) : QString("FLOAT")},
            {"file", filename()}};
}

Source Source::fromJson(const QJsonObject &obj) {
    Source source;
    source.key = obj["key"].toString();
    source.name = obj["node"].toString();
    source.description = obj["description"].toString();
    source.channel = obj["channel"].toString();
    source.slot = obj["slot"].toInt(-1);
    source.rawArray = obj["rawArray"].toBool();
    source.calibrated = obj["gainApplied"].toBool();
    source.bits = obj["sourceBits"].toInt();
    source.format = obj["sourceFormat"].toString();
    return source;
}

Sources Devices::list(const Objects &nodes, const Objects &ports) {
    Sources result;
    for (auto it = ports.cbegin(); it != ports.cend(); ++it) {
        const auto &port = it.value();
        if (port.value("port.direction") != "out" || yes(port.value("port.monitor")) ||
            yes(port.value("port.control")) || port.value("port.name").startsWith("monitor_"))
            continue;
        Source s;
        s.nodeId = port.value("node.id").toUInt();
        s.portId = it.key();
        s.serial = port.value("object.serial").toULongLong();
        if (!s.serial) continue;
        const auto node = nodes.value(s.nodeId);
        s.name = node.value("node.name");
        s.description = node.value("node.description", node.value("node.nick", s.name));
        s.channel = port.value("audio.channel");
        s.rawArray = s.name == Array;
        s.calibrated = yes(node.value("omarchy.microphone.gain-applied"));
        const auto cls = node.value("media.class");
        if (s.name.isEmpty() || (cls != "Audio/Source" && !(s.rawArray && cls == "Audio/Source/Internal"))) continue;
        // The raw channel tag or port suffix is authoritative, never the order of arrival.
        if (s.rawArray && s.channel.isEmpty()) s.channel = port.value("port.name").section('_', -1);
        s.slot = inputSlot(s);
        if (s.rawArray && s.slot < 0) continue;
        if (s.slot == 0 && !s.rawArray && !s.calibrated && s.channel != "MONO") s.slot = -1;
        if (s.slot < 0) {
            const bool hardware = s.name.startsWith("alsa_input.") || s.name.startsWith("bluez_input.") ||
                                  yes(port.value("port.physical")) || yes(node.value("node.physical")) ||
                                  node.value("api.alsa.pcm.stream") == "capture";
            if (!hardware || yes(node.value("node.virtual")) || s.name.endsWith(".monitor")) continue;
        }
        if (s.channel.isEmpty()) s.channel = port.value("port.name");
        s.key = s.slot >= 0 ? QString::fromLatin1(inputs[s.slot].key) : QString("mic-%1").arg(s.serial);
        // A raw node may exist before it exposes any ports. Prefer each
        // wired port independently, regardless of registry enumeration order.
        const auto previous =
            std::find_if(result.begin(), result.end(), [&](const Source &other) { return other.key == s.key; });
        if (previous == result.end())
            result.append(s);
        else if (s.rawArray && !previous->rawArray)
            *previous = s;
    }
    std::sort(result.begin(), result.end(), [](const Source &a, const Source &b) {
        if (a.slot != b.slot) return a.slot >= 0 && (b.slot < 0 || a.slot < b.slot);
        if (a.name != b.name) return a.name < b.name;
        return a.serial < b.serial;
    });
    return result;
}

int Devices::precision(const Source &source, QString format) {
    // A DSP port is always float, even in front of a 16-bit ADC. Only the
    // active PCM, or a negotiated integer node format, proves an integer width.
    format = format.toUpper().remove('_');
    if (source.calibrated) return 0;
    if (format == "S16" || format == "S16LE" || format == "S16BE") return 16;
    if (format == "S24" || format == "S24LE" || format == "S243LE" || format == "S2432LE" || format == "S2432" ||
        format == "S24BE")
        return 24;
    if (source.rawArray && (format == "S32LE" || format == "S32")) return 24;
    return 0;
}

QString Devices::activePcm(const Properties &props, const QString &asound) {
    // Read kernel status only after the chosen ports deliver samples. Never
    // probe a device, request a mixer change, or open an ALSA PCM.
    QString card = props.value("api.alsa.pcm.card", props.value("alsa.card", props.value("api.alsa.card")));
    QString device = props.value("api.alsa.pcm.device", props.value("alsa.device"));
    QString sub = props.value("api.alsa.pcm.subdevice", props.value("alsa.subdevice", "0"));
    static const QRegularExpression digits("\\A[0-9]{1,4}\\z");
    static const QRegularExpression hw("\\Ahw:([A-Za-z0-9_-]{1,32}),([0-9]{1,4})(?:,([0-9]{1,4}))?\\z");
    const auto parts = hw.match(props.value("api.alsa.path"));
    if (parts.hasMatch()) {
        if (!digits.match(card).hasMatch() || digits.match(parts.captured(1)).hasMatch()) card = parts.captured(1);
        device = parts.captured(2);
        if (!parts.captured(3).isEmpty()) sub = parts.captured(3);
    }
    if (!digits.match(device).hasMatch() || !digits.match(sub).hasMatch()) return {};
    if (digits.match(card).hasMatch())
        card.prepend("card");
    else if (!parts.hasMatch())
        return {};
    QFile status(QString("%1/%2/pcm%3c/sub%4/hw_params").arg(asound, card, device, sub));
    if (!status.open(QFile::ReadOnly)) return {};
    for (const auto &line : status.read(4096).split('\n'))
        if (line.startsWith("format:")) return QString::fromLatin1(line.mid(7).trimmed());
    return {};
}
