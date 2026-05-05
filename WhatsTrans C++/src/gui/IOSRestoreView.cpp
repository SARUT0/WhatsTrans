#include "gui/IOSRestoreView.h"

#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOption>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollBar>
#include <QDialog>
#include <QProgressBar>
#include <QTextEdit>
#include <QSpacerItem>
#include <QGridLayout>
#include <QMouseEvent>
#include <QToolButton>
#include <QListView>
#include <QApplication>
#include <algorithm>

// -------------------------- Internal helper widgets --------------------------

// ChatListItemWidget: custom widget for a chat row with avatar, name/snippet/time, and a clickable fidelity badge.
class ChatListItemWidget : public QWidget {
    Q_OBJECT
public:
    explicit ChatListItemWidget(int index,
                                const QPixmap& avatar,
                                const QString& nameHtml,
                                const QString& tooltip,
                                const QColor& badgeColor,
                                int percent,
                                QWidget* parent = nullptr)
        : QWidget(parent), m_index(index)
    {
        setObjectName("ChatListItemWidget");
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(8, 6, 8, 6);
        h->setSpacing(10);

        auto* avatarLbl = new QLabel(this);
        avatarLbl->setPixmap(avatar);
        avatarLbl->setFixedSize(44, 44);

        auto* textLbl = new QLabel(nameHtml, this);
        textLbl->setTextFormat(Qt::RichText);
        textLbl->setWordWrap(false);
        textLbl->setTextInteractionFlags(Qt::NoTextInteraction);
        textLbl->setToolTip(tooltip);
        textLbl->setMinimumWidth(140);
        textLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        QString badgeText = percent >= 0 ? QString("%1%").arg(percent) : QString("—");
        m_badgeBtn = new QPushButton(QString(" %1 ").arg(badgeText), this);
        m_badgeBtn->setCursor(Qt::PointingHandCursor);
        m_badgeBtn->setStyleSheet(QString(
            "QPushButton { color:#000; background:%1; border:none; border-radius:10px; padding:4px 8px; font-weight:600; }"
            "QPushButton:hover { filter: brightness(1.05); }").arg(badgeColor.name()));
        m_badgeBtn->setToolTip(tooltip);

        connect(m_badgeBtn, &QPushButton::clicked, this, [this]() {
            emit badgeClicked(m_index);
        });

        h->addWidget(avatarLbl, 0, Qt::AlignVCenter);
        h->addWidget(textLbl, 1, Qt::AlignVCenter);
        h->addWidget(m_badgeBtn, 0, Qt::AlignVCenter);
        setLayout(h);
    }

signals:
    void badgeClicked(int index);

private:
    int m_index = -1;
    QPushButton* m_badgeBtn = nullptr;
};

// FidelityDialog: reusable pop-up dialog for overall/per-chat fidelity details.
class FidelityDialog : public QDialog {
    Q_OBJECT
public:
    enum Mode { Overall, PerChat };

