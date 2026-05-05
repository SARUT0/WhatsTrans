#ifndef IOSRESTOREVIEW_H
#define IOSRESTOREVIEW_H

#include <QWidget>
#include <QSplitter>
#include <QListWidget>
#include <QScrollArea>
#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMap>
#include <QPixmap>
#include <QPushButton>
#include <QDateTime>
#include <QTimer>
#include <QString>
#include <vector>

#include "core/RestorePreviewer.h"
#include "gui/MediaPreviewer.h"
#include "models/ChatThread.h"

class IOSRestoreView : public QWidget {
    Q_OBJECT

public:
    explicit IOSRestoreView(QWidget* parent = nullptr);
    ~IOSRestoreView();

    // Provide real threads for an accurate simulation (call before loadFromPreviewer)
    void setThreads(const std::vector<ChatThread>& threads) { m_threads = threads; }

    // Populate the UI from RestorePreviewer results
    void loadFromPreviewer(const RestorePreviewer& rp, bool emojiEnabled);

    // Clear the UI
    void clear();

    // Programmatically open the overall fidelity dialog
    void showOverallFidelityPopup();

signals:
    void exportReportRequested();
    void chatFidelityPopupOpened(int chatIndex);
    void overallFidelityPopupOpened();

private slots:
    void onChatSelected(QListWidgetItem* current, QListWidgetItem* previous);
    void onExportReport();
    void onOverallBadgeClicked();

private:
    // UI construction
    void buildUi();
    QWidget* buildLeftPane();
    QWidget* buildRightPane();

    // Rendering and data
    void setOverallScore(int score);
    void setSectionBadges(const std::vector<SectionScore>& sections);
    void setChats(const std::vector<ChatThread>& threads,
                  const std::vector<ChatFidelity>& fidelity);
    void renderConversation(int index);
    void renderMessageBubble(QVBoxLayout* feed, const ChatMessage& m, bool outgoing);

    // Popups
    void showChatFidelityPopup(int index);

    // Helpers
    static bool isOutgoingHeuristic(const std::string& sender);
    static QDateTime parseTimestamp(const std::string& ts);
    static QString lastMessageSnippet(const ChatThread& t);
    static QString lastMessageTime(const ChatThread& t);
    QColor colorForBadge(const std::string& badge) const;
    QPixmap circleAvatar(const QString& initials, const QColor& bg, int size = 42) const;
    QPixmap tinyBadgeDot(const QColor& c, int size = 10) const;
    QWidget* badgePill(const QString& text, const QColor& color) const;
    QPushButton* makeBadgeButton(const QString& label, const QColor& color) const;
    void updateOverallBadgeButton();

    // State
    bool m_emojiEnabled = true;
    std::vector<ChatThread> m_threads;
    std::vector<ChatFidelity> m_fidelity;
    std::vector<SectionScore> m_sections;
    int m_overallScore = 100;

    // Root
    QVBoxLayout* m_root = nullptr;
    QSplitter* m_split = nullptr;

    // Left pane
    QListWidget* m_chatList = nullptr;

    // Right pane (header + scrollable feed)
    QWidget* m_headerBar = nullptr;
    QLabel* m_convTitle = nullptr;     // contact name or "Chats"
    QLabel* m_convSub = nullptr;       // reassurance or per-chat note
    QWidget* m_sectionBar = nullptr;   // per-section badges (overall context)
    QScrollArea* m_scroll = nullptr;   // conversation scroller
    QWidget* m_scrollContent = nullptr;
    QVBoxLayout* m_feed = nullptr;     // conversation feed
    QPushButton* m_exportBtn = nullptr;

    // Overall fidelity badge
    QPushButton* m_overallBadgeBtn = nullptr; // "Fidelity Score" button with color-coded background
};

#endif // IOSRESTOREVIEW_H