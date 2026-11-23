#include <mako_core.h>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <cstring>

struct MakoEngine { QString taskdir; QJsonObject config; QString key; QJsonArray history; };
struct MakoRun { bool cancelled = false; };

namespace {
QMutex mutex;
QJsonObject record;
bool rejectInput = false;
bool finishRun = false;
QJsonObject terminalError;
QList<QJsonObject> events;
QList<QJsonObject> hostRequests;
bool rejectLoad = false;
QByteArray attemptedKey;

int32_t copyBytes(const QByteArray &bytes, uint8_t *out, size_t capacity, size_t *length,
                  int32_t tooSmall, int32_t ok)
{
    *length = bytes.size();
    if (!out || capacity < size_t(bytes.size())) return tooSmall;
    memcpy(out, bytes.constData(), bytes.size());
    return ok;
}

int32_t submit(MakoEngine *engine, const char *entry, const uint8_t *goal, size_t goalSize,
                const uint8_t *images, size_t imagesSize, MakoRun **out)
{
    QMutexLocker lock(&mutex);
    record[entry] = record.value(entry).toInt() + 1;
    record["goal"] = QString::fromUtf8(reinterpret_cast<const char *>(goal), goalSize);
    record["images"] = QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(images), imagesSize).toBase64());
    *out = nullptr;
    if (rejectInput) return MAKO_ERR_INVALID_ARG;
    auto requests = record.value("requests").toArray();
    requests.append(QJsonObject{{"config", engine->config}, {"key", engine->key},
        {"history", engine->history}, {"goal", record.value("goal")}});
    record["requests"] = requests;
    engine->history.append(record.value("goal"));
    finishRun = false;
    terminalError = {};
    events.clear();
    hostRequests.clear();
    rejectLoad = false;
    attemptedKey.clear();
    *out = new MakoRun;
    return MAKO_OK;
}
}

