#pragma once
#include "Preview.h"

#include <QBasicTimer>
#include <QRasterWindow>

#include <functional>
#include <memory>
#include <thread>

namespace forge {

// What the sliders have changed: 0 density, -1 facet, -1 budget and -1 solid mean the part's own.
struct Tuning { double density = 0, facet = -1; int budget = -1, solid = -1; std::map<QString, double> set; };

// The preview: the contact sheet on screen, re-made when a source file changes. Nothing is written until it is approved:
// P saves the sheet as a PNG, Enter exports the part.
class PreviewWindow : public QRasterWindow {
public:
    using Load = std::function<Built(const QString& id, const Tuning&)>;
    PreviewWindow(QStringList ids, Load load, std::function<Materials()> own, std::function<QStringList()> files, Materials palette, SheetOptions o, Tuning t,
                  std::function<QString(const Built&, const QImage&)> savePng, std::function<QString(const Built&)> exportPart);
    ~PreviewWindow() override { if (worker_.joinable()) worker_.join(); if (painter_.joinable()) painter_.join(); }

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void timerEvent(QTimerEvent*) override;

private:
    void reload();
    void loaded(std::shared_ptr<Built> b, const QString& error);
    void redraw(bool draft);                       // on its own thread; asked for faster than it can draw, it skips to the latest
    void drawn(const QImage& sheet);
    void act(int button);
    QRect button(int i) const;
    // Sliders: triangle density, triangle budget, smooth to faceted, solid (hidden triangles left out), then whatever params the part offers (`slider` in its definition)
    static constexpr int kOwn = 4;
    int sliderCount() const { return kOwn + int(built_.part.sliders.size()); }
    QRect track(int i) const;
    double sliderAt(int i) const;                  // 0..1
    void setSlider(int i, double at);
    QString sliderText(int i) const;
    QString settings() const;                      // the tuning as lines for the .forge file
    int barHeight() const;
    int held_ = -1;
    QStringList ids_; int at_ = 0;
    Load load_; std::function<Materials()> own_; std::function<QStringList()> files_;
    Materials palette_; SheetOptions o_;
    Tuning tuning_;
    std::function<QString(const Built&, const QImage&)> png_; std::function<QString(const Built&)> export_;
    Built built_; bool ok_ = false;
    bool busy_ = false, again_ = false;   // a build is running on its own thread; another was asked for meanwhile
    std::thread worker_, painter_;
    std::shared_ptr<const Built> shown_;  // what the painter draws: `built_` also holds the sliders, which move meanwhile
    enum class Want { None, Draft, Full } want_ = Want::None;
    bool drawing_ = false;
    QBasicTimer settle_;
    QImage sheet_;
    QString message_;
    std::map<QString, qint64> stamps_;
    QPointF last_; bool drag_ = false;
};

} // namespace forge
