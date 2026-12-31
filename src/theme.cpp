// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"
#include "fs_helpers.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

// Without Omarchy: a dark surface and Omarchy's fallback yellow.
const QHash<QString, QColor> &fallbackColors() {
    static const QHash<QString, QColor> colors{
        {"accent", QColor("#FFD60A")},  {"background", QColor("#0e0e10")}, {"foreground", QColor("#e6e6e9")},
        {"selection", QColor("#3a3a40")}, {"muted", QColor("#5c5c66")},    {"red", QColor("#f7768e")},
        {"green", QColor("#9ece6a")},   {"yellow", QColor("#e0af68")},     {"orange", QColor("#ff9e64")},
        {"blue", QColor("#7aa2f7")},    {"magenta", QColor("#bb9af7")},    {"cyan", QColor("#7dcfff")},
    };
    return colors;
}

// Older and hand-made themes name some colors differently. Each key takes the
// first of its other names the theme has, in the order omarchy-theme-color
// (Omarchy's full resolver) tries them.
const QList<QStringList> &aliases() {
    static const QList<QStringList> aliases{
        {"background", "bg", "color0"}, {"foreground", "fg", "color7"}, {"red", "color1"},
        {"green", "color2"}, {"yellow", "color3"}, {"blue", "color4"}, {"magenta", "color5", "purple"},
        {"cyan", "color6"}, {"muted", "color8", "dark_foreground"},
        {"selection", "selection_background", "color8", "background"}, {"orange", "yellow"},
    };
    return aliases;
}

double luminance(const QColor &c) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

QColor mixColors(const QColor &a, const QColor &b, double weightB) {
    const double w = std::clamp(weightB, 0.0, 1.0);
    return QColor(static_cast<int>(std::lround(a.red() * (1.0 - w) + b.red() * w)),
                  static_cast<int>(std::lround(a.green() * (1.0 - w) + b.green() * w)),
                  static_cast<int>(std::lround(a.blue() * (1.0 - w) + b.blue() * w)));
}

void parseShellTomlFile(const QString &path, Theme::ShellMetrics *metrics) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    static const QRegularExpression sectionRe(R"re(^\s*\[([a-z0-9_.-]+)\]\s*(?:#.*)?$)re");
    static const QRegularExpression kvRe(R"re(^\s*([a-z0-9_-]+)\s*=\s*(.+?)\s*$)re");
    QString section;
    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (const auto sm = sectionRe.match(line); sm.hasMatch()) {
            section = sm.captured(1);
            continue;
        }
        const auto kv = kvRe.match(line);
        if (!kv.hasMatch())
            continue;
        const QString key = kv.captured(1);
        QString raw = kv.captured(2);
        const int commentPos = raw.indexOf('#');
        if (commentPos >= 0)
            raw = raw.left(commentPos).trimmed();
        if ((raw.startsWith('"') && raw.endsWith('"')) || (raw.startsWith('\'') && raw.endsWith('\'')))
            raw = raw.mid(1, raw.size() - 2).trimmed();

        if (section == QLatin1String("font") && key == QLatin1String("base-size")) {
            bool ok = false;
            const double val = raw.toDouble(&ok);
            if (ok && std::isfinite(val) && val > 0.0)
                metrics->baseSize = std::clamp(static_cast<int>(std::lround(val)), 8, 28);
        } else if (section == QLatin1String("spacing")) {
            if (key == QLatin1String("scale")) {
                bool ok = false;
                const double val = raw.toDouble(&ok);
                if (ok && std::isfinite(val) && val > 0.0)
                    metrics->spacingScale = std::clamp(val, 0.5, 2.5);
            } else if (key == QLatin1String("scale-with-font")) {
                if (raw == QLatin1String("true"))
                    metrics->scaleWithFont = true;
                else if (raw == QLatin1String("false"))
                    metrics->scaleWithFont = false;
            }
        }
    }
}

QString preferredMonoFont() {
#ifdef Q_OS_WIN
    const QStringList families = QFontDatabase::families();
    for (const QString &candidate : {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")}) {
        if (families.contains(candidate, Qt::CaseInsensitive))
            return candidate;
    }
#endif
    const QString fixedFamily = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    return fixedFamily.isEmpty() ? QStringLiteral("monospace") : fixedFamily;
}

#ifdef Q_OS_WIN
QColor colorFromAccentPalette(const QByteArray &palette, int index) {
    const int offset = index * 4;
    if (palette.size() < offset + 3)
        return {};
    return QColor(quint8(palette.at(offset)), quint8(palette.at(offset + 1)), quint8(palette.at(offset + 2)));
}

QByteArray windowsRegistryBinary(const wchar_t *subKey, const wchar_t *valueName) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, subKey, valueName, RRF_RT_REG_BINARY, &type, nullptr, &size) != ERROR_SUCCESS
        || size == 0) {
        return {};
    }
    QByteArray bytes(int(size), Qt::Uninitialized);
    if (RegGetValueW(HKEY_CURRENT_USER, subKey, valueName, RRF_RT_REG_BINARY, &type, bytes.data(), &size) != ERROR_SUCCESS)
        return {};
    bytes.resize(int(size));
    return bytes;
}

