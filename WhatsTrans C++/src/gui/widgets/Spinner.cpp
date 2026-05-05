#include "widgets/Spinner.h"
#include <QPainter>
#include <QtMath>

Spinner::Spinner(QWidget* parent)
    : QWidget(parent)
{
    // Fixed logical size; layouts can override if needed
    setFixedSize(24, 24);

    // 12 frames per revolution at 60 ms → smooth 720°/s
    m_timer.setInterval(60);
    connect(&m_timer, &QTimer::timeout, this, &Spinner::rotateFrame);
}

QSize Spinner::sizeHint() const {
    return QSize(24, 24);
}

void Spinner::setActive(bool active) {
    m_active = active;
    if (m_active)
        m_timer.start();
    else {
        m_timer.stop();
        m_angle = 0.0;
    }
    update();
}

void Spinner::rotateFrame() {
    m_angle += 30.0;
    if (m_angle >= 360.0) m_angle -= 360.0;
    update();
}

void Spinner::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();
    int side = qMin(w, h);

    // Thickness is ~1/6th of diameter
    qreal thickness = side / 6.0;
    qreal radius    = (side - thickness) / 2.0;

    // Move origin to center
    p.translate(w / 2.0, h / 2.0);
    if (m_active)
        p.rotate(m_angle);

    // Conical gradient tail
    QConicalGradient grad(0, 0, 0);
    grad.setColorAt(0.0, QColor(46, 204, 113, 220));  // bright
    grad.setColorAt(0.6, QColor(46, 204, 113, 80));   // faded
    grad.setColorAt(1.0, QColor(46, 204, 113, 0));    // transparent

    QPen pen(QBrush(grad), thickness, Qt::SolidLine, Qt::RoundCap);
    p.setPen(pen);

    // Draw a 270° arc
    p.drawArc(-radius, -radius, radius * 2, radius * 2, 0, 270 * 16);
}