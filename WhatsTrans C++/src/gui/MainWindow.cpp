// gui/MainWindow.cpp
#include "MainWindow.h"
#include <QProcess>
#include <QDateTime>
#include <QMessageBox>
#include <QScrollBar>
#include <QPropertyAnimation>
#include <QGraphicsOpacityEffect>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      ui(new Ui::MainWindow),
      orchestrator(new TransferOrchestrator(this)),
      adbPollTimer(new QTimer(this)),
      deviceWidget(nullptr),
      spinnerPhase1(nullptr),
      spinnerPhase2(nullptr),
      spinnerPhase3(nullptr),
      spinnerPhase4(nullptr),
      themeToggle(nullptr)
{
    ui->setupUi(this);
    setWindowTitle("Boundless Transfer");
    resize(1100, 780);

    // Phase titles for Transfer Sidebar
    phaseDescriptions = {
        "Detecting devices…",
        "Extracting backup…",
        "Converting data…",
        "Transferring messages…"
    };

    initializePages();
    setupConnections();

    // Load saved theme (default dark)
    QSettings settings;
    bool darkMode = settings.value("darkMode", true).toBool();
    applyTheme(darkMode);
    themeToggle->setDarkMode(darkMode);

    // Initial device state
    updateDeviceState(false, QString{});

    // Show cinematic splash then overview
    switchToPage(ui->loadingPage);
    QTimer::singleShot(3000, this, [this]() {
        switchToPage(ui->overviewContainer);
    });

    // Start ADB polling
    adbPollTimer->start(ADB_POLL_INTERVAL_MS);
}

MainWindow::~MainWindow() {
    delete ui;
}

// Replace pixmap-based UI with custom widgets, wire them in
void MainWindow::initializePages() {
    // 1) Device widget
    auto* deviceLayout = qobject_cast<QVBoxLayout*>(ui->devicePanel->layout());
    deviceWidget = new AndroidDeviceWidget(this);
    int imgIndex = deviceLayout->indexOf(ui->deviceImageLabel);
    deviceLayout->insertWidget(imgIndex, deviceWidget);
    ui->deviceImageLabel->hide();

    // 2) Spinners
    auto* sidebarLayout = qobject_cast<QVBoxLayout*>(ui->transferSidebarFrame->layout>());

    // Phase 1
    spinnerPhase1 = new BoundlessSpinner(this);
    int s1idx = sidebarLayout->indexOf(ui->spinnerPhase1);
    sidebarLayout->insertWidget(s1idx, spinnerPhase1);
    ui->spinnerPhase1->hide();

    // Phase 2
    spinnerPhase2 = new BoundlessSpinner(this);
    int s2idx = sidebarLayout->indexOf(ui->spinnerPhase2);
    sidebarLayout->insertWidget(s2idx, spinnerPhase2);
    ui->spinnerPhase2->hide();

    // Phase 3
    spinnerPhase3 = new BoundlessSpinner(this);
    int s3idx = sidebarLayout->indexOf(ui->spinnerPhase3);
    sidebarLayout->insertWidget(s3idx, spinnerPhase3);
    ui->spinnerPhase3->hide();

    // Phase 4
    spinnerPhase4 = new BoundlessSpinner(this);
    int s4idx = sidebarLayout->indexOf(ui->spinnerPhase4);
    sidebarLayout->insertWidget(s4idx, spinnerPhase4);
    ui->spinnerPhase4->hide();

    // 3) Theme toggle in main sidebar
    auto* mainSidebarLayout = qobject_cast<QVBoxLayout*>(ui->sidebarFrame->layout());
    themeToggle = new ThemeToggleButton(this);
    // Insert just above bottom spacer
    int bottomSpacerIdx = mainSidebarLayout->count() - 1;
    mainSidebarLayout->insertWidget(bottomSpacerIdx, themeToggle);
}

void MainWindow::setupConnections() {
    // Sidebar nav
    connect(ui->btnTransfer, &QPushButton::clicked, this, [=](){ switchToPage(ui->overviewContainer); });
    connect(ui->btnHistory,  &QPushButton::clicked, this, [=](){ switchToPage(ui->mediaPreviewPage); });
    connect(ui->btnSettings, &QPushButton::clicked, this, [=](){ switchToPage(ui->settingsPage); });

    // Launch & sidebar transfer start
    connect(ui->btnLaunchTransfer, &QPushButton::clicked, this, &MainWindow::onStartTransfer);
    connect(ui->btnTransferSidebar, &QPushButton::clicked, this, &MainWindow::onStartTransfer);

    // Orchestrator hooks
    connect(orchestrator, &TransferOrchestrator::started,       this, &MainWindow::onTransferStarted);
    connect(orchestrator, &TransferOrchestrator::progressUpdated,
            this, &MainWindow::onProgressUpdated);
    connect(orchestrator, &TransferOrchestrator::finished,
            this, &MainWindow::onTransferFinished);

    // ADB polling
    connect(adbPollTimer, &QTimer::timeout, this, &MainWindow::pollAdb);

    // Theme toggle
    connect(themeToggle, &ThemeToggleButton::themeChanged,
            this, &MainWindow::onThemeChanged);
}

