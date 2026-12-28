#include "app/Textures.h"

#include <numbers>
#include <QPainter>
#include <QRadialGradient>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

namespace tex {

QImage jupiter(int W, int H) {
    QImage img(W, H, QImage::Format_RGBA8888);
    QRandomGenerator rng(7);
    const float zone[3] = {236, 224, 200}, belt[3] = {146, 96, 64}, orange[3] = {206, 138, 84}, polar[3] = {118, 116, 112};
    for (int y = 0; y < H; ++y) {
        const double lat = (0.5 - double(y) / H) * std::numbers::pi;
        uchar* row = img.scanLine(y);
        for (int x = 0; x < W; ++x) {
            const double lon = double(x) / W * 2 * std::numbers::pi;
            const double l2 = lat + 0.010 * std::sin(lon * 6 + lat * 40) + 0.005 * std::sin(lon * 17 + lat * 95) +
                              0.0025 * std::sin(lon * 43 - lat * 160);
            double t = 0.5 + 0.5 * std::cos(l2 * 13.5 + 0.55 * std::sin(l2 * 3.3));
            t = t * t * (3 - 2 * t);
            const double o = (1 - t) * (0.5 + 0.5 * std::sin(l2 * 5.1 + 1.3)) * 0.65;
            const double p = std::clamp((std::fabs(lat) - 0.95) / 0.45, 0.0, 1.0);
            const double n = (rng.generateDouble() - 0.5) * 7;
            for (int k = 0; k < 3; ++k) {
                double v = belt[k] + (zone[k] - belt[k]) * t;
                v += (orange[k] - v) * o;
                v += (polar[k] - v) * p;
                row[x * 4 + k] = uchar(std::clamp(v + n, 0.0, 255.0));
            }
            row[x * 4 + 3] = 255;
        }
    }
    QPainter g(&img);
    g.setRenderHint(QPainter::Antialiasing);
    auto spot = [&](double x, double y, double rx, double ry, QColor c0, QColor c1) {
        g.save();
        g.translate(x, y);
        g.scale(1, ry / rx);
        QRadialGradient gr(0, 0, rx);
        gr.setColorAt(0, c0); gr.setColorAt(0.55, c0); gr.setColorAt(1, c1);
        g.setPen(Qt::NoPen); g.setBrush(gr);
        g.drawEllipse(QPointF(0, 0), rx, rx);
        g.restore();
    };
    const double s = W / 1024.0;
    spot(W * 0.62, H * (0.5 + 22.0 / 180), 40 * s, 21 * s, QColor(192, 92, 58, 235), QColor(220, 170, 130, 0));
    for (int i = 0; i < 6; ++i)
        spot(W * (0.1 + i * 0.15), H * (0.5 + 33.0 / 180), 9 * s, 5 * s, QColor(250, 245, 235, 210), QColor(250, 245, 235, 0));
    return img;
}

QImage io(int W, int H) {
    QImage img(W, H, QImage::Format_RGBA8888);
    img.fill(QColor(0xcd, 0xb4, 0x55));
    QRandomGenerator rng(42);
    const QColor pal[] = {QColor("#dcc35c"), QColor("#c7a245"), QColor("#e4d47e"), QColor("#b8893a"),
                          QColor("#d5c793"), QColor("#caa94e"), QColor("#a87a36")};
    QPainter g(&img);
    g.setRenderHint(QPainter::Antialiasing);
    g.setRenderHint(QPainter::SmoothPixmapTransform);
    auto noise = [&](int w, int h, double alpha) {
        QImage n(w, h, QImage::Format_RGBA8888);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) n.setPixelColor(x, y, pal[rng.bounded(7)]);
        g.setOpacity(alpha);
        g.drawImage(QRectF(0, 0, W, H), n.scaled(W, H, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        g.setOpacity(1);
    };
    noise(40, 20, 0.9); noise(160, 80, 0.4); noise(512, 256, 0.18);
    const double s = W / 2048.0;
    g.setBrush(Qt::NoBrush);
    for (int i = 0; i < 22; ++i) {   // plume deposit rings
        const double x = rng.generateDouble() * W, y = H * 0.15 + rng.generateDouble() * H * 0.7, r = (25 + rng.generateDouble() * 70) * s;
        g.setPen(QPen(QColor(150 + rng.bounded(40), 55 + rng.bounded(30), 35, int(255 * (0.25 + rng.generateDouble() * 0.3))),
                      (5 + rng.generateDouble() * 12) * s));
        g.drawEllipse(QPointF(x, y), r, r * 0.85);
    }
    g.setPen(Qt::NoPen);
    for (int i = 0; i < 70; ++i) {   // SO2 frost
        const double x = rng.generateDouble() * W, y = rng.generateDouble() * H, r = (10 + rng.generateDouble() * 50) * s;
        g.setBrush(QColor(235, 232, 215, int(255 * (0.08 + rng.generateDouble() * 0.18))));
        g.drawEllipse(QPointF(x, y), r * 1.4, r);
    }
    for (int i = 0; i < 110; ++i) {  // paterae / vents
        const double x = rng.generateDouble() * W, y = rng.generateDouble() * H;
        const double r = (1.5 + rng.generateDouble() * rng.generateDouble() * 12) * s;
        g.setBrush(rng.generateDouble() < 0.7 ? QColor(25, 18, 12, 230) : QColor(90, 40, 22, 217));
        g.drawEllipse(QPointF(x, y), r * 1.3, r);
    }
    auto polar = [&](double y0, double y1) {
        QLinearGradient gr(0, y0, 0, y1);
        gr.setColorAt(0, QColor(110, 70, 45, 190)); gr.setColorAt(1, QColor(110, 70, 45, 0));
        g.fillRect(QRectF(0, std::min(y0, y1), W, std::fabs(y1 - y0)), gr);
    };
    polar(0, H * 0.2); polar(H, H * 0.8);
    return img;
}

} // namespace tex
