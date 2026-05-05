#ifndef ANDROIDDEVICEWIDGET_H
#define ANDROIDDEVICEWIDGET_H

#include <QWidget>
#include <QColor>

class AndroidDeviceWidget : public QWidget {
    Q_OBJECT

public:
    explicit AndroidDeviceWidget(QWidget* parent = nullptr);
    QSize sizeHint() const override;

    // Toggle connected state (green vs gray screen + logo)
    void setConnected(bool connected);

    // Toggle halo glow
    void setGlow(bool glow);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool   m_connected = false;
    bool   m_glow      = false;
    QColor m_glowColor = QColor(46, 204, 113, 100);
};

#endif // ANDROIDDEVICEWIDGET_H