    FidelityDialog(Mode mode,
                   const QString& title,
                   int score,
                   const QColor& badgeColor,
                   const QString& summaryNote,
                   const std::vector<SectionScore>& sections, // used in Overall mode
                   QWidget* parent = nullptr)
        : QDialog(parent)
        , m_mode(mode)
    {
        setWindowTitle(title);
        setModal(true);
        setMinimumSize(420, 320);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(14, 14, 14, 14);
        root->setSpacing(10);

        // Title + big score
        auto* head = new QWidget(this);
        auto* hh = new QHBoxLayout(head);
        hh->setContentsMargins(0, 0, 0, 0);
        hh->setSpacing(10);

        auto* titleLbl = new QLabel(title, head);
        QFont tf = titleLbl->font();
        tf.setPointSize(12);
        tf.setBold(true);
        titleLbl->setFont(tf);

        auto* scoreLbl = new QLabel(QString("%1%").arg(std::max(0, std::min(100, score))), head);
        QFont sf = scoreLbl->font();
        sf.setPointSize(20);
        sf.setBold(true);
        scoreLbl->setFont(sf);
        scoreLbl->setStyleSheet(QString("color: %1;").arg(badgeColor.name()));

        hh->addWidget(titleLbl);
        hh->addStretch(1);
        hh->addWidget(scoreLbl);

        root->addWidget(head);

        // Progress bar
        auto* bar = new QProgressBar(this);
        bar->setRange(0, 100);
        bar->setValue(std::max(0, std::min(100, score)));
        bar->setTextVisible(true);
        root->addWidget(bar);

        // Summary note
        auto* noteLbl = new QLabel(summaryNote, this);
        noteLbl->setWordWrap(true);
        noteLbl->setStyleSheet("color:#9aa0a6;");
        root->addWidget(noteLbl);

        if (m_mode == Overall) {
            // Section breakdown grid
            auto* grid = new QGridLayout();
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setHorizontalSpacing(12);
            grid->setVerticalSpacing(8);

            int row = 0, col = 0;
            const int cols = 2;
            for (const auto& s : sections) {
                const int sc = std::max(0, std::min(100, s.score));
                const QString n = QString::fromStdString(s.name);
                const QString nt = QString::fromStdString(s.note);
                const QColor c = QColor(QString::fromStdString(s.badgeColor).startsWith("#")
                                        ? QString::fromStdString(s.badgeColor)
                                        : QColor(Qt::gray).name());

                QWidget* cell = new QWidget(this);
                QVBoxLayout* cv = new QVBoxLayout(cell);
                cv->setContentsMargins(8, 8, 8, 8);
                cv->setSpacing(4);

                auto* nLbl = new QLabel(n, cell);
                QFont nf = nLbl->font();
                nf.setBold(true);
                nLbl->setFont(nf);

                auto* scLbl = new QLabel(QString("%1%").arg(sc), cell);
                scLbl->setStyleSheet(QString("color:%1; font-weight:700;").arg(c.name()));

                auto* ntLbl = new QLabel(nt, cell);
                ntLbl->setStyleSheet("color:#a0a0a0;");
                ntLbl->setWordWrap(true);

                cv->addWidget(nLbl);
                cv->addWidget(scLbl);
                cv->addWidget(ntLbl);

                cell->setStyleSheet("QWidget{ background:#17181a; border:1px solid #242528; border-radius:8px; }");

                grid->addWidget(cell, row, col);
                if (++col >= cols) { col = 0; ++row; }
            }

            auto* wrap = new QWidget(this);
            wrap->setLayout(grid);
            root->addWidget(wrap);
        }

        // Close button
        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch(1);
        auto* closeBtn = new QPushButton("Close", this);
        connect(closeBtn, &QPushButton::clicked, this, &FidelityDialog::accept);
        btnRow->addWidget(closeBtn);
        root->addLayout(btnRow);
    }

private:
    Mode m_mode;
};

// ------------------------------ IOSRestoreView -------------------------------

IOSRestoreView::IOSRestoreView(QWidget* parent)
    : QWidget(parent)
{
    buildUi();
    clear();
}

IOSRestoreView::~IOSRestoreView() = default;

void IOSRestoreView::loadFromPreviewer(const RestorePreviewer& rp, bool emojiEnabled) {
    m_emojiEnabled = emojiEnabled;

    // Copy previewer data
    m_overallScore = rp.getFidelityScore();
    m_sections     = rp.getSectionScores();
    m_fidelity     = rp.getChatScores();

    // Synthesize minimal threads if not provided or mismatched
    if (m_threads.size() != m_fidelity.size()) {
        m_threads.clear();
        m_threads.reserve(m_fidelity.size());
        for (const auto& cf : m_fidelity) {
            ChatThread t;
            t.contactName = cf.contactName;
            m_threads.push_back(std::move(t));
        }
    }

    setOverallScore(m_overallScore);
    setSectionBadges(m_sections);
    setChats(m_threads, m_fidelity);

    // Auto-select first chat if available
    if (m_chatList->count() > 0) {
        m_chatList->setCurrentRow(0);
    }

    // Update the always-visible overall badge button in the header
    updateOverallBadgeButton();
}

void IOSRestoreView::clear() {
    m_overallScore = 100;
    m_sections.clear();
    m_fidelity.clear();

    if (m_chatList) m_chatList->clear();
    if (m_feed) {
        QLayoutItem* child;
        while ((child = m_feed->takeAt(0)) != nullptr) {
            if (child->widget()) child->widget()->deleteLater();
            delete child;
        }
        m_feed->addStretch();
    }

    if (m_convTitle) m_convTitle->setText("Chats");
    if (m_convSub)   m_convSub->setText("Run a transfer to preview your iOS WhatsApp layout.");
    if (m_sectionBar) m_sectionBar->setVisible(false);

    setOverallScore(100);
    updateOverallBadgeButton();
}

