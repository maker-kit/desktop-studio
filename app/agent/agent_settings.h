#pragma once

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantMap>
#include <QPointer>
class QNetworkAccessManager;
class QNetworkReply;

namespace cavo::agent {

struct AgentConfiguration {
    QString baseUrl;
    QString model;
    QByteArray apiKey;
    bool imageSupport = false;
    bool automatic = false;
    QJsonArray candidates;

    bool complete() const;
    bool connectionComplete() const;
    QJsonObject coreOptions() const;
    bool operator==(const AgentConfiguration &) const = default;
};

class AgentSettings final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString baseUrl READ baseUrl NOTIFY changed)
    Q_PROPERTY(QString model READ model NOTIFY changed)
    Q_PROPERTY(QString modelSelection READ modelSelection NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic NOTIFY changed)
    Q_PROPERTY(QVariantList modelCandidates READ modelCandidates NOTIFY changed)
    Q_PROPERTY(QString apiKey READ apiKey NOTIFY changed)
    Q_PROPERTY(bool imageSupport READ imageSupport NOTIFY changed)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool connectionConfigured READ connectionConfigured NOTIFY changed)
    Q_PROPERTY(QStringList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QString modelsStatus READ modelsStatus NOTIFY modelsChanged)
    Q_PROPERTY(bool modelsLoading READ modelsLoading NOTIFY modelsChanged)
    Q_PROPERTY(QString filePath READ filePath CONSTANT)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
public:
    explicit AgentSettings(QString filePath = {}, QObject *parent = nullptr);
    static AgentSettings *instance();
    QString baseUrl() const { return m_configuration.baseUrl; }
    QString model() const { return m_configuration.model; }
    QString modelSelection() const { return automatic() ? QStringLiteral("Auto") : model(); }
    bool automatic() const { return m_configuration.automatic; }
    QVariantList modelCandidates() const;
    QString apiKey() const { return QString::fromUtf8(m_configuration.apiKey); }
    bool imageSupport() const { return configuration().imageSupport; }
    bool configured() const { return configuration().complete(); }
    bool connectionConfigured() const { return m_configuration.connectionComplete(); }
    QStringList models() const { return m_models; }
    QString modelsStatus() const { return m_modelsStatus; }
    bool modelsLoading() const { return m_modelsLoading; }
    QString filePath() const { return m_filePath; }
    QString status() const { return m_status; }
    AgentConfiguration configuration() const;
    Q_INVOKABLE bool reload();
    Q_INVOKABLE void fetchModels(const QString &baseUrl, const QString &apiKey);
    Q_INVOKABLE QVariantList discoveredCandidates(const QString &baseUrl, const QString &apiKey) const;
    Q_INVOKABLE void invalidateModels();
    Q_INVOKABLE void cancelModelDiscovery();
    Q_INVOKABLE void startModelDiscovery();
    Q_INVOKABLE bool selectModel(const QString &model);
    Q_INVOKABLE QVariantMap validate(const QString &baseUrl, const QString &model, const QString &apiKey) const;
    Q_INVOKABLE bool save(const QString &baseUrl, const QString &model,
                          const QString &apiKey, bool imageSupport);
    Q_INVOKABLE bool saveSelection(const QString &baseUrl, const QString &model,
                                  const QString &apiKey, bool imageSupport, bool automatic);
    Q_INVOKABLE bool saveRouting(const QString &baseUrl, const QString &model,
                                const QString &apiKey, bool imageSupport, bool automatic,
                                const QVariantList &candidates);
    Q_INVOKABLE bool setModelCandidate(const QString &model, int priority, const QStringList &capabilities);
    Q_INVOKABLE bool removeModelCandidate(const QString &model);
signals:
    void changed();
    void statusChanged();
    void modelsChanged();
private:
    bool report(const QString &status, bool success = false);
    bool persist(const AgentConfiguration &configuration);
    bool catalogMatchesConfiguration() const;
    QString m_filePath;
    QString m_status;
    AgentConfiguration m_configuration;
    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_modelsReply;
    quint64 m_modelsGeneration = 0;
    QByteArray m_modelsConnection;
    QStringList m_models;
    QJsonArray m_catalogCandidates;
    QStringList m_nonChatModels;
    QString m_modelsStatus;
    bool m_modelsLoading = false;
    bool m_startupDiscoveryStarted = false;
};
}

Q_DECLARE_METATYPE(cavo::agent::AgentConfiguration)
