#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>

// Follows the Omarchy theme live: its whole palette, whether it is light or
// dark, Hyprland's window rounding as radius, and shell.toml text scaling.
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor textDim READ textDim NOTIFY changed)
    Q_PROPERTY(QColor textFaint READ textFaint NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(int textSize READ textSize NOTIFY changed)
    Q_PROPERTY(qreal uiScale READ uiScale NOTIFY changed)
    Q_PROPERTY(qreal spaceScale READ spaceScale NOTIFY changed)
    Q_PROPERTY(QString monoFont READ monoFont NOTIFY changed)

public:
    // Tests pass a temp directory, a fake hyprctl, and their own event socket.
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {},
                   const QString &hyprlandEvents = {});
    ~Theme() override;

    QColor accent() const { return color("accent"); }
    QColor accentForeground() const;
    QColor background() const { return color("background"); }
    QColor foreground() const { return color("foreground"); }
    QColor textDim() const;
    QColor textFaint() const;
    QVariantMap colors() const;
    bool light() const { return m_light; }
    int radius() const { return m_radius; }
    int textSize() const { return m_textSize; }
    qreal uiScale() const { return m_textSize / 12.0; }
    qreal spaceScale() const { return m_spacingScale * (m_scaleWithFont ? uiScale() : 1.0); }
    QString monoFont() const { return m_monoFont; }
    Q_INVOKABLE int fontPx(int baseline) const;
    Q_INVOKABLE int spacePx(int baseline) const;

    struct Palette {
        QHash<QString, QColor> colors;
        bool light = false;
    };
    struct ShellMetrics {
        int baseSize = 12;
        qreal spacingScale = 1.0;
        bool scaleWithFont = true;
    };
    static Palette readThemeColors(const QString &path);
    static ShellMetrics readShellMetrics(const QString &themeShellPath, const QString &userShellPath);

signals:
    void changed();

private:
    QColor color(const QString &key) const;
    void reload();
    void refreshRounding();

    QString m_directory;
    QString m_userShellPath;
    bool m_watchFontconfig = false;
    QHash<QString, QColor> m_colors;
    bool m_light = false;
    int m_textSize = 12;
    qreal m_spacingScale = 1.0;
    bool m_scaleWithFont = true;
    QString m_monoFont;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
#ifdef Q_OS_WIN
    class NativeFilter;
    NativeFilter *m_windowsFilter = nullptr;
#endif
    QString m_hyprctl;
    int m_radius = 0;
    bool m_roundingAgain = false;
    QProcess m_roundingProcess;
    QTimer m_roundingTimeout;
    QLocalSocket m_events;
    QTimer m_reconnect;
};
