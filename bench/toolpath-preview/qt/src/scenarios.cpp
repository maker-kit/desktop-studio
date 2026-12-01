#include "scenarios.h"
#include "segment_renderer.h"
#include "slicer_process.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QMouseEvent>
#include <QThread>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>
#include <cstdio>

namespace {
constexpr uint64_t kChunk = 65536; constexpr int kWindow = 40, kFrames = 300, kRounds = 3; constexpr double kBudgetFraction = 0.3;

void mark(const char *name) { std::printf("BENCH_MARK %s\n", name); std::fflush(stdout); }
void sleepMs(int ms) { QThread::msleep(ms); QCoreApplication::processEvents(); }

double percentile(std::vector<double> v, double p) { if (v.empty()) return NAN; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, size_t(v.size() * p))]; }
QJsonValue num(double v) { return std::isnan(v) ? QJsonValue() : QJsonValue(v); }
QJsonObject summarize(const std::vector<double> &v) {
    auto over = [&](double t) { return int(std::count_if(v.begin(), v.end(), [t](double x) { return x > t; })); };
    return {{"n", int(v.size())}, {"p50", num(percentile(v, .5))}, {"p95", num(percentile(v, .95))}, {"p99", num(percentile(v, .99))},
            {"max", v.empty() ? QJsonValue() : QJsonValue(*std::max_element(v.begin(), v.end()))}, {"over16", over(16.7)}, {"over33", over(33.3)}, {"over50", over(50)}};
}
int triangle(int i, int step, int lo, int n) { const int span = n - 1 - lo, period = 2 * span, p = int((int64_t(i) * step) % period); return lo + (p <= span ? p : period - p); }

struct Applied { double ensureMs, totalMs; bool swapped; };
Applied applyLayer(SegmentRenderer &r, int layer, int window) {
    const int layerMin = window ? std::max(0, layer - window + 1) : 0; const double start = nowMs(); const uint64_t before = r.residency->stats.swapIns;
    if (window) r.residency->ensure(r.chunksFor(layerMin, layer));
    const double ensureMs = nowMs() - start; const bool swapped = r.residency->stats.swapIns > before; r.setRange(layerMin, layer); r.frame();
    return {ensureMs, nowMs() - start, swapped};
}

QJsonObject loadOnce(SegmentRenderer &r, const Options &o, const QString &name, double budgetFraction, int window, bool unmapAfter) {
    const SliceResult s = runSlicer(o.producer, "toolpath", o.assets + "/" + o.asset + ".xtsrc", o.previews + "/" + name);
    if (!s.ok) return {{"error", s.error}};
    QString error; const uint64_t upBefore = r.uploads.bytes, callsBefore = r.uploads.calls;
    if (!r.open(o.previews + "/" + name, kChunk, budgetFraction, &error)) return {{"error", error}};
    const double opened = nowMs();
    std::vector<int> wanted; if (window) wanted = r.chunksFor(0, window - 1); else for (const Chunk &c : r.chunks) wanted.push_back(c.index);
    r.residency->ensure(wanted); r.flushUploads(); const double loaded = nowMs();
    r.setRange(0, window ? window - 1 : int(r.preview.layerCount) - 1); r.frame(); const double first = nowMs();
    if (unmapAfter) r.preview.unmap(); // 全常驻：上传完即放掉映射（与 Electron 上传后释放 JS 数组对应）
    return {{"slicer", s.summary}, {"load", QJsonObject{{"t0ToFirstFrameMs", first - s.t0Ms}, {"openMs", opened - s.t0Ms}, {"uploadMs", loaded - opened}, {"firstFrameMs", first - loaded},
            {"pipelineCreationMs", r.pipelineCreationMs()}, {"segments", double(r.preview.total)}, {"chunks", int(r.chunks.size())}, {"residentSegments", double(r.residency->residentSegments)},
            {"uploadBytes", double(r.uploads.bytes - upBefore)}, {"uploadCalls", double(r.uploads.calls - callsBefore)}, {"drawCalls", r.drawCalls}, {"gpuBufferBytes", double(r.gpuBytes)}}}};
}

struct InputProbe : QWindow {
    std::function<void(const QMouseEvent &)> handler;
    void mouseMoveEvent(QMouseEvent *e) override { handler(*e); }
};
QJsonArray probeInput(SegmentRenderer &r, int window, int count) {
    InputProbe win; QJsonArray latency; double arrived = 0, done = 0; int layerSeen = 0; double ensure = 0; const int n = int(r.preview.layerCount);
    win.handler = [&](const QMouseEvent &e) {
        arrived = nowMs(); const int layer = std::min(n - 1, int(std::floor(e.position().x() / 1600.0 * n)));
        const Applied a = applyLayer(r, window ? std::max(layer, window - 1) : layer, window); layerSeen = layer; ensure = a.ensureMs; done = nowMs();
    };
    for (int i = 0; i < count; ++i) {
        const double x = 20 + (i * 397) % 1560; QMouseEvent ev(QEvent::MouseMove, QPointF(x, 500), QPointF(x, 500), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        const double sent = nowMs(); QCoreApplication::sendEvent(&win, &ev);
        latency.append(QJsonObject{{"sendToArrived", arrived - sent}, {"latencyMs", done - sent}, {"layer", layerSeen}, {"ensureMs", ensure}}); sleepMs(30);
    }
    return latency;
}
QJsonObject deviceInfo(SegmentRenderer &r) { return {{"backend", r.backend()}, {"device", r.device()}, {"canvas", QJsonArray{SegmentRenderer::kWidth, SegmentRenderer::kHeight}}, {"msaa", 4}}; }
}

