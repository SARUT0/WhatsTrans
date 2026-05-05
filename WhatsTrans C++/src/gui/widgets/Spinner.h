#ifndef SPINNER_H
#define SPINNER_H

#include <QWidget>
#include <QTimer>

class Spinner : public QWidget {
    Q_OBJECT

public:
    explicit Spinner(QWidget* parent = nullptr);
    QSize sizeHint() const override;

    // Activate or pause the rotation
    void setActive(bool active);

protected:
    void paintEvent(QPaintEvent* event) override;

private slots:
    void rotateFrame();

private:
    QTimer m_timer;
    qreal  m_angle    = 0.0;
    bool   m_active   = false;
};

#endif // SPINNER_H