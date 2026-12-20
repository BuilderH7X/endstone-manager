// Included by the verification-only build overlay.
#include <QDesktopServices>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include "ui/themes/TypographyManager.hpp"

namespace {
class VerificationReply final : public QNetworkReply {
public:
    VerificationReply(const QNetworkRequest &logical, QNetworkReply *wire, QObject *parent)
        : QNetworkReply(parent), wire_(wire)
    {
        setRequest(logical);
        setUrl(logical.url());
        open(ReadOnly | Unbuffered);
        connect(wire, &QNetworkReply::readyRead, this, &QNetworkReply::readyRead);
        connect(wire, &QNetworkReply::finished, this, [this] {
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute,
                wire_->attribute(QNetworkRequest::HttpStatusCodeAttribute));
            if (wire_->error() != NoError)
                setError(wire_->error(), wire_->errorString());
            setFinished(true);
            emit finished();
        });
    }

    ~VerificationReply() override { if (wire_) wire_->deleteLater(); }
    void abort() override { wire_->abort(); }
    qint64 bytesAvailable() const override { return wire_->bytesAvailable() + QIODevice::bytesAvailable(); }

protected:
    qint64 readData(char *data, qint64 maximum) override { return wire_->read(data, maximum); }

private:
    QPointer<QNetworkReply> wire_;
};

class VerificationNetwork final : public QNetworkAccessManager {
public:
    explicit VerificationNetwork(QUrl base) : base_(std::move(base)) {}

protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &logical, QIODevice *) override
    {
        QUrl local = base_;
        local.setPath("/" + logical.url().fileName());
        return new VerificationReply(logical, wire_.get(QNetworkRequest(local)), this);
    }

private:
    QUrl base_;
    QNetworkAccessManager wire_;
};
}
