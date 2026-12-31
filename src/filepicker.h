#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

struct FileFilter {
    QString name;
    QStringList patterns;
};

struct FileDialogRequest {
    enum class Mode {
        Open,
        Save
    };

    Mode mode = Mode::Open;
    QString title;
    QString acceptLabel;
    QString initialFolder;
    QString suggestedName;
    // Opaque tag echoed back in importSelected/exportSelected (e.g. "auto", "json", "ssh", "rtsz", "copy").
    QString format;
    QList<FileFilter> filters;
};

// Adapted from omacom/omacut (MIT License, David Heinemeier Hansson).
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // Platform backends override showDialog() to avoid duplicating titles, filters, or domain tags.
    virtual void showDialog(const FileDialogRequest &request) {
        if (request.mode == FileDialogRequest::Mode::Open) {
            openImport(request.format);
        } else {
            const QString path = request.initialFolder.isEmpty()
                ? request.suggestedName
                : (request.suggestedName.isEmpty()
                       ? request.initialFolder
                       : request.initialFolder + QLatin1Char('/') + request.suggestedName);
            saveExport(QUrl::fromLocalFile(path), request.format);
        }
    }

    // Legacy entry points kept for minimal test fakes (e.g. DeferredFilePicker).
    virtual void openImport(const QString &formatHint = QStringLiteral("auto")) { Q_UNUSED(formatHint); }
    virtual void saveExport(const QUrl &suggestedUrl, const QString &format = QStringLiteral("json")) {
        Q_UNUSED(suggestedUrl);
        Q_UNUSED(format);
    }

signals:
    void importSelected(const QUrl &url, const QString &format);
    void exportSelected(const QUrl &url, const QString &format);
    void failed(const QString &message);
};