bool windowsAppsUseLightTheme() {
    const QSettings personalize(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                                QSettings::NativeFormat);
    if (personalize.contains(QStringLiteral("AppsUseLightTheme")))
        return personalize.value(QStringLiteral("AppsUseLightTheme")).toInt() != 0;
    if (QGuiApplication::styleHints())
        return QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Dark;
    return true;
}

QColor windowsAccentColor(bool light) {
    // QSettings turns REG_BINARY into a QString on this platform, so read the
    // palette with the Win32 API to keep the original RGBA bytes.
    const QByteArray palette = windowsRegistryBinary(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                                                     L"AccentPalette");
    // AccentPalette stores light3, light2, light1, accent, dark1, dark2, dark3.
    // Match WinUI 3 / Fluent 2 button accent tokens: Dark1 in light mode (white label)
    // and Light2 in dark mode (dark label).
    QColor accent = light ? colorFromAccentPalette(palette, 4) : colorFromAccentPalette(palette, 1);
    if (!accent.isValid())
        accent = colorFromAccentPalette(palette, 3);
    if (!accent.isValid()) {
        const QSettings dwm(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM"), QSettings::NativeFormat);
        bool ok = false;
        const quint32 raw = dwm.value(QStringLiteral("AccentColor")).toUInt(&ok);
        if (ok)
            accent = QColor(int(raw & 0xFFu), int((raw >> 8) & 0xFFu), int((raw >> 16) & 0xFFu));
    }
    return accent.isValid() ? accent : QColor(light ? QStringLiteral("#0067C0") : QStringLiteral("#4CC2FF"));
}

Theme::Palette windowsSystemPalette() {
    Theme::Palette palette;
    palette.light = windowsAppsUseLightTheme();
    const QColor accent = windowsAccentColor(palette.light);
    auto put = [&](const char *key, const QColor &color) { palette.colors.insert(QLatin1String(key), color); };

    put("accent", accent);
    put("blue", accent);
    if (palette.light) {
        const QColor background(QStringLiteral("#F3F3F3"));
        put("background", background);
        put("foreground", QColor(QStringLiteral("#1A1A1A")));
        put("lighter_background", QColor(QStringLiteral("#FFFFFF")));
        put("dark_background", QColor(QStringLiteral("#F9F9F9")));
        put("muted", QColor(QStringLiteral("#5D5D5D")));
        put("dark_foreground", QColor(QStringLiteral("#5D5D5D")));
        put("bright_foreground", QColor(QStringLiteral("#000000")));
        put("selection", mixColors(background, accent, 0.12));
        put("red", QColor(QStringLiteral("#C42B1C")));
        put("green", QColor(QStringLiteral("#0F7B0F")));
        put("yellow", QColor(QStringLiteral("#9D5D00")));
        put("orange", QColor(QStringLiteral("#CA5010")));
        put("magenta", QColor(QStringLiteral("#881798")));
        put("cyan", QColor(QStringLiteral("#038387")));
    } else {
        const QColor background(QStringLiteral("#202020"));
        put("background", background);
        put("foreground", QColor(QStringLiteral("#FFFFFF")));
        put("lighter_background", QColor(QStringLiteral("#2C2C2C")));
        put("dark_background", QColor(QStringLiteral("#1C1C1C")));
        put("muted", QColor(QStringLiteral("#A0A0A0")));
        put("dark_foreground", QColor(QStringLiteral("#C5C5C5")));
        put("bright_foreground", QColor(QStringLiteral("#FFFFFF")));
        put("selection", mixColors(background, accent, 0.22));
        put("red", QColor(QStringLiteral("#FF99A4")));
        put("green", QColor(QStringLiteral("#6CCB5F")));
        put("yellow", QColor(QStringLiteral("#FCE100")));
        put("orange", QColor(QStringLiteral("#F7630C")));
        put("magenta", QColor(QStringLiteral("#D4A1E0")));
        put("cyan", QColor(QStringLiteral("#61D6D6")));
    }
    return palette;
}
#endif

} // namespace

#ifdef Q_OS_WIN
class Theme::NativeFilter : public QAbstractNativeEventFilter {
public:
    explicit NativeFilter(Theme *theme) : m_theme(theme) {}

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *) override {
        if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
            return false;
        const auto *msg = static_cast<MSG *>(message);
        if (msg->message == WM_SETTINGCHANGE || msg->message == WM_THEMECHANGED
            || msg->message == WM_DWMCOLORIZATIONCOLORCHANGED || msg->message == WM_SYSCOLORCHANGE) {
            m_theme->m_debounce.start();
        }
        return false;
    }

