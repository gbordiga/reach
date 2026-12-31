#pragma once

#include <QHash>
#include <QStringList>

#include "workspace_storage.h"

class Keyring;

namespace cli {

struct Arguments {
    QHash<QString, QString> options;
    QStringList positionals;

    bool has(const QString &name) const { return options.contains(name); }
    QString value(const QString &name, const QString &fallback = {}) const { return options.value(name, fallback); }
    bool json() const { return has(QStringLiteral("--json")); }
};

struct Context {
    QString statePath;
    AppState appState;
    Keyring *keyring = nullptr;
};

void writeOut(const QString &text);
void writeErr(const QString &text);
void clearKeyringSecretBestEffort(const QString &id, Keyring *keyring = nullptr);

QList<DiscoveredWorkspace> loadAllCliWorkspaces(const QString &wsDir, const AppState &state);
bool loadCliWorkspace(const Arguments &args, const Context &context, WorkspaceData &workspace, QString &error,
                      bool allowNewFile = false);
bool saveCliWorkspace(WorkspaceData &ws, const Arguments &args, const Context &context, QString &error,
                      const std::function<void()> &afterFileSaved = {});

int runWorkspaces(const Arguments &args, const Context &context);
int runList(const Arguments &args, const Context &context);
int runCheck(const Arguments &args, const Context &context);
int runCredentials(const Arguments &args, const Context &context);
int runAdd(const Arguments &args, const Context &context);
int runRemove(const Arguments &args, const Context &context);
int runImport(const Arguments &args, const Context &context);
int runExport(const Arguments &args, const Context &context);

} // namespace cli
