#include "cli.h"
#include "cli_commands.h"
#include "keyring.h"
#include "platform/platform.h"

#include <QTextStream>

namespace cli {

void writeOut(const QString &text) {
    QTextStream out(stdout);
    out << text << '\n';
    out.flush();
}

void writeErr(const QString &text) {
    QTextStream err(stderr);
    err << text << '\n';
    err.flush();
}

} // namespace cli

namespace {

QString helpText() {
    return QStringLiteral(
        "Usage:\n"
        "  uplink [open] [--demo] [--workspace <name>] [--connect <id>] [<file>]\n"
        "  uplink workspaces list|create|remove|link|unlink [--color <c>] [--read-only] [--json]\n"
        "  uplink credentials list|add|remove [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink list [--workspace <name> | --all-workspaces] [--config <file>] [--favorites] [--protocol <ssh|rdp|vnc|web>] [--type <type>] [--group <name>] [--search <text>] [--json]\n"
        "  uplink add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--credential <id>] [--type <auto|type>] [--key <file>] [--extra-args <args>] [--notes <text>] [--favorite] [--ignore-cert] [--no-tls] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink remove <id> [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink import <file> [--format <auto|json|ssh|rtsz>] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink export <file> [--format <json|ssh>] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink check [<id>] [--timeout <ms>] [--workspace <name> | --all-workspaces] [--favorites] [--config <file>] [--json]\n"
        "  uplink --help | --version\n");
}

using Handler = int (*)(const cli::Arguments &, const cli::Context &);

struct Command {
    const char *name;
    Handler run;
    const char *flags;
    const char *options;
    bool selectsWorkspace = true;
};

constexpr Command commands[] = {
    {"workspaces", cli::runWorkspaces, "--read-only", "--color", false},
    {"list", cli::runList, "--all-workspaces --favorites", "--protocol --type --group --search"},
    {"check", cli::runCheck, "--all-workspaces --favorites", "--timeout"},
    {"credentials", cli::runCredentials, "", "--name --kind --user --domain --key"},
    {"add", cli::runAdd, "--favorite --ignore-cert --no-tls",
     "--name --protocol --host --port --user --domain --group --credential --type --key --extra-args --notes"},
    {"remove", cli::runRemove, "", ""},
    {"import", cli::runImport, "", "--format"},
    {"export", cli::runExport, "", "--format"},
};

const Command *findCommand(const QString &name) {
    for (const Command &command : commands) {
        if (name == QLatin1String(command.name))
            return &command;
    }
    return nullptr;
}

bool isHelp(const QString &argument) {
    return argument == QStringLiteral("--help") || argument == QStringLiteral("-h");
}

bool isVersion(const QString &argument) {
    return argument == QStringLiteral("--version") || argument == QStringLiteral("-v");
}

QString parseArguments(const Command &command, const QStringList &tokens, cli::Arguments &parsed) {
    QStringList flags = QString::fromLatin1(command.flags).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    flags.append(QStringLiteral("--json"));
    QStringList options = QString::fromLatin1(command.options).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (command.selectsWorkspace)
        options.append({QStringLiteral("--workspace"), QStringLiteral("--config")});

    bool positionalOnly = false;
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        const QString &token = tokens[i];
        if (!positionalOnly && token == QStringLiteral("--")) {
            positionalOnly = true;
            continue;
        }
        if (positionalOnly || !token.startsWith(QLatin1Char('-')) || token == QStringLiteral("-")) {
            parsed.positionals.append(token);
            continue;
        }
        const qsizetype split = token.indexOf(QLatin1Char('='));
        const QString name = split < 0 ? token : token.left(split);
        if (parsed.has(name))
            return QStringLiteral("Option specified more than once: %1").arg(name);
        if (options.contains(name)) {
            if (split < 0 && (i + 1 == tokens.size() || tokens[i + 1] == QStringLiteral("--")))
                return QStringLiteral("Missing value for %1.").arg(name);
            const QString value = split < 0 ? tokens[++i] : token.mid(split + 1);
            if ((name == QStringLiteral("--config") || name == QStringLiteral("--workspace")) && value.trimmed().isEmpty())
                return QStringLiteral("Missing value for %1.").arg(name);
            parsed.options.insert(name, value);
        } else if (flags.contains(name) && split < 0) {
            parsed.options.insert(name, {});
        } else {
            return QStringLiteral("Unknown option: %1").arg(token);
        }
    }

    const int selections = static_cast<int>(parsed.has(QStringLiteral("--workspace")))
        + static_cast<int>(parsed.has(QStringLiteral("--config")))
        + static_cast<int>(parsed.has(QStringLiteral("--all-workspaces")));
    if (selections > 1)
        return QStringLiteral("Choose only one of --workspace, --config, and --all-workspaces.");

    const QString name = QString::fromLatin1(command.name);
    const QString sub = parsed.positionals.value(0, QStringLiteral("list"));
    qsizetype maxPositionals = 1;
    if (name == QStringLiteral("workspaces") || name == QStringLiteral("credentials")) {
        maxPositionals = sub == QStringLiteral("list") ? 1 : 2;
        for (auto it = parsed.options.cbegin(); it != parsed.options.cend(); ++it) {
            if (name == QStringLiteral("workspaces")
                && ((it.key() == QStringLiteral("--color") && sub != QStringLiteral("create"))
                    || (it.key() == QStringLiteral("--read-only") && sub != QStringLiteral("link"))))
                return QStringLiteral("Option %1 is not supported by %2 %3.").arg(it.key(), name, sub);
            if (name == QStringLiteral("credentials") && sub != QStringLiteral("add") && options.contains(it.key())
                && it.key() != QStringLiteral("--config") && it.key() != QStringLiteral("--workspace"))
                return QStringLiteral("Option %1 is not supported by %2 %3.").arg(it.key(), name, sub);
        }
    } else if (name == QStringLiteral("list") || name == QStringLiteral("add")) {
        maxPositionals = 0;
    }
    if (parsed.positionals.size() > maxPositionals)
        return QStringLiteral("Unexpected argument: %1").arg(parsed.positionals[maxPositionals]);
    return {};
}

} // namespace

bool isCliInvocation(const QStringList &args) {
    const QString command = args.value(1);
    return isHelp(command) || isVersion(command) || findCommand(command);
}

int runCli(const QStringList &rawArgs) {
    const QString name = rawArgs.value(1);
    if (name.isEmpty())
        return 0;
    if (isHelp(name)) {
        cli::writeOut(helpText().trimmed());
        return 0;
    }
    for (qsizetype i = 2; i < rawArgs.size(); ++i) {
        if (rawArgs[i] == QStringLiteral("--"))
            break;
        if (isHelp(rawArgs[i])) {
            cli::writeOut(helpText().trimmed());
            return 0;
        }
    }
    if (isVersion(name)) {
        cli::writeOut(QStringLiteral("uplink %1").arg(QStringLiteral(UPLINK_VERSION)));
        return 0;
    }

    const Command *command = findCommand(name);
    if (!command) {
        cli::writeErr(QStringLiteral("Unknown command: %1").arg(name));
        return 1;
    }
    cli::Arguments args;
    const QString error = parseArguments(*command, rawArgs.mid(2), args);
    if (!error.isEmpty()) {
        cli::writeErr(error);
        return 1;
    }

    auto keyring = platform::createKeyring();
    cli::Context context{defaultStatePath(), {}, keyring.get()};
    if (!args.has(QStringLiteral("--config")))
        loadAppState(context.statePath, &context.appState);
    return command->run(args, context);
}
