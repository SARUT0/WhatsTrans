#include "widgets/ToggleSwitch.h"
#include <QPainter>
#include <QStyleOption>

ToggleSwitch::ToggleSwitch(QWidget* parent)
    : QAbstractButton(parent),
      m_anim(new QPropertyAnimation(this, "offset", this))
{
    setCheckable(true);
    setMinimumSize(40, 22);

    m_anim->setDuration(120);
    m_anim->setEasingCurve(QEasingCurve::InOutQuad);

    connect(this, &QAbstractButton::toggled, this, &ToggleSwitch::onToggledAnimation);
}

QSize ToggleSwitch::sizeHint() const {
    return QSize(50, 28);
}

bool ToggleSwitch::isChecked() const {
    return QAbstractButton::isChecked();
}

void ToggleSwitch::setChecked(bool checked) {
    QAbstractButton::setChecked(checked);
    onToggledAnimation();
}

void ToggleSwitch::setOffset(qreal o) {
    m_offset = o;
    update();
}

void ToggleSwitch::resizeEvent(QResizeEvent* event) {
    QAbstractButton::resizeEvent(event);
    m_offset = isChecked() ? width() - height() : 0;
}

void ToggleSwitch::onToggledAnimation() {
    m_anim->stop();
    qreal start = m_offset;
    qreal end   = isChecked() ? width() - height() : 0;
    m_anim->setStartValue(start);
    m_anim->setEndValue(end);
    m_anim->start();
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    QRectF bgRect(0, 0, width(), height());
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? m_bgOn : m_bgOff);
    p.drawRoundedRect(bgRect, height() / 2.0, height() / 2.0);

    qreal diameter = height() - 2 * m_margin;
    QRectF thumbRect(m_margin + m_offset, m_margin, diameter, diameter);
    p.setBrush(m_thumb);
    p.drawEllipse(thumbRect);
}