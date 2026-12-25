#pragma once

#include <QList>
#include <QObject>
#include <QUrl>

// Adapted from omacom/omacut (MIT License, David Heinemeier Hansson).
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // formatHint is "auto", "json", "ssh", or "rtsz".
    virtual void openImport(const QString &formatHint = QStringLiteral("auto")) = 0;
    // format is "json" or "ssh".
    virtual void saveExport(const QUrl &suggestedUrl, const QString &format = QStringLiteral("json")) = 0;

signals:
    void importSelected(const QUrl &url, const QString &format);
    void exportSelected(const QUrl &url, const QString &format);
    void failed(const QString &message);
};
