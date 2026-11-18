#include "app/shell/runtime_configuration.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

namespace {

QString writeConfiguration(const QTemporaryDir &directory, const QByteArray &bytes)
{
    const auto path = directory.filePath("runtime.json");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return {};
    return path;
}

const QByteArray validConfiguration = "{\"schemaVersion\":1,\"community\":{"
    "\"mcpUrl\":\"http://127.0.0.1:18082/mcp\",\"assetHttpUrl\":\"http://127.0.0.1:18080\","
    "\"assetOwnerId\":\"configured-owner\"}}";

} // namespace

class RuntimeConfigurationTests final : public QObject {
    Q_OBJECT
private slots:
    void bundledConfigurationIgnoresWorkingDirectory();
    void externalConfiguration();
    void environmentOverrides();
    void emptyOverrideDisables();
    void invalidConfiguration_data();
    void invalidConfiguration();
    void missingFileDoesNotFallBack();
    void deviceAccessUsesExplicitEndpointsAndEmptyOverrides();
};

void RuntimeConfigurationTests::bundledConfigurationIgnoresWorkingDirectory()
{
    QTemporaryDir directory;
    const auto previous = QDir::currentPath();
    QVERIFY(QDir::setCurrent(directory.path()));
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration({});
    QVERIFY(QDir::setCurrent(previous));
    QVERIFY2(configuration.error.isEmpty(), qPrintable(configuration.error));
}

void RuntimeConfigurationTests::externalConfiguration()
{
    QTemporaryDir directory;
    const auto path = writeConfiguration(directory, validConfiguration);
    QVERIFY(!path.isEmpty());
    QProcessEnvironment environment;
    environment.insert("CAVO_RUNTIME_CONFIG", path);
    environment.insert("CAVO_COMMUNITY_ACCESS_TOKEN", "memory-only-token");
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration(environment, ":/missing-default");
    QVERIFY(configuration.error.isEmpty());
    QCOMPARE(configuration.mcpUrl, "http://127.0.0.1:18082/mcp");
    QCOMPARE(configuration.assetHttpUrl, "http://127.0.0.1:18080");
    QCOMPARE(configuration.assetOwnerId, "configured-owner");
}

void RuntimeConfigurationTests::environmentOverrides()
{
    QTemporaryDir directory;
    const auto path = writeConfiguration(directory, validConfiguration);
    QProcessEnvironment environment;
    environment.insert("CAVO_COMMUNITY_MCP_URL", " https://community.example/mcp ");
    environment.insert("CAVO_IOT_HTTP_URL", "https://assets.example");
    environment.insert("CAVO_IOT_OWNER_ID", "override-owner");
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration(environment, path);
    QVERIFY(configuration.error.isEmpty());
    QCOMPARE(configuration.mcpUrl, "https://community.example/mcp");
    QCOMPARE(configuration.assetHttpUrl, "https://assets.example");
    QCOMPARE(configuration.assetOwnerId, "override-owner");
}

void RuntimeConfigurationTests::emptyOverrideDisables()
{
    QTemporaryDir directory;
    const auto path = writeConfiguration(directory, validConfiguration);
    QProcessEnvironment environment;
    environment.insert("CAVO_COMMUNITY_MCP_URL", "");
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration(environment, path);
    QVERIFY(configuration.error.isEmpty());
    QVERIFY(configuration.mcpUrl.isEmpty());
    QCOMPARE(configuration.assetOwnerId, "configured-owner");
}

void RuntimeConfigurationTests::invalidConfiguration_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("invalid-json") << QByteArray("{broken");
    QTest::newRow("wrong-version") << QByteArray("{\"schemaVersion\":2,\"community\":{}}");
    QTest::newRow("wrong-field") << QByteArray("{\"schemaVersion\":1,\"community\":{\"mcpUrl\":42}}");
    QTest::newRow("relative-url") << QByteArray("{\"schemaVersion\":1,\"community\":{\"mcpUrl\":\"relative\",\"assetHttpUrl\":\"\",\"assetOwnerId\":\"\"}}");
}

void RuntimeConfigurationTests::invalidConfiguration()
{
    QFETCH(QByteArray, bytes);
    QTemporaryDir directory;
    const auto path = writeConfiguration(directory, bytes);
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration({}, path);
    QVERIFY(!configuration.error.isEmpty());
    QVERIFY(configuration.mcpUrl.isEmpty());
    QVERIFY(configuration.assetHttpUrl.isEmpty());
    QVERIFY(configuration.assetOwnerId.isEmpty());
}

void RuntimeConfigurationTests::missingFileDoesNotFallBack()
{
    QTemporaryDir directory;
    QProcessEnvironment environment;
    environment.insert("CAVO_RUNTIME_CONFIG", directory.filePath("missing.json"));
    const auto configuration = cavo::shell::loadCommunityRuntimeConfiguration(environment);
    QVERIFY(!configuration.error.isEmpty());
    QVERIFY(configuration.mcpUrl.isEmpty());
}

void RuntimeConfigurationTests::deviceAccessUsesExplicitEndpointsAndEmptyOverrides()
{
    QTemporaryDir directory;
    const auto path = writeConfiguration(directory, R"({"schemaVersion":1,"deviceAccess":{"userMcpUrl":"https://account.example/mcp","iotOrigin":"https://iot.example"}})");
    const auto configuration = cavo::shell::loadDeviceAccessConfiguration({}, path);
    QCOMPARE(configuration.userMcp, QUrl("https://account.example/mcp"));
    QCOMPARE(configuration.iotOrigin, QUrl("https://iot.example"));
    QProcessEnvironment environment;
    environment.insert("CAVO_RUNTIME_CONFIG", path);
    environment.insert("CAVO_USER_MCP_URL", "");
    environment.insert("CAVO_DEVICE_API_ORIGIN", "http://127.0.0.1:18080");
    const auto overridden = cavo::shell::loadDeviceAccessConfiguration(environment);
    QVERIFY(overridden.userMcp.isEmpty());
    QCOMPARE(overridden.iotOrigin, QUrl("http://127.0.0.1:18080"));
    environment.insert("CAVO_RUNTIME_CONFIG", directory.filePath("missing.json"));
    QVERIFY(cavo::shell::loadDeviceAccessConfiguration(environment, path).iotOrigin.isEmpty());
}

QTEST_GUILESS_MAIN(RuntimeConfigurationTests)
#include "runtime_configuration_tests.moc"
