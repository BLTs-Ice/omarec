#pragma once

#include <QJsonObject>
#include <QSize>
#include <QVariantMap>

struct Panel {
    QString compatible;
    QSize pixels;
    double scale = 1;
    int notch = 0;
    int corner = 0;
    bool touch = false;

    static Panel match(const QByteArray &compatibles, const QJsonObject &table);
    static Panel current();
    QVariantMap layout(QSize available) const;
};
