#pragma once

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

// Adapted from omacom/omacut (MIT License, David Heinemeier Hansson).
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void showDialog(const FileDialogRequest &request) override;
    void openImport(const QString &formatHint = QStringLiteral("auto")) override;
    void saveExport(const QUrl &suggestedUrl, const QString &format = QStringLiteral("json")) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    enum class Action {
        None,
        Import,
        Export
    };

    void requestFile(const QString &method, const QString &title,
                     QVariantMap options, Action action, const QString &format);
    bool connectToRequestPath(const QString &path);
    void clearPending();
    void closePendingRequest();

    QString m_pendingPath;
    Action m_pendingAction = Action::None;
    QString m_pendingFormat;
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
