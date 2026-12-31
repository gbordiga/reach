// Dedicated console entry point for `uplink-cli` (reliable stdout/stderr pipes on Windows).

#include <QCoreApplication>
#include <QStringList>

#include "cli.h"

int main(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("uplink"));
    app.setApplicationVersion(QStringLiteral(UPLINK_VERSION));

    QStringList rawArgs;
    rawArgs.reserve(argc);
    for (int i = 0; i < argc; ++i)
        rawArgs.append(QString::fromLocal8Bit(argv[i]));

    if (rawArgs.size() <= 1)
        rawArgs.append(QStringLiteral("--help"));
    return runCli(rawArgs);
}
