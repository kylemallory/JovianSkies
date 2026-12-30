#include "Window.h"

#include <QClipboard>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace forge {

static const char* kButtons[] = {"Export PNG  [P]", "Export part  [Enter]", "Wireframe  [W]", "Copy settings  [C]", "Next part  [Tab]", "Close  [Esc]"};
static constexpr int kBar = 48, kRow = 26;
static constexpr double kMinBudget = 100, kMaxBudget = 100000;   // the slider is logarithmic: a small part and a whole engine both need it

PreviewWindow::PreviewWindow(QStringList ids, Load load, std::function<Materials()> own, std::function<QStringList()> files, Materials palette, SheetOptions o, Tuning t,
                             std::function<QString(const Built&, const QImage&)> png, std::function<QString(const Built&)> ex)
    : ids_(std::move(ids)), load_(std::move(load)), own_(std::move(own)), files_(std::move(files)), palette_(std::move(palette)), o_(std::move(o)), tuning_(std::move(t)), png_(std::move(png)), export_(std::move(ex)) {
    setTitle("Part forge");
    resize(960, 1090);
    reload();
    startTimer(500);   // watch the source files
}

QRect PreviewWindow::button(int i) const { const int n = int(std::size(kButtons)), w = (width() - 12) / n; return {6 + i * w, height() - kBar + 8, w - 6, kBar - 16}; }

int PreviewWindow::barHeight() const { return kBar + 24 + kRow * ((sliderCount() + 1) / 2) + 6; }
QRect PreviewWindow::track(int i) const {   // two columns; the label sits left of the track, the value right of it
    const int col = width() / 2, x = 10 + (i % 2) * col;
    return {x + 110, height() - barHeight() + 6 + (i / 2) * kRow, col - 240, kRow - 6};
}
double PreviewWindow::sliderAt(int i) const {
    if (i == 0) return std::clamp(std::log2(built_.part.density) / 4 + 0.5, 0.0, 1.0);   // a quarter to four times
    if (i == 1) return built_.part.budget <= 0 ? 1 : std::clamp(std::log(built_.part.budget / kMinBudget) / std::log(kMaxBudget / kMinBudget), 0.0, 0.98);
    if (i == 2) return built_.part.facet;
    if (i == 3) return built_.part.solid;
    const auto& s = built_.part.sliders[size_t(i - kOwn)];
    return std::clamp((s.value - s.min) / (s.max - s.min), 0.0, 1.0);
}
void PreviewWindow::setSlider(int i, double at) {
    at = std::clamp(at, 0.0, 1.0);
    if (i == 0) built_.part.density = tuning_.density = std::round(std::exp2((at - 0.5) * 4) * 20) / 20;
    else if (i == 1) {   // two figures are enough. The far end: no limit
        const double n = kMinBudget * std::pow(kMaxBudget / kMinBudget, at), unit = std::pow(10, std::floor(std::log10(n)) - 1);
        built_.part.budget = tuning_.budget = at > 0.985 ? 0 : int(std::lround(std::round(n / unit) * unit));
    }
    else if (i == 3) { built_.part.solid = at > 0.5; tuning_.solid = built_.part.solid; }
    else if (i == 2) built_.part.facet = tuning_.facet = std::round(at * 20) / 20;
    else {
        auto& s = built_.part.sliders[size_t(i - kOwn)];
        double v = s.min + at * (s.max - s.min);
        if (s.step > 0) v = s.min + std::round((v - s.min) / s.step) * s.step;
        s.value = tuning_.set[s.param] = std::clamp(v, s.min, s.max);
    }
    update();
}
QString PreviewWindow::sliderText(int i) const {
    if (i == 0) return QString("%1 x").arg(built_.part.density, 0, 'g', 3);
    if (i == 1) return built_.part.budget <= 0 ? QString("no limit") : built_.triangles > built_.part.budget && !busy_ ? QString("%1, is %2").arg(built_.part.budget).arg(built_.triangles) : QString("%1 tris").arg(built_.part.budget);
    if (i == 2) return built_.part.facet <= 0 ? QString("smooth") : built_.part.facet >= 1 ? QString("faceted") : QString::number(built_.part.facet, 'g', 2);
    if (i == 3) return !built_.part.solid ? QString("off") : busy_ ? QString("on") : QString("%1 hidden").arg(built_.hidden);
    return QString::number(built_.part.sliders[size_t(i - kOwn)].value, 'g', 4);
}
QString PreviewWindow::settings() const {
    QStringList l;
    if (tuning_.density > 0) l.push_back(QString("density %1").arg(tuning_.density));
    if (tuning_.facet >= 0) l.push_back(QString("facet %1").arg(tuning_.facet));
    if (tuning_.budget >= 0) l.push_back(QString("triangles %1").arg(tuning_.budget));
    if (tuning_.solid >= 0) l.push_back(QString("solid %1").arg(tuning_.solid));
    for (const auto& [k, v] : tuning_.set) l.push_back(QString("param %1=%2").arg(k).arg(v));
    return l.join("\n");
}

