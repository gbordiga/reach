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
    return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

bool restrictFilePermissions(const QString &path) {
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

bool restrictDirectoryPermissions(const QString &path) {
    return QFile::setPermissions(path,
                                 QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}