// Central page switch with fade
void MainWindow::switchToPage(QWidget* next) {
    QWidget* curr = ui->stackedWidget->currentWidget();
    if (curr == next) {
        ui->stackedWidget->setCurrentWidget(next);
        return;
    }

    // Fade out current
    auto* fadeOut = new QPropertyAnimation(curr, "windowOpacity", this);
    fadeOut->setDuration(300);
    fadeOut->setStartValue(1.0);
    fadeOut->setEndValue(0.0);

    connect(fadeOut, &QPropertyAnimation::finished, this, [=]() {
        ui->stackedWidget->setCurrentWidget(next);

        // Fade in next
        auto* fadeIn = new QPropertyAnimation(next, "windowOpacity", this);
        fadeIn->setDuration(300);
        fadeIn->setStartValue(0.0);
        fadeIn->setEndValue(1.0);
        fadeIn->start(QAbstractAnimation::DeleteWhenStopped);
    });

    fadeOut->start(QAbstractAnimation::DeleteWhenStopped);
}

// ---------------- Transfer Slots ----------------

void MainWindow::onStartTransfer() {
    if (ui->transferSidebarFrame->isVisible()) {
        QMessageBox::information(this, "Transfer", "A transfer is already in progress.");
        return;
    }

    // Show the transfer UI
    ui->sidebarFrame->hide();
    ui->transferSidebarFrame->show();
    ui->statusPanelFrame->show();
    switchToPage(ui->overviewContainer);

    orchestrator->startFullTransfer();
}

void MainWindow::onTransferStarted() {
    ui->logOutput->clear();
    ui->logOutput->append("— Transfer started —");
}

void MainWindow::onProgressUpdated(int phaseIndex, const QString& message) {
    // Update status text
    if (phaseIndex >= 0 && phaseIndex < phaseDescriptions.size())
        ui->statusTitleLabel->setText(phaseDescriptions[phaseIndex]);
    ui->statusMessageLabel->setText(message);

    // Append to log
    const QString ts = QDateTime::currentDateTime().toString("HH:mm:ss");
    ui->logOutput->append(QString("[%1] %2").arg(ts, message));
    ui->logOutput->verticalScrollBar()->setValue(ui->logOutput->verticalScrollBar()->maximum());

    // Highlight spinner & label
    auto activate = [phaseIndex](BoundlessSpinner* spinner, QLabel* lbl, int idx){
        spinner->setActive(idx == phaseIndex);
        lbl->setStyleSheet(idx == phaseIndex
                           ? "color:#2ECC71; font-weight:bold;"
                           : "color:#888888;");
    };
    activate(spinnerPhase1, ui->labelPhase1, 0);
    activate(spinnerPhase2, ui->labelPhase2, 1);
    activate(spinnerPhase3, ui->labelPhase3, 2);
    activate(spinnerPhase4, ui->labelPhase4, 3);
}

void MainWindow::onTransferFinished(bool ok) {
    ui->logOutput->append(ok ? "✅ Transfer finished." : "❌ Transfer failed.");

    // Restore main UI
    ui->transferSidebarFrame->hide();
    ui->statusPanelFrame->hide();
    ui->sidebarFrame->show();

    // Navigate to restore preview or back to launch
    switchToPage(ok ? ui->iosPreviewView : ui->launchPage);
}

// ---------------- ADB Polling ----------------

void MainWindow::pollAdb() {
    QProcess proc;
#ifdef Q_OS_WIN
    proc.setProgram("adb.exe");
#else
    proc.setProgram("adb");
#endif
    proc.setArguments({ "devices", "-l" });
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start();
    if (!proc.waitForFinished(1500)) {
        updateDeviceState(false, {});
        return;
    }

    QString output = proc.readAllStandardOutput();
    QString model;
    for (auto line : output.split('\n', Qt::SkipEmptyParts)) {
        line = line.trimmed();
        if (!line.endsWith("device")) continue;
        int idx = line.indexOf("model:");
        if (idx >= 0) {
            model = line.mid(idx + 6).split(' ').first().replace('_',' ');
            break;
        }
    }
    updateDeviceState(!model.isEmpty(), model);
}

void MainWindow::updateDeviceState(bool connected, const QString& modelName) {
    ui->deviceStatusLabel->setText(connected ? "Connected" : "No Phone Is Connected");
    ui->deviceNameLabel->setText(connected ? modelName : QString{});
    deviceWidget->setConnected(connected);

    // Glow
    deviceWidget->setGlow(connected);
    ui->logOutput->append(connected
                         ? QString("ADB: Device connected [%1].").arg(modelName)
                         : QString("ADB: No device connected."));
}

// ---------------- Theme Toggle ----------------

void MainWindow::onThemeChanged(bool darkMode) {
    applyTheme(darkMode);

    // Persist
    QSettings settings;
    settings.setValue("darkMode", darkMode);
}

void MainWindow::applyTheme(bool darkMode) {
    // Simple palette swap or stylesheet
    if (darkMode) {
        qApp->setStyleSheet(R"(
            /* dark mode overrides */
            QMainWindow { background: #121212; }
            QTextEdit { background: #1e1e1e; color: #e0e0e0; }
            QLabel, QPushButton { color: #e0e0e0; }
        )");
    } else {
        qApp->setStyleSheet("");  // reset to default/light
    }
}

// ---------------- Close Guard ----------------

void MainWindow::closeEvent(QCloseEvent* e) {
    if (ui->transferSidebarFrame->isVisible()) {
        auto ret = QMessageBox::question(this, "Transfer in progress",
                                         "A transfer is running. Quit anyway?");
        if (ret != QMessageBox::Yes) {
            e->ignore();
            return;
        }
    }
    e->accept();
}