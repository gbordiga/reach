#include "fs_helpers.h"

#include <QFile>
#include <QFileDevice>
#include <QFileInfo>

QString nearestExistingAncestor(const QString &path) {
    QString current = path;
    while (!current.isEmpty() && !QFileInfo::exists(current)) {
        const QString parent = QFileInfo(current).absolutePath();
        if (parent == current || parent.isEmpty())
            break;
        current = parent;
    }
    return current;
}

bool restrictFilePermissions(QFileDevice &file) {
#ifdef Q_OS_WIN
    // Qt's POSIX-to-NTFS mapping is best-effort and may fail on cloud/SMB folders.
    (void)file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
#else
    return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

bool restrictFilePermissions(const QString &path) {
#ifdef Q_OS_WIN
    (void)QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
#else
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

bool restrictDirectoryPermissions(const QString &path) {
#ifdef Q_OS_WIN
    (void)QFile::setPermissions(path,
                                QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return true;
#else
    return QFile::setPermissions(path,
                                 QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
}
