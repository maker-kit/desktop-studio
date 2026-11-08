#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>
#include <QVariantList>

namespace cavo::community {

class CommunityService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString statusLabel READ statusLabel NOTIFY stateChanged)
    Q_PROPERTY(QVariantList works READ works NOTIFY worksChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY endpointChanged)
    Q_PROPERTY(QString endpoint READ endpoint WRITE setEndpoint NOTIFY endpointChanged)

public:
    explicit CommunityService(QObject *parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] QString statusLabel() const;
    [[nodiscard]] QVariantList works() const;
    [[nodiscard]] bool configured() const;
    [[nodiscard]] QString endpoint() const;
    void setEndpoint(const QString &endpoint);

    Q_INVOKABLE void listWorks(int offset = 0, int limit = 12);
    Q_INVOKABLE void clearError();

signals:
    void stateChanged();
    void worksChanged();
    void endpointChanged();

private:
    void callTool(const QString &name, const QJsonObject &arguments);
    void handleReply(QNetworkReply *reply, const QString &toolName);
    void setState(QString state, QString label);

    QNetworkAccessManager m_network;
    QUrl m_endpoint;
    QVariantList m_works;
    QString m_state = QStringLiteral("unconfigured");
    QString m_statusLabel = QStringLiteral("设置 CAVO_COMMUNITY_MCP_URL 后连接真实社区");
    quint64 m_requestId = 0;
};

} // namespace cavo::community
