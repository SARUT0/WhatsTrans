#ifndef SETTINGSSIDEBAR_H
#define SETTINGSSIDEBAR_H

#include <QWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include "core/TransferOrchestrator.h"   // for TransferSettings
#include "widgets/ToggleSwitch.h"

class SettingsSidebar : public QWidget {
    Q_OBJECT

public:
    explicit SettingsSidebar(QWidget* parent = nullptr);

    void loadSettings(const TransferSettings& s);
    TransferSettings collectSettings() const;

signals:
    void settingsSaved(const TransferSettings&);

private slots:
    void onBrowsePath();
    void onSaveClicked();
    void onCancelClicked();
    void onMediaOverrideToggled(bool on);
    void onToggleAdvanced(bool open);

private:
    void buildUi();
    QWidget* makeToggleRow(const QString& label, bool initial, ToggleSwitch*& toggle);
    QWidget* makePathRow(const QString& label, QLineEdit*& edit);

    // Main toggles
    ToggleSwitch* swSkipVideos;
    ToggleSwitch* swEmojiRender;
    ToggleSwitch* swEnableHashing;
    ToggleSwitch* swVerboseLogs;

    // Advanced-collapse control
    QToolButton*           btnAdvanced;
    QWidget*               advancedContainer;
    QLabel*                lblAdvancedNote;

    // Advanced toggles + paths
    ToggleSwitch*          swMediaOverride;
    QLineEdit*             edAdbPath;
    QLineEdit*             edAndroidBackup;
    QLineEdit*             edIosTarget;
    QLineEdit*             edMediaRoot;
    QWidget*               mediaRootRow;

    // Action buttons
    QPushButton*           btnSave;
    QPushButton*           btnCancel;
};

#endif // SETTINGSSIDEBAR_H