private:
    Theme *m_theme = nullptr;
};
#endif

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl, const QString &hyprlandEvents)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory),
      m_userShellPath(directory.isEmpty() ? QDir::homePath() + "/.config/omarchy/shell.toml"
                                          : m_directory + "/shell.toml"),
      m_watchFontconfig(directory.isEmpty()) {
    m_monoFont = preferredMonoFont();
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // Corners follow Hyprland's effective rounding, which themes and personal
    // overrides can both set, so ask hyprctl rather than reading its config.
    // Without Hyprland the corners stay sharp on Linux (Omarchy default),
    // and match Windows 11 Fluent rounding (4px controls, 8px overlays) on Windows.
    const bool hyprland = directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl : hyprland ? QStandardPaths::findExecutable("hyprctl") : QString();
#ifdef Q_OS_WIN
    if (m_hyprctl.isEmpty())
        m_radius = 8;
#endif
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code == 0 && status == QProcess::NormalExit && value.isDouble() && value.toInt(-1) >= 0
            && value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
        if (m_roundingAgain) {
            m_roundingAgain = false;
            refreshRounding();
        }
    });

    // Hyprland announces a reload on its event socket once the new values are
    // in effect (a theme switch, the user's own config), so ask again then
    // rather than polling.
    const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString events = !hyprlandEvents.isEmpty() ? hyprlandEvents
                         : (hyprland && !runtimeDir.isEmpty())
                               ? runtimeDir + "/hypr/" + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/.socket2.sock"
                               : QString();
    connect(&m_events, &QLocalSocket::readyRead, this, [this] {
        while (m_events.canReadLine())
            if (m_events.readLine().startsWith("configreloaded>>"))
                refreshRounding();
    });
    // Asked again on every connection, since a reload may have come between.
    connect(&m_events, &QLocalSocket::connected, this, [this] {
        m_reconnect.setInterval(1000);
        refreshRounding();
    });
    // A socket that can't be reached or drops is tried again, less often each time.
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(1000);
    connect(&m_events, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_events, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_reconnect, &QTimer::timeout, this, [this, events] {
        m_reconnect.setInterval(std::min(m_reconnect.interval() * 2, 60000));
        m_events.abort();
        m_events.connectToServer(events, QIODevice::ReadOnly);
    });
    if (!events.isEmpty())
        m_events.connectToServer(events, QIODevice::ReadOnly);
#ifdef Q_OS_WIN
    if (QGuiApplication::styleHints()) {
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { m_debounce.start(); });
    }
    if (QCoreApplication::instance()) {
        m_windowsFilter = new NativeFilter(this);
        QCoreApplication::instance()->installNativeEventFilter(m_windowsFilter);
    }
#endif
    refreshRounding();
    reload();
}

Theme::~Theme() {
    // Nothing reconnects or asks again while the members go.
#ifdef Q_OS_WIN
    if (m_windowsFilter) {
        if (QCoreApplication::instance())
            QCoreApplication::instance()->removeNativeEventFilter(m_windowsFilter);
        delete m_windowsFilter;
        m_windowsFilter = nullptr;
    }
#endif
    m_events.disconnect();
    m_roundingProcess.disconnect();
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty())
        return;
    // A query still running may have read the value from before the reload.
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingAgain = true;
        return;
    }
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

