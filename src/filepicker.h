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

    virtual void openImport() = 0;
    virtual void saveExport(const QUrl &suggestedUrl) = 0;

signals:
    void importSelected(const QUrl &url);
    void exportSelected(const QUrl &url);
    void failed(const QString &message);
};