void IOSRestoreView::onChatSelected(QListWidgetItem* current, QListWidgetItem* previous) {
    Q_UNUSED(previous);
    if (!current) return;
    const int index = current->data(Qt::UserRole).toInt();
    renderConversation(index);
}

void IOSRestoreView::onExportReport() {
    emit exportReportRequested();
}

void IOSRestoreView::onOverallBadgeClicked() {
    showOverallFidelityPopup();
}

void IOSRestoreView::buildUi() {
    m_root = new QVBoxLayout(this);
    m_root->setContentsMargins(10, 10, 10, 10);
    m_root->setSpacing(8);

    // Banner: title + reassurance + export + overall fidelity badge
    m_headerBar = new QWidget(this);
    QHBoxLayout* bh = new QHBoxLayout(m_headerBar);
    bh->setContentsMargins(0, 0, 0, 0);
    bh->setSpacing(8);

    QLabel* title = new QLabel("Restore Confidence");
    QFont tf = title->font();
    tf.setPointSize(14);
    tf.setBold(true);
    title->setFont(tf);

    m_convSub = new QLabel("Run a transfer to preview your iOS WhatsApp layout.");
    m_convSub->setStyleSheet("color: #9aa0a6;");

    m_exportBtn = new QPushButton("Export Report");
    connect(m_exportBtn, &QPushButton::clicked, this, &IOSRestoreView::onExportReport);

    // Overall fidelity badge button
    m_overallBadgeBtn = new QPushButton(" Fidelity Score ");
    m_overallBadgeBtn->setCursor(Qt::PointingHandCursor);
    m_overallBadgeBtn->setStyleSheet(
        "QPushButton { color:#000; background:#9e9e9e; border:none; border-radius:10px; padding:6px 10px; font-weight:700; }"
        "QPushButton:hover { filter: brightness(1.05); }"
    );
    connect(m_overallBadgeBtn, &QPushButton::clicked, this, &IOSRestoreView::onOverallBadgeClicked);

    bh->addWidget(title);
    bh->addStretch(1);
    bh->addWidget(m_convSub);
    bh->addStretch(1);
    bh->addWidget(m_exportBtn, 0, Qt::AlignRight);
    bh->addWidget(m_overallBadgeBtn, 0, Qt::AlignRight);

    m_root->addWidget(m_headerBar);

    // Splitter: left (chat list) | right (conversation)
    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->setChildrenCollapsible(false);
    m_split->addWidget(buildLeftPane());
    m_split->addWidget(buildRightPane());
    m_split->setStretchFactor(0, 0);
    m_split->setStretchFactor(1, 1);
    m_split->setSizes({300, 700});

    m_root->addWidget(m_split, 1);
}

QWidget* IOSRestoreView::buildLeftPane() {
    QWidget* left = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(left);
    v->setContentsMargins(0, 0, 6, 0);
    v->setSpacing(8);

    // Overall score pill (left pane card)
    QWidget* overall = new QWidget(left);
    QHBoxLayout* oh = new QHBoxLayout(overall);
    oh->setContentsMargins(6, 6, 6, 6);
    oh->setSpacing(6);

    QLabel* lab = new QLabel("Overall");
    lab->setStyleSheet("color:#b0b0b0;");
    QLabel* score = new QLabel("--%");
    score->setObjectName("overallScoreLabel");
    QFont sf = score->font();
    sf.setPointSize(18);
    sf.setBold(true);
    score->setFont(sf);

    overall->setStyleSheet("QWidget { background:#17181a; border:1px solid #242528; border-radius:8px; }");
    oh->addWidget(lab);
    oh->addStretch(1);
    oh->addWidget(score);
    v->addWidget(overall);

    // Section badges (hidden until data arrives)
    m_sectionBar = new QWidget(left);
    m_sectionBar->setVisible(false);
    QHBoxLayout* sb = new QHBoxLayout(m_sectionBar);
    sb->setContentsMargins(0, 0, 0, 0);
    sb->setSpacing(6);
    v->addWidget(m_sectionBar);

    // Chat list
    m_chatList = new QListWidget(left);
    m_chatList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_chatList->setViewMode(QListView::ListMode);
    m_chatList->setUniformItemSizes(false);
    m_chatList->setStyleSheet(
        "QListWidget{ background:#0f0f10; border:1px solid #242528; }"
        "QListWidget::item { padding:0px; margin:0px; }"
    );
    connect(m_chatList, &QListWidget::currentItemChanged, this, &IOSRestoreView::onChatSelected);

    v->addWidget(m_chatList, 1);
    return left;
}

