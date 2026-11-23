#pragma once

#include <QJsonObject>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include "app/community/asset_service.h"
#include <memory>

class QNetworkReply;

namespace cavo::community {

class CommunityService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(QVariantList works READ works NOTIFY worksChanged)
    Q_PROPERTY(int totalWorks READ totalWorks NOTIFY worksChanged)
    Q_PROPERTY(QVariantList localExamples READ localExamples CONSTANT)
    Q_PROPERTY(QVariantMap workDetail READ workDetail NOTIFY workDetailChanged)
    Q_PROPERTY(bool workDetailOpenable READ workDetailOpenable NOTIFY workDetailChanged)
    Q_PROPERTY(QString lastPublishedWorkId READ lastPublishedWorkId NOTIFY lastPublishedWorkIdChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY endpointChanged)
    Q_PROPERTY(bool authenticated READ authenticated NOTIFY authenticationChanged)
    Q_PROPERTY(QString endpoint READ endpoint WRITE setEndpoint NOTIFY endpointChanged)

public:
    explicit CommunityService(QObject *parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QVariantList works() const;
    [[nodiscard]] int totalWorks() const;
    [[nodiscard]] QVariantList localExamples() const;
    [[nodiscard]] QVariantMap localExample(const QString &workId) const;
    [[nodiscard]] QVariantMap workDetail() const;
    [[nodiscard]] bool workDetailOpenable() const;
    [[nodiscard]] QVariantMap workDetailImportArtifact() const;
    [[nodiscard]] QString lastPublishedWorkId() const;
    [[nodiscard]] bool configured() const;
    [[nodiscard]] bool authenticated() const;
    [[nodiscard]] QString endpoint() const;
    void setEndpoint(const QString &endpoint);
    void setConfigurationError(const QString &message);
    void setAccessToken(const QString &accessToken);
    void setCoverConfiguration(const QString &assetBaseUrl, const QString &ownerId, const QString &cacheDirectory = {});

    Q_INVOKABLE void listWorks(int offset = 0, int limit = 12);
    Q_INVOKABLE void getWork(const QString &workId);
    Q_INVOKABLE void publishWork(const QString &title, const QString &description,
                                 const QVariantList &artifacts,
                                 const QString &clientPublishId = QString());
    Q_INVOKABLE void clearError();

signals:
    void stateChanged();
    void worksChanged();
    void workDetailChanged();
    void lastPublishedWorkIdChanged();
    void endpointChanged();
    void authenticationChanged();
    void workPublished(const QString &workId);

private:
    enum class ReplyKind { Initialize, Initialized, Tool };

    void callTool(const QString &name, const QJsonObject &arguments);
    void initializeSession();
    void sendInitialized();
    void sendPendingTool();
    void postJson(const QJsonObject &body, ReplyKind kind);
    void handleReply(QNetworkReply *reply, ReplyKind kind);
    void handleToolResult(const QJsonObject &result);
    void resetSession();
    void fail(QString message);
    void setState(QString state, QString label);
    void prepareCovers();
    void nextCover();
    void publishCover(const QString &key, const QUrl &source, const QString &state);
    void decorateCover(QVariantMap &work) const;

    QNetworkAccessManager m_network;
    QUrl m_endpoint;
    QVariantList m_works;
    QVariantList m_localExamples;
    QVariantMap m_workDetail;
    QString m_lastPublishedWorkId;
    QString m_accessToken;
    QString m_sessionId;
    QString m_protocolVersion;
    QString m_pendingTool;
    QJsonObject m_pendingArguments;
    QString m_activeTool;
    QJsonObject m_activeArguments;
    quint64 m_generation = 0;
    int m_nextListOffset = 0;
    int m_totalWorks = -1;
    QString m_state = QStringLiteral("unconfigured");
    QString m_statusLabel = QStringLiteral("设置 CAVO_COMMUNITY_MCP_URL 后连接真实社区");
    quint64 m_requestId = 0;
    bool m_requestActive = false;
    std::unique_ptr<AssetService> m_coverAssets;
    QString m_coverDirectory;
    QHash<QString, QUrl> m_coverSources;
    QHash<QString, QString> m_coverStates;
    QList<QVariantMap> m_coverQueue;
    QVariantMap m_activeCover;
};

} // namespace cavo::community
