#pragma once

#include "fun_progress/FunProgressTypes.h"
#include "tool/ToolPage.h"

#include <QList>
#include <QString>

class AppSettings;
class ElaComboBox;
class ElaLineEdit;
class ElaScrollArea;
class QFrame;
class QGridLayout;
class QLabel;
class QPushButton;

namespace ui {
class FunProgressBar;
class ToolFrame;
}

namespace progress_gallery {

class ProgressGalleryPage : public ToolPage {
    Q_OBJECT
public:
    explicit ProgressGalleryPage(QWidget* parent = nullptr, AppSettings* settings = nullptr);

protected:
    void retranslate() override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct CardEntry {
        ui::FunProgressInfo info;
        QFrame* card = nullptr;
        QLabel* badge = nullptr;
        QLabel* title = nullptr;
        QLabel* subtitle = nullptr;
        QLabel* hint = nullptr;
        QPushButton* actionBtn = nullptr;
        QPushButton* replayBtn = nullptr;
        QPushButton* useBtn = nullptr;
        ui::FunProgressBar* bar = nullptr;
        QLabel* statusLabel = nullptr;
        QLabel* pctLabel = nullptr;
        bool filteredIn = true;
    };

    void buildCards();
    void applyFilters();
    void relayoutGrid();
    void updateViewportCulling();
    void syncUseButtons();
    void useStyle(const QString& style);

    AppSettings* m_settings = nullptr;
    ui::ToolFrame* m_frame = nullptr;
    ElaScrollArea* m_scroll = nullptr;
    QLabel* m_countLabel = nullptr;
    ElaLineEdit* m_search = nullptr;
    QPushButton* m_pauseAllBtn = nullptr;
    QPushButton* m_replayAllBtn = nullptr;
    QPushButton* m_randomDefaultBtn = nullptr;

    ElaComboBox* m_category = nullptr; // the first entry is "all"
    bool m_allPaused = false;
    int m_lastColumns = 0;

    QWidget* m_gridHost = nullptr;
    QGridLayout* m_grid = nullptr;
    QList<CardEntry> m_cards;
};

} // namespace progress_gallery
