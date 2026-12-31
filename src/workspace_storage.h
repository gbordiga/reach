#pragma once

#include "connection.h"

QString defaultConfigDir();
QString defaultWorkspacesDir();
QString defaultConfigPath();
QString defaultStatePath();
QString workspaceSlugPath(const QString &workspacesDir, const QString &nameOrSlug);

QString fileContentHash(const QString &path);
bool isPathReadOnly(const QString &path);
QString canonicalWorkspacePath(const QString &path);
QString canonicalPathKey(const QString &path);

bool loadAppState(const QString &statePath, AppState *out);
bool updateAppState(const QString &statePath, const std::function<void(AppState &)> &update);
void mergeLocalWorkspaceState(LocalWorkspaceState &disk, const LocalWorkspaceState &before,
                              const LocalWorkspaceState &after);
void applyLocalWorkspaceState(WorkspaceData &ws, const LocalWorkspaceState &local,
                              bool hasSavedState, bool trustFileKeyringFlag);
void captureLocalWorkspaceState(const WorkspaceData &ws, LocalWorkspaceState &local);

struct DiscoveredWorkspace {
    QString slug;
    WorkspaceData ws;
};

QList<DiscoveredWorkspace> loadAllWorkspaces(
    const QString &workspacesDir,
    const AppState &state,
    QHash<QString, LocalWorkspaceState> *migratedOut = nullptr);

bool loadWorkspaceFile(const QString &path, WorkspaceData *out, QString *error);
bool saveWorkspaceFile(const QString &path, const WorkspaceData &ws, QString *error,
                       const SaveWorkspaceOptions &opts = {});

enum class WorkspaceWriteStatus { Committed, Missing, ReadOnly, Changed, FileError, StateError };

struct WorkspaceWriteResult {
    WorkspaceWriteStatus status;
    QString error;

    bool fileCommitted() const {
        return status == WorkspaceWriteStatus::Committed || status == WorkspaceWriteStatus::StateError;
    }
};

WorkspaceWriteResult writeWorkspace(WorkspaceData &ws, const QString &path, bool standalone,
                                    const std::function<bool()> &writeState = {});
bool workspaceFileChanged(const WorkspaceData &ws, const QString &path);
WorkspaceWriteResult removeWorkspaceFile(const WorkspaceData &ws, const QString &path);

bool updateWorkspaceState(const QString &statePath, const WorkspaceData &ws, LocalWorkspaceState &baseline,
                          const std::function<void(AppState &)> &update = {});

// Legacy convenience wrappers kept for single-file callers/tests.
bool loadConnectionsJson(const QString &path, QList<Connection> *out, QString *error);
bool saveConnectionsJson(const QString &path, const QList<Connection> &connections, QString *error);
