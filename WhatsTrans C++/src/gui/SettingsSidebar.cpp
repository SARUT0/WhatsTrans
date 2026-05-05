#include "gui/SettingsSidebar.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QLabel>
#include <QToolButton>
#include <QFileDialog>
#include <QStyle>
#include <QVariant>

SettingsSidebar::SettingsSidebar(QWidget* parent)
    : QWidget(parent)
{
    setObjectName("SettingsSidebar");
    buildUi();
}

void SettingsSidebar::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16,16,16,16);
    root->setSpacing(12);

    // Header
    auto* hdr = new QLabel("Settings", this);
    QFont hf = hdr->font(); hf.setPointSize(16); hf.setBold(true);
    hdr->setFont(hf);
    root->addWidget(hdr);

    // Scroll area for content
    auto* scroll = new QScrollArea(this);
    scroll->setFrameStyle(QFrame::NoFrame);
    scroll->setWidgetResizable(true);

    auto* content = new QWidget(scroll);
    auto* v = new QVBoxLayout(content);
    v->setContentsMargins(0,0,0,0);
    v->setSpacing(14);

    // — Main Settings Toggles —
    swSkipVideos    = nullptr;
    swEmojiRender   = nullptr;
    swEnableHashing = nullptr;
    swVerboseLogs   = nullptr;

    v->addWidget(makeToggleRow("Skip videos",     false, swSkipVideos));
    v->addWidget(makeToggleRow("Emoji rendering", true,  swEmojiRender));
    v->addWidget(makeToggleRow("Enable hashing",  false, swEnableHashing));
    v->addWidget(makeToggleRow("Verbose logs",    true,  swVerboseLogs));

    // — Advanced Settings Header (collapsible) —
    btnAdvanced = new QToolButton(this);
    btnAdvanced->setText("Advanced Settings");
    btnAdvanced->setCheckable(true);
    btnAdvanced->setChecked(false);
    btnAdvanced->setArrowType(Qt::RightArrow);
    btnAdvanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(btnAdvanced, &QToolButton::toggled, this, &SettingsSidebar::onToggleAdvanced);
    v->addWidget(btnAdvanced);

    // — Advanced Settings Container —
    advancedContainer = new QWidget(content);
    auto* advLayout = new QVBoxLayout(advancedContainer);
    advLayout->setContentsMargins(8, 8, 8, 8);
    advLayout->setSpacing(10);

    // Informational note
    lblAdvancedNote = new QLabel(
        "Defaults live in the app folder—only change these if you know what you're doing.",
        advancedContainer);
    lblAdvancedNote->setWordWrap(true);
    lblAdvancedNote->setStyleSheet("color:#aaaaaa; font-size:12px;");
    advLayout->addWidget(lblAdvancedNote);

    // Advanced Toggles + Paths
    swMediaOverride   = nullptr;
    edAdbPath         = nullptr;
    edAndroidBackup   = nullptr;
    edIosTarget       = nullptr;
    edMediaRoot       = nullptr;
    mediaRootRow      = nullptr;

    advLayout->addWidget(makeToggleRow("Override media folder", false, swMediaOverride));
    connect(swMediaOverride, &ToggleSwitch::toggled, this, &SettingsSidebar::onMediaOverrideToggled);

    advLayout->addWidget(makePathRow("ADB executable",    edAdbPath));
    advLayout->addWidget(makePathRow("Android backup",    edAndroidBackup));
    advLayout->addWidget(makePathRow("iOS target folder", edIosTarget));

    mediaRootRow = makePathRow("Media folder override", edMediaRoot);
    mediaRootRow->setVisible(false);
    advLayout->addWidget(mediaRootRow);

    advancedContainer->setVisible(false);
    v->addWidget(advancedContainer);

    v->addStretch(1);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    // — Save / Cancel Buttons —
    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    btnSave   = new QPushButton("Save",   this);
    btnCancel = new QPushButton("Cancel", this);
    btnRow->addWidget(btnCancel);
    btnRow->addWidget(btnSave);
    root->addLayout(btnRow);

    connect(btnSave,   &QPushButton::clicked, this, &SettingsSidebar::onSaveClicked);
    connect(btnCancel, &QPushButton::clicked, this, &SettingsSidebar::onCancelClicked);
}