QWidget* IOSRestoreView::buildRightPane() {
    QWidget* right = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(right);
    v->setContentsMargins(6, 0, 0, 0);
    v->setSpacing(6);

    // Conversation header
    QWidget* hdr = new QWidget(right);
    QHBoxLayout* hh = new QHBoxLayout(hdr);
    hh->setContentsMargins(10, 6, 10, 6);
    hh->setSpacing(8);

    m_convTitle = new QLabel("Chats");
    QFont hf = m_convTitle->font();
    hf.setPointSize(14);
    hf.setBold(true);
    m_convTitle->setFont(hf);

    hh->addWidget(m_convTitle);
    hh->addStretch(1);

    v->addWidget(hdr);

    // Conversation scroll area
    m_scroll = new QScrollArea(right);
    m_scroll->setFrameStyle(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);

    m_scrollContent = new QWidget(m_scroll);
    m_feed = new QVBoxLayout(m_scrollContent);
    m_feed->setContentsMargins(12, 12, 12, 12);
    m_feed->setSpacing(8);
    m_feed->addStretch();

    m_scroll->setWidget(m_scrollContent);
    v->addWidget(m_scroll, 1);

    return right;
}

void IOSRestoreView::setOverallScore(int score) {
    m_overallScore = std::max(0, std::min(100, score));
    // Update left-pane label
    QList<QLabel*> labels = this->findChildren<QLabel*>("overallScoreLabel");
    if (!labels.isEmpty()) {
        auto* lbl = labels.first();
        QColor c;
        if (m_overallScore >= 97) c = QColor("#69f0ae");
        else if (m_overallScore >= 92) c = QColor("#d4e157");
        else if (m_overallScore >= 88) c = QColor("#ffca28");
        else if (m_overallScore >= 84) c = QColor("#ffa726");
        else if (m_overallScore >= 75) c = QColor("#ff8a80");
        else c = QColor("#ff5252");
        lbl->setText(QString::number(m_overallScore) + "%");
        lbl->setStyleSheet(QString("color:%1;").arg(c.name()));
    }
    // Subtitle reassurance
    if (m_convSub) {
        if (m_overallScore >= 95) m_convSub->setText("Looks great. You’re ready to restore.");
        else if (m_overallScore >= 85) m_convSub->setText("Minor gaps detected. Review sections.");
        else m_convSub->setText("Significant gaps detected. Review details before proceeding.");
    }
}

void IOSRestoreView::setSectionBadges(const std::vector<SectionScore>& sections) {
    m_sectionBar->setVisible(true);
    // Clear previous
    auto* layout = qobject_cast<QHBoxLayout*>(m_sectionBar->layout());
    if (!layout) {
        layout = new QHBoxLayout(m_sectionBar);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
    }
    QLayoutItem* it;
    while ((it = layout->takeAt(0)) != nullptr) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }

    for (const auto& s : sections) {
        const int sc = std::max(0, std::min(100, s.score));
        QString text = QString("%1 %2%").arg(QString::fromStdString(s.name)).arg(sc);
        layout->addWidget(badgePill(text, colorForBadge(s.badgeColor)));
    }
    layout->addStretch(1);
}

