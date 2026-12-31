#pragma once

#include <QString>

class QFileDevice;

// Walks up from `path` until an existing filesystem entry (or filesystem root) is reached.
// Safe on both POSIX ("/") and Windows ("C:/", UNC roots) because it stops when parent == current.
QString nearestExistingAncestor(const QString &path);

// Applies owner-only permissions where supported by the underlying OS/filesystem.
bool restrictFilePermissions(QFileDevice &file);
bool restrictFilePermissions(const QString &path);
bool restrictDirectoryPermissions(const QString &path);
