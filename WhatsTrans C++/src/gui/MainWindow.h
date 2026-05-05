// gui/MainWindow.h
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QVector>
#include <QPropertyAnimation>
#include <QSettings>
#include "ui_MainWindow.h"
#include "core/TransferOrchestrator.h"
#include "widgets/AndroidDeviceWidget.h"
#include "widgets/Spinner.h"
#include "widgets/ToggleSwitch.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* e) override;

private slots:
    // Transfer flow
    void onStartTransfer();
    void onTransferStarted();
    void onProgressUpdated(int phaseIndex, const QString& message);
    void onTransferFinished(bool ok);

    // ADB / device detection
    void pollAdb();
    void updateDeviceState(bool connected, const QString& modelName);

    // Theme toggle
    void onThemeChanged(bool darkMode);

private:
    // Helpers
    void applyTheme(bool darkMode);
    void switchToPage(QWidget* page);

    // UI wiring
    void initializePages();
    void setupConnections();

    Ui::MainWindow*          ui;
    TransferOrchestrator*    orchestrator;
    QTimer*                  adbPollTimer;
    QVector<QString>         phaseDescriptions;

    // Custom widgets
    AndroidDeviceWidget*     deviceWidget;
    BoundlessSpinner*        spinnerPhase1;
    BoundlessSpinner*        spinnerPhase2;
    BoundlessSpinner*        spinnerPhase3;
    BoundlessSpinner*        spinnerPhase4;
    ThemeToggleButton*       themeToggle;

    static constexpr int     ADB_POLL_INTERVAL_MS = 2000;
};

#endif // MAINWINDOW_H