void IOSRestoreView::setChats(const std::vector<ChatThread>& threads,
                              const std::vector<ChatFidelity>& fidelity) {
    // Copy/merge (ensure sizes align)
    m_threads  = threads;
    m_fidelity = fidelity;

    // Build ordering by last message timestamp (desc)
    struct Row { int index; QDateTime lastTs; };
    std::vector<Row> order;
    order.reserve((int)m_threads.size());
    for (int i = 0; i < (int)m_threads.size(); ++i) {
        QDateTime ts = m_threads[i].messages.empty()
            ? QDateTime()
            : parseTimestamp(m_threads[i].messages.back().timestamp);
        order.push_back({ i, ts });
    }
    std::sort(order.begin(), order.end(), [](const Row& a, const Row& b){
        return a.lastTs > b.lastTs;
    });

    m_chatList->clear();

    // Build rows with custom widgets for clickable per-chat badges
    for (const auto& r : order) {
        const int idx = r.index;
        const auto& t = m_threads[idx];

        // Left avatar
        QString initials = t.contactName.empty()
            ? "?"
            : QString::fromStdString(t.contactName).left(2).toUpper();
        QPixmap avatar = circleAvatar(initials, QColor("#a5d6a7"));

        // Item text: Name (bold) + snippet + time (HTML)
        QString name    = QString::fromStdString(t.contactName);
        QString snippet = lastMessageSnippet(t);
        QString time    = lastMessageTime(t);

        QString html = QString(
            "<div style='color:#e0e0e0;'>"
            "<b>%1</b><span style='float:right;color:#a0a0a0;'>%2</span><br>"
            "<span style='color:#b0b0b0;'>%3</span>"
            "</div>").arg(name.toHtmlEscaped(), time.toHtmlEscaped(), snippet.toHtmlEscaped());

        // Fidelity for this chat
        int chatPercent = -1;
        QColor badgeColor("#9e9e9e");
        QString tip;
        if (idx < (int)m_fidelity.size()) {
            chatPercent = std::max(0, std::min(100, m_fidelity[idx].score));
            badgeColor = colorForBadge(m_fidelity[idx].badgeColor);
            tip = QString::fromStdString(m_fidelity[idx].note);
        }

        QListWidgetItem* item = new QListWidgetItem();
        item->setData(Qt::UserRole, idx);
        item->setSizeHint(QSize(0, 64)); // height for the custom widget
        m_chatList->addItem(item);

        ChatListItemWidget* rowWidget = new ChatListItemWidget(idx, avatar, html, tip, badgeColor, chatPercent, m_chatList);
        m_chatList->setItemWidget(item, rowWidget);

        // Badge click opens per-chat fidelity pop-up
        connect(rowWidget, &ChatListItemWidget::badgeClicked, this, [this](int index) {
            showChatFidelityPopup(index);
        });
    }
}

void IOSRestoreView::renderConversation(int index) {
    if (index < 0 || index >= (int)m_threads.size()) return;
    const auto& t = m_threads[index];

    // Header title: contact name + fidelity score color
    m_convTitle->setText(QString::fromStdString(t.contactName));
    if (index < (int)m_fidelity.size()) {
        const auto& cf = m_fidelity[index];
        QColor c = colorForBadge(cf.badgeColor);
        m_convTitle->setStyleSheet(QString("color:%1;").arg(c.name()));
        m_convSub->setText(QString::fromStdString(cf.note));
    } else {
        m_convTitle->setStyleSheet("");
        m_convSub->setText("");
    }

    // Clear feed
    QLayoutItem* child;
    while ((child = m_feed->takeAt(0)) != nullptr) {
        if (child->widget()) child->widget()->deleteLater();
        delete child;
    }

    // Render messages in order
    for (const auto& m : t.messages) {
        const bool outgoing = isOutgoingHeuristic(m.sender);
        renderMessageBubble(m_feed, m, outgoing);
    }

    m_feed->addStretch();

    // Scroll to bottom after layout updates
    QTimer::singleShot(0, [this]() {
        if (m_scroll && m_scroll->verticalScrollBar())
            m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
    });
}

