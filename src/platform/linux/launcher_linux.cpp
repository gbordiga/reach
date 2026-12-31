#include "platform/platform.h"

#include "connection.h"
#include "fs_helpers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

QString trConn(const char *text) {
    return QCoreApplication::translate("Connection", text);
}

bool appendInsecureChromiumArgs(QStringList &args, QString *errorOut) {
    const QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cacheRoot.isEmpty()) {
        if (errorOut)
            *errorOut = trConn("Could not determine cache directory for isolated browser profile.");
        return false;
    }
    const QString uplinkDir = QDir(cacheRoot).filePath(QStringLiteral("uplink"));
    const QString profileDir = QDir(uplinkDir).filePath(QStringLiteral("webapp-insecure"));
    if (QFileInfo(uplinkDir).isSymLink() || QFileInfo(profileDir).isSymLink()) {
        if (errorOut)
            *errorOut = trConn("Refusing to use symlinked browser profile directory.");
        return false;
    }
    if (!QDir().mkpath(profileDir)) {
        if (errorOut)
            *errorOut = trConn("Could not create isolated browser profile directory.");
        return false;
    }
    if (!restrictDirectoryPermissions(profileDir)) {
        if (errorOut)
            *errorOut = trConn("Could not secure isolated browser profile directory.");
        return false;
    }
    // Dedicated profile skips browser handoff so Chromium honours --ignore-certificate-errors
    // even while the main browser is already running, without weakening normal browsing.
    args << QStringLiteral("--ignore-certificate-errors")
         << QStringLiteral("--user-data-dir=%1").arg(profileDir)
         << QStringLiteral("--no-first-run")
         << QStringLiteral("--no-default-browser-check")
         << QStringLiteral("--test-type");
    return true;
}

} // namespace

