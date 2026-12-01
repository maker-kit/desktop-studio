#include "segment_renderer.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <cstdio>

namespace {
constexpr int kLayerCount = 400, kWindow = 40;
constexpr uint64_t kSegments = 5055182;

bool openPreview(SegmentRenderer &renderer, const QString &asset, QString *error, QWindow *surface = nullptr) {
    if (!renderer.init(error, surface) || !renderer.open(asset, 65536, 0.3, error)) return false;
    if (renderer.preview.total == kSegments && renderer.preview.layerCount == kLayerCount) return true;
    *error = QStringLiteral("需要 506 万段、400 层的主样本");
    return false;
}

bool drawLayer(SegmentRenderer &renderer, int sliderValue) {
    const int high = sliderValue - 1, low = std::max(0, sliderValue - kWindow);
    renderer.residency->ensure(renderer.chunksFor(low, high));
    renderer.setRange(low, high);
    return renderer.frame().rendered && renderer.drawCalls > 0;
}

void ready(const SegmentRenderer &renderer, int layer, bool visible) {
    std::printf("PREVIEW_READY Qt %s segments=%llu layers=%d layer=%d draws=%d visible=%d\n",
        qPrintable(renderer.backend()), static_cast<unsigned long long>(renderer.preview.total),
        kLayerCount, layer, renderer.drawCalls, int(visible));
    std::fflush(stdout);
}

class MetalView final : public QWindow {
public:
    MetalView(const QString &asset, QLabel &status, QSlider &slider)
        : asset_(asset), status_(status), slider_(slider) {
        setSurfaceType(QSurface::MetalSurface);
    }

    void selectLayer(int layer) {
        layer_ = layer;
        requestUpdate();
    }

protected:
    void exposeEvent(QExposeEvent *) override {
        if (isExposed()) requestUpdate();
    }

    bool event(QEvent *event) override {
        if (event->type() != QEvent::UpdateRequest) return QWindow::event(event);
        if (isExposed() && !failed_) draw();
        return true;
    }

private:
    void draw() {
        if (!renderer_) {
            renderer_ = std::make_unique<SegmentRenderer>();
            QString error;
            if (!openPreview(*renderer_, asset_, &error, this)) {
                std::fprintf(stderr, "PREVIEW_FAILED %s\n", qPrintable(error));
                status_.setText(error);
                failed_ = true;
                return;
            }
        }
        if (!drawLayer(*renderer_, layer_)) return;
        status_.setText(QStringLiteral("第 %1 / %2 层 · Qt Metal").arg(layer_).arg(kLayerCount));
        if (!slider_.isEnabled()) {
            ready(*renderer_, layer_, isExposed());
            slider_.setEnabled(true);
        }
    }

    QString asset_;
    QLabel &status_;
    QSlider &slider_;
    std::unique_ptr<SegmentRenderer> renderer_;
    int layer_ = kWindow;
    bool failed_ = false;
};

int smokePreview(const QString &asset) {
    SegmentRenderer renderer;
    QString error;
    if (!openPreview(renderer, asset, &error) || !drawLayer(renderer, kWindow)) {
        std::fprintf(stderr, "PREVIEW_FAILED initial frame %s\n", qPrintable(error));
        return 1;
    }
    QSlider slider;
    slider.setRange(kWindow, kLayerCount);
    int layer = kWindow;
    QObject::connect(&slider, &QSlider::valueChanged, &slider, [&](int value) { layer = value; });
    for (int value : {80, 240, 140}) slider.setValue(value);
    if (layer != 140 || !drawLayer(renderer, layer)) {
        std::fprintf(stderr, "PREVIEW_FAILED slider input or target render\n");
        return 1;
    }
    ready(renderer, layer, false);
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    const bool smoke = argc == 3 && QByteArray(argv[2]) == "--smoke";
    if (argc != 2 && !smoke) return 2;
    if (smoke) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    const QString asset = app.arguments().at(1);
    if (smoke) return smokePreview(asset);

    QWidget window;
    window.setWindowTitle(QStringLiteral("刀路滑块体验 · Qt Metal"));
    window.resize(1120, 760);
    auto *layout = new QVBoxLayout(&window);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *controls = new QWidget(&window);
    controls->setStyleSheet("QWidget { background: #252a34; color: #f1f3f8; }");
    auto *row = new QHBoxLayout(controls);
    row->setContentsMargins(24, 12, 24, 12);
    row->setSpacing(16);
    auto *caption = new QLabel(QStringLiteral("切片层"), controls);
    auto *slider = new QSlider(Qt::Horizontal, controls);
    slider->setRange(kWindow, kLayerCount);
    slider->setEnabled(false);
    auto *status = new QLabel(QStringLiteral("正在加载 506 万段刀路"), controls);
    status->setMinimumWidth(170);
    row->addWidget(caption);
    row->addWidget(slider, 1);
    row->addWidget(status);
    auto *view = new MetalView(asset, *status, *slider);
    layout->addWidget(QWidget::createWindowContainer(view, &window), 1);
    layout->addWidget(controls);
    QObject::connect(slider, &QSlider::valueChanged, view, &MetalView::selectLayer);
    window.show();
    return app.exec();
}
