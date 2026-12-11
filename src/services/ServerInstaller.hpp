#pragma once

#include "platform/ProcessTree.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

class ServerInstaller final : public QObject {
    Q_OBJECT
public:
    struct Release { QString version, minecraft; QUrl bundle; QByteArray digest; qint64 bytes = 0; };
    enum class Method { Pip, Bundle, Existing };

    explicit ServerInstaller(QObject *parent = nullptr, QString dataDirectory = {});
    ~ServerInstaller() override;
    void fetchReleases();
    const QList<Release> &releases() const { return releases_; }
    bool busy() const { return step_ != Step::Idle; }
    void install(Method method, const Release &release, QString python, const QString &existingExecutable = {});
    void cancel();
    static QStringList pythonCandidates();
    static QStringList endstoneCandidates(const QString &directory);

signals:
    void releasesReady(const QString &error);
    void progress(int amount, const QString &text);
    void output(const QString &text);
    void complete(const QString &error, const QString &executable, const QStringList &arguments,
                  const QString &version, const QString &minecraft);

private:
    enum class Step { Idle, Runtime, Download, Extract, Environment, Package, Verify, VerifyOptions };
    void beginProcess(Step step, const QString &program, const QStringList &arguments);
    void processFinished(int code, QProcess::ExitStatus status);
    void beginDownload();
    void downloadData();
    void finish(const QString &error);
    void createEnvironment();
    QString interpreter() const;

    QList<Release> releases_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    ProcessTree tree_;
    QProcess process_;
    QFile archive_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    QTimer timeout_;
    std::unique_ptr<QTemporaryDir> stage_;
    Method method_ = Method::Pip;
    Step step_ = Step::Idle;
    Release release_;
    QString python_, existing_, installedVersion_, failure_;
    QString dataDirectory_;
    QByteArray output_;
    qint64 received_ = 0;
    bool cancelled_ = false;
};
