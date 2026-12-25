#pragma once

#include <QStringList>

// Returns true when arguments select a headless CLI command rather than the GUI.
bool isCliInvocation(const QStringList &args);

// Runs a headless CLI command and returns its process exit code (0 or 1).
int runCli(const QStringList &args);
