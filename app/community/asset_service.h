#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QPointer>

class QNetworkReply;

namespace cavo::community {

class AssetService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY configurationChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)

public:
    explicit AssetService(QObject *parent = nullptr);

    [[nodiscard]] bool configured() const;
    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    void setConfiguration(const QString &baseUrl, const QString &ownerId);
    void setAccountConfiguration(const QString &baseUrl, const QString &token);

    void requestUploadTicket(const QString &purpose, const QString &contentType);
    void requestDownloadTicket(const QString &purpose, const QString &stableUrl);
    void uploadFile(const QString &purpose, const QString &path,
                    const QString &contentType, int formatVersion = 0);
    void downloadArtifact(const QVariantMap &artifact, const QString &destinationPath);
    void completePhoto(const QJsonObject &metadata);
    void cancelTransfer();
    qint64 uploadedBytes() const { return m_uploadedBytes; }
    qint64 uploadTotalBytes() const { return m_uploadTotalBytes; }

signals:
    void configurationChanged();
    void stateChanged();
    void uploadTicketReady(const QString &purpose, const QJsonObject &ticket);
    void downloadTicketReady(const QString &purpose, const QJsonObject &ticket);
    void artifactUploaded(const QString &purpose, const QVariantMap &artifact);
    void artifactDownloaded(const QString &path, const QVariantMap &artifact);
    void photoCompleted(const QJsonObject &metadata);
    void failed(const QString &code, const QString &message);
    void progressChanged();
    void accountAuthenticationExpired();
    void diagnostic(const QString &event, const QJsonObject &metadata);

private:
    enum class Operation {
        None,
        UploadTicket,
        UploadFileTicket,
        UploadFilePut,
        DownloadTicketOnly,
        DownloadTicket,
        DownloadGet,
        CompletePhoto
    };

    QUrl endpoint(const QString &path) const;
    void postJson(const QString &path, const QJsonObject &body, Operation operation);
    void handlePost(QNetworkReply *reply, Operation operation);
    void putUpload(const QJsonObject &ticket);
    void handlePut(QNetworkReply *reply);
    void getDownload(const QJsonObject &ticket);
    void handleGet(QNetworkReply *reply);
    void finish(QString label);
    void fail(QString code, QString message);
    void setState(QString state, QString label);

    QNetworkAccessManager m_network;
    QUrl m_baseUrl;
    QString m_ownerId;
    QString m_accountToken;
    bool m_accountMode = false;
    QString m_state = QStringLiteral("unconfigured");
    QString m_statusLabel = QStringLiteral("对象存储服务未配置");
    Operation m_operation = Operation::None;
    QString m_purpose;
    QString m_path;
    QString m_contentType;
    int m_formatVersion = 0;
    QByteArray m_uploadBytes;
    QVariantMap m_artifact;
    QPointer<QNetworkReply> m_activeReply;
    quint64 m_transferGeneration = 0;
    qint64 m_uploadedBytes = 0;
    qint64 m_uploadTotalBytes = 0;
};

} // namespace cavo::community
