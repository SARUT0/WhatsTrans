#ifndef TOGGLESWITCH_H
#define TOGGLESWITCH_H

#include <QAbstractButton>
#include <QPropertyAnimation>
#include <QColor>

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal offset READ offset WRITE setOffset)

public:
    explicit ToggleSwitch(QWidget* parent = nullptr);
    QSize sizeHint() const override;

    bool isChecked() const;
    void setChecked(bool checked);

    qreal offset() const { return m_offset; }
    void setOffset(qreal o);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onToggledAnimation();

private:
    qreal m_offset = 0;
    QPropertyAnimation* m_anim = nullptr;

    QColor m_bgOn   = QColor("#4CAF50");
    QColor m_bgOff  = QColor("#757575");
    QColor m_thumb  = QColor("#ffffff");
    int    m_margin = 3;
};

#endif // TOGGLESWITCH_H