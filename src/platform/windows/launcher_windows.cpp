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

QString findChromiumBrowser(const platform::ToolFinder &findTool) {
    for (const QString &name : {QStringLiteral("msedge"), QStringLiteral("chrome"), QStringLiteral("brave")}) {
        if (const QString hit = findTool(name); !hit.isEmpty())
            return hit;
    }
    const QStringList roots{
        qEnvironmentVariable("PROGRAMFILES"),
        qEnvironmentVariable("PROGRAMFILES(X86)"),
        qEnvironmentVariable("LOCALAPPDATA"),
    };
    const QStringList relPaths{
        QStringLiteral("Microsoft/Edge/Application/msedge.exe"),
        QStringLiteral("Google/Chrome/Application/chrome.exe"),
        QStringLiteral("BraveSoftware/Brave-Browser/Application/brave.exe"),
    };
    for (const QString &root : roots) {
        if (root.isEmpty())
            continue;
        for (const QString &rel : relPaths) {
            const QString candidate = QDir(root).filePath(rel);
            if (QFileInfo::exists(candidate))
                return candidate;
        }
    }
    return {};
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
    if (!QDir().mkpath(profileDir)) {
        if (errorOut)
            *errorOut = trConn("Could not create isolated browser profile directory.");
        return false;
    }
    restrictDirectoryPermissions(profileDir);
    args << QStringLiteral("--ignore-certificate-errors")
         << QStringLiteral("--user-data-dir=%1").arg(profileDir)
         << QStringLiteral("--no-first-run")
         << QStringLiteral("--no-default-browser-check")
         << QStringLiteral("--test-type");
    return true;
}

} // namespace

namespace platform {

bool canLaunchWeb(const ToolFinder &) {
    return true;
}

LaunchCommand buildWebLaunchCommand(const Connection &connection,
                                    const QString &url,
                                    const ToolFinder &findTool) {
    LaunchCommand cmd;
    if (const QString browser = findChromiumBrowser(findTool); !browser.isEmpty() && connection.ignoreCert) {
        cmd.program = browser;
        cmd.args = {QStringLiteral("--app=%1").arg(url)};
        if (!appendInsecureChromiumArgs(cmd.args, &cmd.error)) {
            cmd.program.clear();
            return cmd;
        }
        return cmd;
    }
    // Use Windows' URL protocol handler to open the default browser with no console flash.
    const QString rundll = findTool(QStringLiteral("rundll32"));
    cmd.program = rundll.isEmpty() ? QStringLiteral("rundll32.exe") : rundll;
    cmd.args = {QStringLiteral("url.dll,FileProtocolHandler"), url};
    return cmd;
}

LaunchCommand buildSshLaunchCommand(const Connection &connection,
                                    const QStringList &sshArgs,
                                    const QString &targetHost,
                                    const ToolFinder &findTool) {
    LaunchCommand cmd;
    const QString title = connection.name.isEmpty() ? targetHost : connection.name;

    if (const QString wt = findTool(QStringLiteral("wt")); !wt.isEmpty()) {
        cmd.program = wt;
        cmd.args = {QStringLiteral("new-tab"), QStringLiteral("--title"), title};
        cmd.args.append(sshArgs);
        return cmd;
    }
    if (const QString pwsh = findTool(QStringLiteral("pwsh")); !pwsh.isEmpty()) {
        cmd.program = pwsh;
        cmd.args = {QStringLiteral("-NoExit"), QStringLiteral("-Command")};
        QStringList quoted;
        for (const QString &arg : sshArgs)
            quoted.append(quoteShellArg(arg));
        cmd.args.append(QStringLiteral("& ") + quoted.join(QLatin1Char(' ')));
        return cmd;
    }
    if (const QString powershell = findTool(QStringLiteral("powershell")); !powershell.isEmpty()) {
        cmd.program = powershell;
        cmd.args = {QStringLiteral("-NoExit"), QStringLiteral("-Command")};
        QStringList quoted;
        for (const QString &arg : sshArgs)
            quoted.append(quoteShellArg(arg));
        cmd.args.append(QStringLiteral("& ") + quoted.join(QLatin1Char(' ')));
        return cmd;
    }
    const QString comspec = qEnvironmentVariable("COMSPEC", QStringLiteral("cmd.exe"));
    cmd.program = comspec;
    cmd.args = {QStringLiteral("/K")};
    cmd.args.append(sshArgs);
    return cmd;
}

QString quoteShellArg(const QString &arg) {
    if (arg.isEmpty())
        return QStringLiteral("\"\"");
    bool needsQuote = false;
    for (const QChar ch : arg) {
        if (ch.isSpace() || ch == QLatin1Char('"') || ch == QLatin1Char('\'')
            || ch == QLatin1Char('&') || ch == QLatin1Char('|')
            || ch == QLatin1Char('<') || ch == QLatin1Char('>')
            || ch == QLatin1Char('(') || ch == QLatin1Char(')')
            || ch == QLatin1Char('^') || ch == QLatin1Char('$')) {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote)
        return arg;
    QString quoted = arg;
    quoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

bool canInstallPackageUpdate(const ToolFinder &) {
    // Windows releases fall back to opening the GitHub release page until an installer is configured.
    return false;
}

bool launchPackageInstaller(const QString &,
                            const QString &,
                            const QString &,
                            const ToolFinder &,
                            const CommandLauncher &,
                            QString *errorOut) {
    if (errorOut)
        *errorOut = QCoreApplication::translate("UpdateChecker", "Automatic updates are not available on this platform.");
    return false;
}

} // namespace platform
