#include "widgets/AndroidDeviceWidget.h"
#include <QPainter>
#include <QPainterPath>

AndroidDeviceWidget::AndroidDeviceWidget(QWidget* parent)
    : QWidget(parent)
{
    // Match your existing image size roughly
    setMinimumSize(100, 180);
}

QSize AndroidDeviceWidget::sizeHint() const {
    return QSize(120, 200);
}

void AndroidDeviceWidget::setConnected(bool connected) {
    m_connected = connected;
    update();
}

void AndroidDeviceWidget::setGlow(bool glow) {
    m_glow = glow;
    update();
}

void AndroidDeviceWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();

    // 1) Optional glow halo
    if (m_connected && m_glow) {
        QRadialGradient grad(w/2.0, h/2.0, qMax(w, h));
        grad.setColorAt(0.0, m_glowColor);
        grad.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(grad);
        p.drawEllipse(0, 0, w, h);
    }

    // 2) Phone outline
    qreal corner = w * 0.06;
    QRectF phoneRect(w * 0.1, h * 0.05, w * 0.8, h * 0.9);
    p.setBrush(Qt::white);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(phoneRect, corner, corner);

    // 3) Screen fill
    QRectF screenRect = phoneRect.adjusted(w*0.05, h*0.07, -w*0.05, -h*0.1);
    QColor screenColor = m_connected
                         ? QColor(46, 204, 113)
                         : QColor(200, 200, 200);
    p.setBrush(screenColor);
    p.drawRoundedRect(screenRect, corner/2.0, corner/2.0);

    // 4) Android logo (simplified)
    if (m_connected) {
        p.save();
        p.setBrush(Qt::white);
        p.translate(screenRect.center());

        // Head
        qreal headW = screenRect.width() * 0.4;
        qreal headH = headW * 0.6;
        QRectF headRect(-headW/2, -headH/2 - 10, headW, headH);
        p.drawRoundedRect(headRect, headH/2, headH/2);

        // Antennae
        qreal antR = headH * 0.08;
        QPointF leftA (headRect.left() + headW*0.2,  headRect.top());
        QPointF rightA(headRect.left() + headW*0.8,  headRect.top());
        p.drawEllipse(leftA, antR, antR);
        p.drawEllipse(rightA, antR, antR);
        p.drawLine(leftA, leftA + QPointF(0, headH*0.4));
        p.drawLine(rightA, rightA + QPointF(0, headH*0.4));

        // Body
        QRectF bodyRect(-headW/2, headRect.bottom(), headW, headW * 0.8);
        p.drawRoundedRect(bodyRect, antR, antR);

        p.restore();
    }
}