// Building takes seconds, so it runs off the window's thread: the last good model stays usable meanwhile
void PreviewWindow::reload() {
    if (busy_) { again_ = true; return; }
    busy_ = true; again_ = false;
    message_ = "Building " + ids_[at_] + "...";
    update();
    for (const QString& f : files_()) stamps_[f] = QFileInfo(f).lastModified().toMSecsSinceEpoch();
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this, id = ids_[at_], t = tuning_] {
        auto b = std::make_shared<Built>();
        QString error;
        try { *b = load_(id, t); } catch (const std::exception& e) { error = QString::fromUtf8(e.what()); }
        QMetaObject::invokeMethod(this, [this, b, error] { loaded(b, error); }, Qt::QueuedConnection);
    });
}
void PreviewWindow::loaded(std::shared_ptr<Built> b, const QString& error) {
    busy_ = false;
    ok_ = error.isEmpty();
    message_ = error;
    if (ok_) { built_ = *b; shown_ = b; message_ = built_.part.warnings.join("; "); }   // on an error, keep showing the last good one
    for (const QString& f : files_()) if (!stamps_.count(f)) stamps_[f] = QFileInfo(f).lastModified().toMSecsSinceEpoch();
    redraw(false);
    update();
    if (again_) reload();
}
void PreviewWindow::redraw(bool draft) {
    if (!shown_) return;
    if (drawing_) { want_ = draft && want_ != Want::Full ? Want::Draft : Want::Full; return; }
    drawing_ = true; want_ = Want::None;
    SheetOptions o = o_;
    if (draft) o.draftOver = sheet_;
    if (painter_.joinable()) painter_.join();
    painter_ = std::thread([this, b = shown_, pal = palette_, own = own_(), o] {
        const QImage s = contactSheet(*b, pal, own, o);
        QMetaObject::invokeMethod(this, [this, s] { drawn(s); }, Qt::QueuedConnection);
    });
}
void PreviewWindow::drawn(const QImage& s) {
    drawing_ = false;
    sheet_ = s;
    update();
    if (want_ != Want::None) redraw(want_ == Want::Draft);
}
void PreviewWindow::act(int b) {
    try {
        if ((b == 0 || b == 1) && busy_) message_ = "Still building: try again in a moment";
        else if (b == 0 && ok_) message_ = png_(built_, contactSheet(*shown_, palette_, own_(), o_));   // drawn afresh: the one on screen may be a draft
        else if (b == 1 && ok_) message_ = export_(built_);
        else if (b == 2) { o_.wire = !o_.wire; redraw(false); }
        else if (b == 3) {
            const QString t = settings();
            if (!t.isEmpty()) QGuiApplication::clipboard()->setText(t + "\n");
            message_ = t.isEmpty() ? QString("Nothing has been changed from the definition") : "Copied, to paste into the part: " + QString(t).replace("\n", "; ");
        }
        else if (b == 4) { tuning_ = {}; at_ = (at_ + 1) % int(ids_.size()); reload(); }
        else if (b == 5) { close(); return; }
        else message_ = "Fix the error first: nothing was written";
    } catch (const std::exception& e) { message_ = QString::fromUtf8(e.what()); }
    update();
}
void PreviewWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(QRect(0, 0, width(), height()), QColor(12, 13, 15));
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    if (!sheet_.isNull()) {
        const QSize s = sheet_.size().scaled(width(), height() - barHeight() - 4, Qt::KeepAspectRatio);
        p.drawImage(QRect(QPoint((width() - s.width()) / 2, 0), s), sheet_);
    }
    p.setPen(ok_ ? QColor(170, 200, 210) : QColor(255, 130, 110));
    p.drawText(QRect(10, height() - kBar - 22, width() - 20, 24), Qt::AlignVCenter, message_.isEmpty() ? QString("Drag to turn the three-quarter view, wheel to zoom. Reloads when the file is saved.") : message_);
    if (built_.triangles) for (int i = 0; i < sliderCount(); ++i) {
        const QRect t = track(i);
        const int y = t.center().y(), x = t.x() + int(sliderAt(i) * t.width());
        p.setPen(QColor(190, 196, 204));
        p.drawText(QRect(t.x() - 110, t.y(), 102, t.height()), Qt::AlignVCenter | Qt::AlignLeft, i == 0 ? QString("Density") : i == 1 ? QString("Budget") : i == 2 ? QString("Facets") : i == 3 ? QString("Solid") : built_.part.sliders[size_t(i - kOwn)].param);
        if (i == 1 && !busy_ && built_.part.budget > 0 && built_.triangles > built_.part.budget) p.setPen(QColor(255, 150, 110));   // can't be met
        p.drawText(QRect(t.right() + 12, t.y(), 110, t.height()), Qt::AlignVCenter | Qt::AlignLeft, sliderText(i));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(50, 55, 62)); p.drawRoundedRect(QRect(t.x(), y - 2, t.width(), 4), 2, 2);
        p.setBrush(QColor(80, 150, 170)); p.drawRoundedRect(QRect(t.x(), y - 2, x - t.x(), 4), 2, 2);
        p.setBrush(QColor(200, 225, 232)); p.drawEllipse(QPoint(x, y), 7, 7);
    }
    for (int i = 0; i < int(std::size(kButtons)); ++i) {
        p.setPen(QColor(70, 76, 84)); p.setBrush(i < 2 ? QColor(36, 66, 76) : QColor(30, 33, 38));
        p.drawRoundedRect(button(i), 5, 5);
        p.setPen(QColor(225, 229, 234));
        p.drawText(button(i), Qt::AlignCenter, kButtons[i]);
    }
}
void PreviewWindow::keyPressEvent(QKeyEvent* e) {
    switch (e->key()) {
    case Qt::Key_P: act(0); break;
    case Qt::Key_Return: case Qt::Key_Enter: act(1); break;
    case Qt::Key_W: act(2); break;
    case Qt::Key_C: act(3); break;
    case Qt::Key_Tab: act(4); break;
    case Qt::Key_Escape: act(5); break;
    default: break;
    }
}
void PreviewWindow::mousePressEvent(QMouseEvent* e) {
    for (int i = 0; i < int(std::size(kButtons)); ++i) if (button(i).contains(e->position().toPoint())) { act(i); return; }
    if (built_.triangles && !busy_) for (int i = 0; i < sliderCount(); ++i) if (track(i).adjusted(-10, 0, 10, 0).contains(e->position().toPoint())) {
        held_ = i;
        setSlider(i, (e->position().x() - track(i).x()) / track(i).width());
        return;
    }
    drag_ = true; last_ = e->position();
}
void PreviewWindow::mouseMoveEvent(QMouseEvent* e) {
    if (held_ >= 0) { setSlider(held_, (e->position().x() - track(held_).x()) / track(held_).width()); return; }
    if (!drag_) return;
    const QPointF d = e->position() - last_; last_ = e->position();
    o_.yaw -= d.x() * 0.4; o_.pitch = std::clamp(o_.pitch + d.y() * 0.4, -89.0, 89.0);
    redraw(true);
}
void PreviewWindow::mouseReleaseEvent(QMouseEvent*) {
    if (held_ >= 0) { held_ = -1; reload(); return; }
    if (drag_) { drag_ = false; redraw(false); }
}
void PreviewWindow::wheelEvent(QWheelEvent* e) {
    o_.zoom = std::clamp(o_.zoom * std::pow(1.0015, e->angleDelta().y()), 0.3, 12.0);
    redraw(true);
    settle_.start(250, this);   // the full drawing once the wheel stops
}
void PreviewWindow::timerEvent(QTimerEvent* e) {
    if (e->timerId() == settle_.timerId()) { settle_.stop(); redraw(false); return; }
    if (busy_ || held_ >= 0) return;
    for (const auto& [f, t] : stamps_) if (QFileInfo::exists(f) && QFileInfo(f).lastModified().toMSecsSinceEpoch() != t) { reload(); return; }
}

} // namespace forge