void IOSRestoreView::renderMessageBubble(QVBoxLayout* feed, const ChatMessage& m, bool outgoing) {
    // Row container (align left/right)
    QWidget* row = new QWidget(m_scrollContent);
    QHBoxLayout* rh = new QHBoxLayout(row);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(0);

    if (outgoing) rh->addStretch(1);

    // Bubble
    QWidget* bubble = new QWidget(row);
    QVBoxLayout* bv = new QVBoxLayout(bubble);
    bv->setContentsMargins(12, 8, 12, 8);
    bv->setSpacing(6);

    QString body = QString::fromStdString(m.content);
    if (!m.emoji.empty() && m_emojiEnabled) {
        body += " " + QString::fromStdString(m.emoji);
    }

    QLabel* text = new QLabel(body, bubble);
    text->setWordWrap(true);
    text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bv->addWidget(text);

    // Media thumbnail (if any)
    if (!m.mediaPath.empty()) {
        const QString media = QString::fromStdString(m.mediaPath);
        MediaPreview prev = MediaPreviewer::loadPreview(media, 160);
        QLabel* thumb = new QLabel(bubble);
        if (!prev.thumbnail.isNull()) {
            thumb->setPixmap(prev.thumbnail);
        } else {
            QPixmap ph(160, 90);
            ph.fill(QColor("#eeeeee"));
            QPainter p(&ph);
            p.setPen(Qt::gray);
            p.drawText(ph.rect(), Qt::AlignCenter, "[media]");
            p.end();
            thumb->setPixmap(ph);
        }
        thumb->setToolTip(prev.diagnosticNote.isEmpty() ? QString("[media]") : prev.diagnosticNote);
        bv->addWidget(thumb);
    }

    // Timestamp + reaction
    QString ts = QString::fromStdString(m.timestamp);
    if (!m.reaction.empty()) {
        QLabel* rx = new QLabel(QString::fromStdString(m.reaction), bubble);
        rx->setStyleSheet("color:#555; font-size:11px;");
        bv->addWidget(rx, 0, Qt::AlignRight);
    }
    QLabel* meta = new QLabel(ts, bubble);
    meta->setStyleSheet("color:#777; font-size:11px;");
    bv->addWidget(meta, 0, Qt::AlignRight);

    // Bubble styling (iOS-like)
    const QString bg = outgoing ? "#dcf8c6" : "#ffffff";
    const QString fg = "#000000";
    bubble->setStyleSheet(QString("QWidget { background:%1; color:%2; border-radius:12px; }")
                          .arg(bg, fg));
    bubble->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    bubble->setMaximumWidth(480);

    rh->addWidget(bubble, 0);
    if (!outgoing) rh->addStretch(1);

    feed->addWidget(row, 0);
}

// ------------------------------ Pop-up logic --------------------------------

void IOSRestoreView::showOverallFidelityPopup() {
    // Badge color based on overall score ramp
    QColor c;
    if (m_overallScore >= 97) c = QColor("#69f0ae");
    else if (m_overallScore >= 92) c = QColor("#d4e157");
    else if (m_overallScore >= 88) c = QColor("#ffca28");
    else if (m_overallScore >= 84) c = QColor("#ffa726");
    else if (m_overallScore >= 75) c = QColor("#ff8a80");
    else c = QColor("#ff5252");

    QString note;
    if (m_overallScore >= 95) note = "Looks great. You’re ready to restore.";
    else if (m_overallScore >= 85) note = "Minor gaps detected. Review sections.";
    else note = "Significant gaps detected. Review details before proceeding.";

    FidelityDialog dlg(FidelityDialog::Overall,
                       "Overall Fidelity",
                       m_overallScore,
                       c,
                       note,
                       m_sections,
                       this);
    emit overallFidelityPopupOpened();
    dlg.exec();
}

void IOSRestoreView::showChatFidelityPopup(int index) {
    if (index < 0 || index >= (int)m_fidelity.size()) return;
    const auto& cf = m_fidelity[index];

    const int s = std::max(0, std::min(100, cf.score));
    const QColor c = colorForBadge(cf.badgeColor);
    const QString title = QString("Chat Fidelity — %1").arg(QString::fromStdString(cf.contactName));
    const QString note  = QString::fromStdString(cf.note);

    // No section breakdown for per-chat
    std::vector<SectionScore> none;

    FidelityDialog dlg(FidelityDialog::PerChat,
                       title,
                       s,
                       c,
                       note,
                       none,
                       this);
    emit chatFidelityPopupOpened(index);
    dlg.exec();
}

// ------------------------------- Helpers ------------------------------------

bool IOSRestoreView::isOutgoingHeuristic(const std::string& sender) {
    // Heuristic: treat "me", "self", "you", "" as outgoing. Adjust if you have explicit direction flags.
    const QString s = QString::fromStdString(sender).trimmed().toLower();
    return s.isEmpty() || s == "me" || s == "self" || s == "you" || s == "i";
}

