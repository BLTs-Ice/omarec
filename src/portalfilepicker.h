// Adapted from Omacut (MIT), copyright David Heinemeier Hansson.
#pragma once

#include "filepicker.h"
#include <QVariantMap>

class QDBusPendingCallWatcher;

class PortalFilePicker : public FilePicker {
    Q_OBJECT
  public:
    using FilePicker::FilePicker;
    ~PortalFilePicker() override;
    void save(const QUrl &suggested) override;
    void cancel() override;

  private slots:
    void handleResponse(uint response, const QVariantMap &results);

  private:
    bool connectToRequestPath(const QString &path);
    void clearPending();
    void closePendingRequest();
    QString m_pendingPath;
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