extern "C" {
Q_DECL_EXPORT void cavo_fixture_reset()
{
    QMutexLocker lock(&mutex);
    record = {};
    rejectInput = false;
    finishRun = false;
    terminalError = {};
    events.clear();
    hostRequests.clear();
}
Q_DECL_EXPORT void cavo_fixture_host_tool(const char *json)
{
    QMutexLocker lock(&mutex);
    hostRequests.append(QJsonDocument::fromJson(json).object());
}
Q_DECL_EXPORT void cavo_fixture_event(const char *json)
{
    QMutexLocker lock(&mutex);
    events.append(QJsonDocument::fromJson(json).object());
}
Q_DECL_EXPORT void cavo_fixture_reject(bool reject)
{
    QMutexLocker lock(&mutex);
    rejectInput = reject;
}
Q_DECL_EXPORT void cavo_fixture_reject_load(bool reject)
{
    QMutexLocker lock(&mutex);
    rejectLoad = reject;
}
Q_DECL_EXPORT void cavo_fixture_finish()
{
    QMutexLocker lock(&mutex);
    finishRun = true;
}
Q_DECL_EXPORT void cavo_fixture_error(const char *reason, const char *message, int status)
{
    QMutexLocker lock(&mutex);
    terminalError = {{"type", "error"}, {"reason", reason}, {"message", message},
        {"http_status", status}, {"retryable", false}};
}
Q_DECL_EXPORT void cavo_fixture_corrupt_event()
{
    QMutexLocker lock(&mutex);
    terminalError = {{"invalid_event", true}};
}
Q_DECL_EXPORT int32_t cavo_fixture_record(uint8_t *out, size_t capacity, size_t *length)
{
    QMutexLocker lock(&mutex);
    return copyBytes(QJsonDocument(record).toJson(QJsonDocument::Compact), out, capacity, length,
                     MAKO_ERR_BUFFER_TOO_SMALL, MAKO_OK);
}
Q_DECL_EXPORT int32_t mako_engine_create(const uint8_t *config, size_t size, MakoEngine **out)
{
    QMutexLocker lock(&mutex);
    record["engineCount"] = record.value("engineCount").toInt() + 1;
    record["config"] = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(config), size)).object();
    auto configs = record.value("configs").toArray();
    configs.append(record.value("config"));
    record["configs"] = configs;
    *out = new MakoEngine{record.value("config").toObject().value("taskdir").toString(),
                          record.value("config").toObject(), {}, {}};
    return MAKO_OK;
}
#ifndef CAVO_FIXTURE_NO_EXPLICIT
Q_DECL_EXPORT int32_t mako_engine_create_with_api_key(const uint8_t *config, size_t size,
    const uint8_t *key, size_t keySize, MakoEngine **out)
{
    const auto code = mako_engine_create(config, size, out);
    QMutexLocker lock(&mutex);
    attemptedKey = QByteArray(reinterpret_cast<const char *>(key), keySize);
    (*out)->key = QString::fromUtf8(attemptedKey);
    return code;
}
Q_DECL_EXPORT int32_t mako_export(MakoEngine *engine, uint64_t, uint8_t *out, size_t capacity, size_t *length)
{
    return copyBytes(QJsonDocument(QJsonObject{{"history", engine->history}}).toJson(),
        out, capacity, length, MAKO_ERR_BUFFER_TOO_SMALL, MAKO_OK);
}
Q_DECL_EXPORT int32_t mako_load_with_api_key(const uint8_t *config, size_t configSize,
    const uint8_t *envelope, size_t envelopeSize, const uint8_t *key, size_t keySize, MakoEngine **out)
{
    {
        QMutexLocker lock(&mutex);
        attemptedKey = QByteArray(reinterpret_cast<const char *>(key), keySize);
        if (rejectLoad) { *out = nullptr; return MAKO_ERR_INVALID_ARG; }
    }
    const auto code = mako_engine_create_with_api_key(config, configSize, key, keySize, out);
    (*out)->history = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(envelope), envelopeSize))
        .object().value("history").toArray();
    return code;
}
#endif
Q_DECL_EXPORT void mako_engine_destroy(MakoEngine *engine) { delete engine; }
Q_DECL_EXPORT void mako_run_destroy(MakoRun *run) { delete run; }
Q_DECL_EXPORT int32_t mako_submit(MakoEngine *engine, const uint8_t *goal, size_t size, MakoRun **out)
{ return submit(engine, "submitText", goal, size, nullptr, 0, out); }
Q_DECL_EXPORT int32_t mako_continue_task(MakoEngine *engine, const uint8_t *goal, size_t size, MakoRun **out)
{ return submit(engine, "continueText", goal, size, nullptr, 0, out); }
#ifndef CAVO_FIXTURE_NO_IMAGE
Q_DECL_EXPORT int32_t mako_submit_input(MakoEngine *engine, const uint8_t *goal, size_t goalSize,
                                        const uint8_t *images, size_t imagesSize, MakoRun **out)
{ return submit(engine, "submitImage", goal, goalSize, images, imagesSize, out); }
Q_DECL_EXPORT int32_t mako_continue_task_input(MakoEngine *engine, const uint8_t *goal, size_t goalSize,
                                               const uint8_t *images, size_t imagesSize, MakoRun **out)
{ return submit(engine, "continueImage", goal, goalSize, images, imagesSize, out); }
Q_DECL_EXPORT int32_t mako_submit_input_with_options(MakoEngine *engine, const uint8_t *goal, size_t goalSize,
    const uint8_t *images, size_t imagesSize, const uint8_t *options, size_t optionsSize, MakoRun **out)
{
    const auto code = submit(engine, "submitOptions", goal, goalSize, images, imagesSize, out);
    QMutexLocker lock(&mutex);
    record["options"] = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(options), optionsSize)).object();
    return code;
}
Q_DECL_EXPORT int32_t mako_continue_task_input_with_options(MakoEngine *engine, const uint8_t *goal, size_t goalSize,
    const uint8_t *images, size_t imagesSize, const uint8_t *options, size_t optionsSize, MakoRun **out)
{
    const auto code = submit(engine, "continueOptions", goal, goalSize, images, imagesSize, out);
    QMutexLocker lock(&mutex);
    record["options"] = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(options), optionsSize)).object();
    return code;
}
#endif
Q_DECL_EXPORT int32_t mako_register_host_tools(MakoEngine *, const uint8_t *, size_t) { return MAKO_OK; }
Q_DECL_EXPORT int32_t mako_poll_host_tool(MakoEngine *, uint8_t *out, size_t capacity, size_t *length)
{
    QMutexLocker lock(&mutex);
    if (hostRequests.isEmpty()) return MAKO_POLL_EMPTY;
    const auto code = copyBytes(QJsonDocument(hostRequests.first()).toJson(QJsonDocument::Compact),
        out, capacity, length, MAKO_POLL_BUFFER_TOO_SMALL, MAKO_POLL_OK);
    if (code == MAKO_POLL_OK) hostRequests.removeFirst();
    return code;
}
Q_DECL_EXPORT int32_t mako_complete_host_tool(MakoEngine *engine, const uint8_t *id, size_t idSize,
                                               const uint8_t *result, size_t resultSize)
{
    QMutexLocker lock(&mutex);
    auto completions = record.value("completions").toArray();
    completions.append(QJsonObject{{"taskdir", engine->taskdir},
        {"id", QString::fromUtf8(reinterpret_cast<const char *>(id), idSize)},
        {"result", QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(result), resultSize)).object()}});
    record["completions"] = completions;
    return MAKO_OK;
}
Q_DECL_EXPORT int32_t mako_cancel(MakoRun *run)
{
    QMutexLocker lock(&mutex);
    run->cancelled = true;
    record["cancelCount"] = record.value("cancelCount").toInt() + 1;
    return MAKO_OK;
}
Q_DECL_EXPORT int32_t mako_poll_event(MakoRun *run, uint8_t *out, size_t capacity, size_t *length)
{
    QMutexLocker lock(&mutex);
    if (!events.isEmpty()) {
        const auto code = copyBytes(QJsonDocument(QJsonObject{{"run_id", "a1111111-1111-4111-8111-111111111111"},
            {"event", events.first()}}).toJson(QJsonDocument::Compact),
            out, capacity, length, MAKO_POLL_BUFFER_TOO_SMALL, MAKO_POLL_OK);
        if (code == MAKO_POLL_OK) events.removeFirst();
        return code;
    }
    if (!terminalError.isEmpty())
        return copyBytes(QJsonDocument(QJsonObject{{"event", terminalError}}).toJson(QJsonDocument::Compact),
                         out, capacity, length, MAKO_POLL_BUFFER_TOO_SMALL, MAKO_POLL_OK);
    if (run->cancelled)
        return copyBytes("{\"event\":{\"type\":\"error\",\"reason\":\"cancelled\",\"message\":\"run cancelled\"}}",
                         out, capacity, length, MAKO_POLL_BUFFER_TOO_SMALL, MAKO_POLL_OK);
    if (!finishRun && !run->cancelled) return MAKO_POLL_EMPTY;
    return copyBytes("{\"event\":{\"type\":\"done\",\"answer\":\"fixture answer\"}}", out, capacity, length,
                     MAKO_POLL_BUFFER_TOO_SMALL, MAKO_POLL_OK);
}
Q_DECL_EXPORT int32_t mako_last_error(uint8_t *out, size_t capacity, size_t *length)
{ return copyBytes("fixture rejected input " + attemptedKey, out, capacity, length, MAKO_ERR_BUFFER_TOO_SMALL, MAKO_OK); }
}