namespace platform {

bool canLaunchWeb(const ToolFinder &findTool) {
    return !findTool(QStringLiteral("omarchy-launch-webapp")).isEmpty()
        || !findTool(QStringLiteral("omarchy-launch-browser")).isEmpty()
        || !findTool(QStringLiteral("xdg-open")).isEmpty();
}

LaunchCommand buildWebLaunchCommand(const Connection &connection,
                                    const QString &url,
                                    const ToolFinder &findTool) {
    LaunchCommand cmd;
    if (const QString webapp = findTool(QStringLiteral("omarchy-launch-webapp")); !webapp.isEmpty()) {
        cmd.program = webapp;
        cmd.args = {url};
        if (connection.ignoreCert && !appendInsecureChromiumArgs(cmd.args, &cmd.error)) {
            cmd.program.clear();
            return cmd;
        }
        return cmd;
    }
    if (connection.ignoreCert) {
        for (const QString &candidate : {QStringLiteral("chromium"), QStringLiteral("google-chrome"), QStringLiteral("brave")}) {
            if (const QString bin = findTool(candidate); !bin.isEmpty()) {
                cmd.program = bin;
                cmd.args = {QStringLiteral("--app=%1").arg(url)};
                if (!appendInsecureChromiumArgs(cmd.args, &cmd.error)) {
                    cmd.program.clear();
                    return cmd;
                }
                return cmd;
            }
        }
    }
    if (const QString browser = findTool(QStringLiteral("omarchy-launch-browser")); !browser.isEmpty()) {
        cmd.program = browser;
        cmd.args = {url};
        return cmd;
    }
    if (const QString xdg = findTool(QStringLiteral("xdg-open")); !xdg.isEmpty()) {
        cmd.program = xdg;
        cmd.args = {url};
        return cmd;
    }
    cmd.error = trConn("No browser launcher found (install Chromium or xdg-utils).");
    return cmd;
}

LaunchCommand buildSshLaunchCommand(const Connection &connection,
                                    const QStringList &sshArgs,
                                    const QString &targetHost,
                                    const ToolFinder &findTool) {
    LaunchCommand cmd;
    const QString appId = QStringLiteral("org.omarchy.uplink.ssh");
    const QString title = connection.name.isEmpty() ? targetHost : connection.name;
    // Keep the terminal open when ssh exits non-zero so auth/network errors stay readable.
    const QStringList keepOpenArgs{
        QStringLiteral("sh"),
        QStringLiteral("-c"),
        QStringLiteral("status=0; \"$@\" || status=$?; if [ \"$status\" -ne 0 ]; then printf '\\n[uplink] ssh exited with status %s — press Enter to close ' \"$status\"; IFS= read -r _ || true; fi; exit \"$status\""),
        QStringLiteral("_"),
    };
    QStringList wrappedArgs = keepOpenArgs;
    wrappedArgs.append(sshArgs);

    if (const QString tui = findTool(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
        cmd.program = tui;
        cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("--title=%1").arg(title)};
        cmd.args.append(wrappedArgs);
        return cmd;
    }
    if (const QString term = findTool(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
        cmd.program = term;
        cmd.args = {QStringLiteral("-e")};
        cmd.args.append(wrappedArgs);
        return cmd;
    }
    if (const QString foot = findTool(QStringLiteral("foot")); !foot.isEmpty()) {
        cmd.program = foot;
        cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("-T"), title};
        cmd.args.append(wrappedArgs);
        return cmd;
    }
    cmd.error = trConn("No terminal launcher found (install foot or xdg-terminal-exec).");
    return cmd;
}

QString quoteShellArg(const QString &arg) {
    if (arg.isEmpty())
        return QStringLiteral("''");
    bool needsQuote = false;
    for (const QChar ch : arg) {
        if (ch.isSpace() || ch == QLatin1Char('\'') || ch == QLatin1Char('"')
            || ch == QLatin1Char('\\') || ch == QLatin1Char('$') || ch == QLatin1Char('`')
            || ch == QLatin1Char(';') || ch == QLatin1Char('&') || ch == QLatin1Char('|')
            || ch == QLatin1Char('<') || ch == QLatin1Char('>') || ch == QLatin1Char('(')
            || ch == QLatin1Char(')') || ch == QLatin1Char('*') || ch == QLatin1Char('?')
            || ch == QLatin1Char('[') || ch == QLatin1Char(']') || ch == QLatin1Char('!')
            || ch == QLatin1Char('#')) {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote)
        return arg;
    QString quoted = arg;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

bool canInstallPackageUpdate(const ToolFinder &findTool) {
    if (!findTool || findTool(QStringLiteral("pacman")).isEmpty())
        return false;
    return !findTool(QStringLiteral("omarchy-launch-tui")).isEmpty()
        || !findTool(QStringLiteral("xdg-terminal-exec")).isEmpty()
        || !findTool(QStringLiteral("foot")).isEmpty();
}

bool launchPackageInstaller(const QString &pkgPath,
                            const QString &tempDirPath,
                            const QString &latestVersion,
                            const ToolFinder &findTool,
                            const CommandLauncher &launcher,
                            QString *errorOut) {
    if (!findTool || !launcher) {
        if (errorOut)
            *errorOut = QCoreApplication::translate("UpdateChecker", "Could not start terminal updater.");
        return false;
    }
    if (findTool(QStringLiteral("pacman")).isEmpty()) {
        if (errorOut)
            *errorOut = QCoreApplication::translate("UpdateChecker", "pacman is not installed.");
        return false;
    }

    const QString appId = QStringLiteral("org.omarchy.uplink.update");
    const QString title = QCoreApplication::translate("UpdateChecker", "Update Uplink to v%1").arg(latestVersion);
    const QStringList scriptArgs{
        QStringLiteral("sh"),
        QStringLiteral("-c"),
        QStringLiteral(
            "pkg=\"$1\"; dir=\"$2\"; "
            "cleanup() { rm -rf -- \"$dir\"; }; trap cleanup EXIT; "
            "echo \"[uplink] Installing $pkg with pacman...\"; "
            "sudo pacman -U -- \"$pkg\"; status=$?; "
            "if [ \"$status\" -eq 0 ]; then "
            "printf '\\n[uplink] Update installed. Restart Uplink to use the new version — press Enter to close '; "
            "else "
            "printf '\\n[uplink] Update failed (status %s) — press Enter to close ' \"$status\"; "
            "fi; "
            "IFS= read -r _ || true; exit \"$status\""),
        QStringLiteral("_"),
        pkgPath,
        tempDirPath,
    };

    if (const QString tui = findTool(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
        QStringList args{QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("--title=%1").arg(title)};
        args.append(scriptArgs);
        return launcher(tui, args, errorOut);
    }
    if (const QString term = findTool(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
        QStringList args{QStringLiteral("-e")};
        args.append(scriptArgs);
        return launcher(term, args, errorOut);
    }
    if (const QString foot = findTool(QStringLiteral("foot")); !foot.isEmpty()) {
        QStringList args{QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("-T"), title};
        args.append(scriptArgs);
        return launcher(foot, args, errorOut);
    }
    if (errorOut)
        *errorOut = QCoreApplication::translate("UpdateChecker", "No terminal launcher found (install foot or xdg-terminal-exec).");
    return false;
}

} // namespace platform