QJsonObject runScenario(const Options &o) {
    SegmentRenderer r; QString error; if (!r.init(&error)) return {{"error", error}};
    const QJsonObject init = deviceInfo(r);
    if (o.scenario == "smoke") { QJsonObject l = loadOnce(r, o, "smoke.xtpv", 0, 0, false); l["init"] = init; l["coverage"] = r.coverage(); return l; }
    if (o.scenario == "load") {
        QJsonArray loads; mark("idle"); sleepMs(2500);
        for (int i = 0; i < o.loads; ++i) {
            loads.append(loadOnce(r, o, "load.xtpv", 0, 0, true));
            if (i == 0) { mark("plateau"); sleepMs(4000); }
            r.close();
        }
        return {{"init", init}, {"loads", loads}};
    }
    // interact
    mark("idle"); sleepMs(2500);
    const bool budget = o.tier == "budget"; const int window = budget ? kWindow : 0;
    QJsonObject loaded = loadOnce(r, o, o.tier + ".xtpv", budget ? kBudgetFraction : 0, window, !budget);
    if (loaded.contains("error")) return loaded;
    if (o.step && o.step != 1 && o.step != 10 && o.step != 100) return {{"error", "step must be 1, 10 or 100"}};
    QJsonObject speeds; const int n = int(r.preview.layerCount);
    for (int step : {1, 10, 100}) {
        if (o.step && o.step != step) continue;
        mark(("speed" + std::to_string(step)).c_str()); QJsonArray rounds;
        auto run = [&](int frames) {
            std::vector<double> total, swapIn, submit; const SwapStats before = r.residency->stats; const uint64_t up = r.uploads.bytes;
            int lateFrames = 0, missedDeadlines = 0;
            const double begin = nowMs();
            for (int i = 0; i < frames; ++i) {
                if (budget && o.paceMs > 0) {
                    const double wait = begin + i * o.paceMs - nowMs();
                    if (wait > 1) std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(wait));
                    else if (i && wait < -1) ++lateFrames;
                }
                if (budget) { const Applied a = applyLayer(r, triangle(i, step, window - 1, n), window); total.push_back(a.totalMs); if (a.swapped) swapIn.push_back(a.ensureMs); }
                else { r.setRange(0, triangle(i, step, 0, n)); const FrameTime f = r.frame(); total.push_back(f.doneMs); submit.push_back(f.submitMs); }
                if (budget && o.paceMs > 0 && nowMs() > begin + (i + 1) * o.paceMs) ++missedDeadlines;
            }
            QJsonObject out;
            if (budget) out = {{"frame", summarize(total)}, {"swapIn", summarize(swapIn)}, {"swapIns", double(r.residency->stats.swapIns - before.swapIns)},
                {"swapInSegments", double(r.residency->stats.swapInSegments - before.swapInSegments)}, {"evictions", double(r.residency->stats.evictions - before.evictions)},
                {"uploadBytes", double(r.uploads.bytes - up)}, {"lateFrames", lateFrames}, {"missedDeadlines", missedDeadlines}, {"residentSegments", double(r.residency->residentSegments)}};
            else out = {{"done", summarize(total)}, {"submit", summarize(submit)}, {"uploadBytes", double(r.uploads.bytes - up)}, {"drawCalls", r.drawCalls}};
            return out;
        };
        run(30); for (int k = 0; k < kRounds; ++k) rounds.append(run(kFrames)); speeds[QString::number(step)] = rounds;
    }
    mark("input"); const QJsonArray latency = probeInput(r, window, 60);
    QJsonValue rotate;
    if (!budget) { std::vector<double> t; for (int i = 0; i < kFrames; ++i) { r.setYaw(-0.8f + i * 0.0209f); t.push_back(r.frame().doneMs); } rotate = QJsonObject{{"done", summarize(t)}}; }
    const double coverage = r.coverage();
    mark("plateau"); sleepMs(4000);
    return {{"init", init}, {"tier", o.tier}, {"pace", o.paceMs}, {"window", window}, {"chunk", double(kChunk)}, {"budgetFraction", budget ? kBudgetFraction : 0}, {"load", loaded["load"]}, {"speeds", speeds}, {"latency", latency}, {"rotate", rotate}, {"coverage", coverage},
            {"memory", QJsonObject{{"uploadBytes", double(r.uploads.bytes)}, {"gpuBufferBytes", double(r.gpuBytes)}}}};
}