QDateTime IOSRestoreView::parseTimestamp(const std::string& ts) {
    QString t = QString::fromStdString(ts);
    QDateTime dt = QDateTime::fromString(t, Qt::ISODate);
    if (!dt.isValid()) dt = QDateTime::fromString(t, "yyyy-MM-dd HH:mm:ss");
    if (!dt.isValid()) dt = QDateTime::fromString(t, "dd/MM/yyyy HH:mm");
    return dt;
}

QString IOSRestoreView::lastMessageSnippet(const ChatThread& t) {
    if (t.messages.empty()) return "";
    const auto& m = t.messages.back();
    QString s = QString::fromStdString(m.content);
    if (s.isEmpty() && !m.mediaPath.empty()) s = "[media]";
    return s.left(48);
}

QString IOSRestoreView::lastMessageTime(const ChatThread& t) {
    if (t.messages.empty()) return "";
    QDateTime dt = parseTimestamp(t.messages.back().timestamp);
    if (!dt.isValid()) return "";
    return dt.toLocalTime().toString("hh:mm AP");
}

QColor IOSRestoreView::colorForBadge(const std::string& badge) const {
    const QString b = QString::fromStdString(badge).toLower().trimmed();
    if (b == "green")         return QColor("#69f0ae");
    if (b == "light-yellow")  return QColor("#d4e157");
    if (b == "medium-yellow") return QColor("#ffca28");
    if (b == "dark-yellow")   return QColor("#ffa726");
    if (b == "light-red")     return QColor("#ff8a80");
    if (b == "dark-red")      return QColor("#ff5252");
    // Allow hex badgeColor as pass-through (e.g., "#ffcc00")
    if (b.startsWith("#"))    return QColor(b);
    return QColor("#9e9e9e");
}

QPixmap IOSRestoreView::circleAvatar(const QString& initials, const QColor& bg, int size) const {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(bg);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QRect(0, 0, size, size));

    QFont f("Segoe UI", std::max(10, size / 3), QFont::DemiBold);
    p.setFont(f);
    p.setPen(Qt::black);
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, initials);
    p.end();
    return pm;
}

QPixmap IOSRestoreView::tinyBadgeDot(const QColor& c, int size) const {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(c);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QRect(0, 0, size, size));
    p.end();
    return pm;
}

QWidget* IOSRestoreView::badgePill(const QString& text, const QColor& color) const {
    QWidget* w = new QWidget();
    QHBoxLayout* h = new QHBoxLayout(w);
    h->setContentsMargins(10, 4, 10, 4);
    h->setSpacing(6);

    QLabel* dot = new QLabel(w);
    dot->setPixmap(tinyBadgeDot(color));
    QLabel* lab = new QLabel(text, w);

    h->addWidget(dot);
    h->addWidget(lab);

    w->setStyleSheet("QWidget{ background:#17181a; border:1px solid #242528; border-radius:12px; color:#e0e0e0; }");
    return w;
}

QPushButton* IOSRestoreView::makeBadgeButton(const QString& label, const QColor& color) const {
    auto* btn = new QPushButton(label);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(QString(
        "QPushButton { color:#000; background:%1; border:none; border-radius:10px; padding:6px 10px; font-weight:700; }"
        "QPushButton:hover { filter: brightness(1.05); }"
    ).arg(color.name()));
    return btn;
}

void IOSRestoreView::updateOverallBadgeButton() {
    // Color ramp same as overall score label
    QColor c;
    if (m_overallScore >= 97) c = QColor("#69f0ae");
    else if (m_overallScore >= 92) c = QColor("#d4e157");
    else if (m_overallScore >= 88) c = QColor("#ffca28");
    else if (m_overallScore >= 84) c = QColor("#ffa726");
    else if (m_overallScore >= 75) c = QColor("#ff8a80");
    else c = QColor("#ff5252");
    m_overallBadgeBtn->setStyleSheet(QString(
        "QPushButton { color:#000; background:%1; border:none; border-radius:10px; padding:6px 10px; font-weight:700; }"
        "QPushButton:hover { filter: brightness(1.05); }"
    ).arg(c.name()));
    m_overallBadgeBtn->setText(QString(" Fidelity Score  %1% ").arg(m_overallScore));
}