// Every `key = "#rrggbb"` in a colors.toml, quoted or bare, with or without a
// trailing comment, and whether the theme is light: its `mode`, a light.mode
// file beside it, or failing both a light background, as Omarchy decides it.
Theme::Palette Theme::readThemeColors(const QString &path) {
    Palette palette;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return palette;
    static const QRegularExpression entry(R"re(^\s*([a-z0-9_]+)\s*=\s*(["']?)(#[0-9a-fA-F]{6}|light|dark)\2\s*(#.*)?$)re");
    QHash<QString, QString> modes;
    while (!file.atEnd()) {
        const auto match = entry.match(QString::fromUtf8(file.readLine()).trimmed());
        if (!match.hasMatch())
            continue;
        const QString key = match.captured(1), value = match.captured(3);
        if (value.startsWith('#'))
            palette.colors.insert(key, QColor(value));
        else
            modes.insert(key, value);
    }
    for (const QStringList &names : aliases())
        for (const QString &name : names.mid(1))
            if (!palette.colors.contains(names.first()) && palette.colors.contains(name))
                palette.colors.insert(names.first(), palette.colors.value(name));

    QString mode = modes.value("mode", modes.value("theme_type"));
    if (mode.isEmpty() && QFileInfo::exists(QFileInfo(path).absolutePath() + "/light.mode"))
        mode = "light";
    if (mode.isEmpty() && palette.colors.contains("background")) {
        const QColor background = palette.colors.value("background");
        mode = background.red() + background.green() + background.blue() > 382 ? "light" : "dark";
    }
    palette.light = mode == "light";

    // Derive tonal surface roles when a minimal or ANSI-only theme omits them so
    // the three-pane layout preserves clear structural separation.
    if (palette.colors.contains("background") && palette.colors.contains("foreground")) {
        const QColor bg = palette.colors.value("background");
        const QColor fg = palette.colors.value("foreground");
        if (!palette.colors.contains("lighter_background")) {
            palette.colors.insert("lighter_background",
                                  palette.light ? mixColors(bg, QColor(Qt::white), 0.55) : mixColors(bg, fg, 0.05));
        }
        if (!palette.colors.contains("dark_background")) {
            palette.colors.insert("dark_background",
                                  palette.light ? mixColors(bg, fg, 0.06) : mixColors(bg, QColor(Qt::black), 0.22));
        }
        if (!palette.colors.contains("bright_foreground"))
            palette.colors.insert("bright_foreground", fg);
    }
    return palette;
}

Theme::ShellMetrics Theme::readShellMetrics(const QString &themeShellPath, const QString &userShellPath) {
    ShellMetrics metrics;
    parseShellTomlFile(themeShellPath, &metrics);
    parseShellTomlFile(userShellPath, &metrics);
    return metrics;
}

int Theme::fontPx(int baseline) const {
    if (baseline <= 0)
        return 0;
    return std::max(1, static_cast<int>(std::lround(baseline * uiScale())));
}

int Theme::spacePx(int baseline) const {
    if (baseline <= 0)
        return 0;
    return std::max(1, static_cast<int>(std::lround(baseline * spaceScale())));
}

QColor Theme::color(const QString &key) const {
    if (const auto it = m_colors.constFind(key); it != m_colors.constEnd())
        return *it;
    return fallbackColors().value(key, fallbackColors().value("foreground"));
}

QVariantMap Theme::colors() const {
    QVariantMap colors;
    for (auto it = fallbackColors().begin(); it != fallbackColors().end(); ++it)
        colors.insert(it.key(), it.value());
    for (auto it = m_colors.begin(); it != m_colors.end(); ++it)
        colors.insert(it.key(), it.value());
    return colors;
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QColor Theme::accentForeground() const {
    return luminance(accent()) > .179 ? QColor("black") : QColor("white");
}

QColor Theme::textDim() const {
    if (m_colors.contains("dark_foreground"))
        return m_colors.value("dark_foreground");
    if (m_colors.contains("dark_fg"))
        return m_colors.value("dark_fg");
    return m_light ? mixColors(foreground(), background(), 1.0 / 3.0) : foreground().darker(150);
}

QColor Theme::textFaint() const {
    if (m_colors.contains("muted"))
        return m_colors.value("muted");
    return m_light ? mixColors(foreground(), background(), 0.5) : foreground().darker(200);
}

void Theme::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    auto addWithAncestor = [](QStringList *out, const QString &target) {
        const QString ancestor = nearestExistingAncestor(target);
        if (!ancestor.isEmpty())
            *out << ancestor << QFileInfo(ancestor).absolutePath();
        *out << target;
    };
    QStringList candidates;
    addWithAncestor(&candidates, m_directory);
    candidates << (m_directory + "/theme") << (m_directory + "/theme/colors.toml")
               << (m_directory + "/theme/shell.toml");
    addWithAncestor(&candidates, m_userShellPath);
    if (m_watchFontconfig)
        addWithAncestor(&candidates, QDir::homePath() + "/.config/fontconfig/fonts.conf");
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    Palette palette = readThemeColors(m_directory + "/theme/colors.toml");
#ifdef Q_OS_WIN
    // Without an Omarchy theme, follow the current Windows app mode and accent.
    if (palette.colors.isEmpty())
        palette = windowsSystemPalette();
#endif
    const bool light = palette.colors.isEmpty() ? false : palette.light;
    const ShellMetrics shell = readShellMetrics(m_directory + "/theme/shell.toml", m_userShellPath);
    const QString nextMono = preferredMonoFont();
    if (palette.colors != m_colors || light != m_light || shell.baseSize != m_textSize
        || !qFuzzyCompare(shell.spacingScale, m_spacingScale) || shell.scaleWithFont != m_scaleWithFont
        || nextMono != m_monoFont) {
        m_colors = palette.colors;
        m_light = light;
        m_textSize = shell.baseSize;
        m_spacingScale = shell.spacingScale;
        m_scaleWithFont = shell.scaleWithFont;
        m_monoFont = nextMono;
        emit changed();
    }
}