QWidget* SettingsSidebar::makeToggleRow(const QString& label, bool initial, ToggleSwitch*& toggle) {
    auto* row = new QWidget(this);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0,0,0,0);

    auto* lbl = new QLabel(label, row);
    lbl->setStyleSheet("color:#e0e0e0;");
    toggle = new ToggleSwitch(row);
    toggle->setChecked(initial);

    h->addWidget(lbl);
    h->addStretch(1);
    h->addWidget(toggle);
    return row;
}

QWidget* SettingsSidebar::makePathRow(const QString& label, QLineEdit*& edit) {
    auto* row = new QWidget(this);
    auto* h   = new QHBoxLayout(row);
    h->setContentsMargins(0,0,0,0);

    auto* lbl = new QLabel(label, row);
    lbl->setStyleSheet("color:#e0e0e0;");

    edit = new QLineEdit(row);
    edit->setPlaceholderText("Click icon to browse…");
    edit->setMinimumWidth(180);

    auto* bt = new QToolButton(row);
    bt->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    bt->setToolTip("Browse…");
    bt->setProperty("lineEditPtr", QVariant::fromValue((void*)edit));
    connect(bt, &QToolButton::clicked, this, &SettingsSidebar::onBrowsePath);

    h->addWidget(lbl);
    h->addWidget(edit, 1);
    h->addWidget(bt);
    return row;
}

void SettingsSidebar::onBrowsePath() {
    auto* bt = qobject_cast<QToolButton*>(sender());
    if (!bt) return;
    auto ptr = bt->property("lineEditPtr").value<void*>();
    auto* edit = reinterpret_cast<QLineEdit*>(ptr);
    if (!edit) return;

    QString path = QFileDialog::getExistingDirectory(this, "Select Path", edit->text());
    if (!path.isEmpty()) edit->setText(path);
}

void SettingsSidebar::onMediaOverrideToggled(bool on) {
    mediaRootRow->setVisible(on);
}

void SettingsSidebar::onToggleAdvanced(bool open) {
    advancedContainer->setVisible(open);
    btnAdvanced->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
}

void SettingsSidebar::loadSettings(const TransferSettings& s) {
    swSkipVideos->setChecked(s.skipVideosEnabled);
    swEmojiRender->setChecked(s.emojiRenderingEnabled);
    swEnableHashing->setChecked(s.enableHashing);
    swVerboseLogs->setChecked(s.verboseLogs);

    bool hasOverride = !s.mediaRootOverride.isEmpty();
    swMediaOverride->setChecked(hasOverride);
    mediaRootRow->setVisible(hasOverride);

    edAdbPath->setText(s.adbPath);
    edAndroidBackup->setText(s.androidBackupPath);
    edIosTarget->setText(s.iosBuildTarget);
    edMediaRoot->setText(s.mediaRootOverride);
}

TransferSettings SettingsSidebar::collectSettings() const {
    TransferSettings s;
    s.skipVideosEnabled      = swSkipVideos->isChecked();
    s.emojiRenderingEnabled  = swEmojiRender->isChecked();
    s.enableHashing          = swEnableHashing->isChecked();
    s.verboseLogs            = swVerboseLogs->isChecked();

    s.adbPath           = edAdbPath->text();
    s.androidBackupPath = edAndroidBackup->text();
    s.iosBuildTarget    = edIosTarget->text();
    s.mediaRootOverride = swMediaOverride->isChecked() ? edMediaRoot->text() : QString();
    return s;
}

void SettingsSidebar::onSaveClicked() {
    emit settingsSaved(collectSettings());
}

void SettingsSidebar::onCancelClicked() {
    hide();
}
