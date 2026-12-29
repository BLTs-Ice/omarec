// Adapted from Omacut (MIT), copyright David Heinemeier Hansson.
#pragma once

#include <QObject>
#include <QUrl>

class FilePicker : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void save(const QUrl &suggested) = 0;
    virtual void cancel() = 0;

signals:
    void selected(QUrl url);
    void failed(QString message);
};
