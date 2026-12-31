#pragma once

#include <QObject>
#include <QProcess>
#include <QString>

class OmarchyPluginManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasOmarchy READ hasOmarchy NOTIFY stateChanged)
    Q_PROPERTY(bool bundleFound READ bundleFound NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(bool linked READ linked NOTIFY stateChanged)
    Q_PROPERTY(bool enabled READ enabled NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY stateChanged)
    Q_PROPERTY(QString targetPath READ targetPath NOTIFY stateChanged)
    Q_PROPERTY(QString placementSection READ placementSection NOTIFY stateChanged)

public:
    static QString pluginId();
    static QString defaultBundlePath();
    static QString defaultPluginsDir();

    explicit OmarchyPluginManager(const QString &omarchyExecutable = {},
                                  const QString &bundleDirOverride = {},
                                  const QString &pluginsDirOverride = {},
                                  QObject *parent = nullptr);
    ~OmarchyPluginManager() override;

    bool hasOmarchy() const { return !m_omarchyExecutable.isEmpty(); }
    bool bundleFound() const { return !m_sourcePath.isEmpty(); }
    bool available() const { return hasOmarchy() && bundleFound(); }
    bool linked() const { return m_linked; }
    bool enabled() const { return m_enabled; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString sourcePath() const { return m_sourcePath; }
    QString targetPath() const { return m_targetPath; }
    QString placementSection() const { return m_placementSection; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setEnabled(bool enable, const QString &section = {});
    Q_INVOKABLE void moveToSection(const QString &section);
    Q_INVOKABLE void clearError();

signals:
    void stateChanged();
    void busyChanged();
    void errorChanged();

private:
    enum class Op {
        None,
        Refresh,
        RescanThenEnable,
        Enable,
        Disable,
        Move
    };

    void startProcess(Op op, const QStringList &args, const QString &program = {});
    QString findShellExecutable() const;
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void parsePluginList(const QByteArray &output);
    void updateLocalState();
    void setBusy(bool busy);
    void setError(const QString &message);
    bool ensureSymlink(QString *errorOut);
    void removeOwnedSymlink();
    static QString normalizeSection(const QString &section);

    QString m_omarchyExecutable;
    QString m_sourcePath;
    QString m_pluginsDir;
    QString m_targetPath;
    QString m_placementSection = QStringLiteral("right");
    QString m_pendingSection;
    bool m_linked = false;
    bool m_enabled = false;
    bool m_busy = false;
    bool m_refreshAfterOp = false;
    bool m_createdSymlinkForEnable = false;
    QString m_error;
    Op m_currentOp = Op::None;
    QProcess *m_process = nullptr;
};
