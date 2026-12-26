#pragma once

#include "NoteCalcTypes.h"
#include "ToolFrame.h"
#include "tool/ToolPage.h"
#include <memory>

class AppSettings;
class ElaComboBox;
class QLabel;
class QListWidget;
class QMenu;
class QPushButton;
class QResizeEvent;
class QTimer;

namespace notecalc {

class ExchangeRateStore;
class NoteCalcEditor;

class NoteCalcPage : public ToolPage {
    Q_OBJECT

public:
    explicit NoteCalcPage(QWidget* parent = nullptr, AppSettings* settings = nullptr);
    ~NoteCalcPage() override;

    void onDeactivated() override;
    QList<Unfinished> unfinished() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void retranslate() override;

private:
    void buildUi();
    void applyTheme();
    void updateResponsiveLayout();
    void loadState();
    void scheduleSave();
    void flushSave();

    void refreshPadSelectors();
    void selectPadById(const QString& id);
    PadDocument* activePad();
    const PadDocument* activePad() const;

    void evaluateCurrentPad();
    void updateSummaryBar();
    void showStatusFeedback(const QString& message, ui::Tone tone = ui::Tone::Success);
    void copyText(const QString& text, const QString& message);
    void fillNewMenu();
    void fillFormatMenu();
    void changeOptions();

    void createNewPad(const QString& title = {}, const QString& content = {});
    void renameCurrentPad();
    void togglePinCurrentPad();
    void deleteCurrentPad();
    void insertTemplate(int index);
    void exportMarkdownComments();
    void exportMarkdownTable();
    void exportPlainText();
    void saveMarkdownFile();
    void useRates();
    void showRatesSource();
    void showRefreshing();
    QString ratesText() const;

    AppSettings* m_settings = nullptr;
    QString m_storePath;
    NotebookState m_state;
    std::shared_ptr<ExchangeRateStore> m_rates;
    DocumentResult m_lastResult;
    DocumentSummary m_activeSummary;
    bool m_dirty = false;
    QString m_saveError;  // why the last save failed
    bool m_updatingUi = false;

    ui::ToolFrame* m_frame = nullptr;
    QPushButton* m_newPadBtn = nullptr;
    QPushButton* m_formatBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QListWidget* m_padList = nullptr;
    ui::Pane m_note;
    ElaComboBox* m_padCombo = nullptr;
    QPushButton* m_renamePadBtn = nullptr;
    QPushButton* m_pinPadBtn = nullptr;
    QPushButton* m_deletePadBtn = nullptr;
    NoteCalcEditor* m_editor = nullptr;
    QPushButton* m_sumBtn = nullptr;
    QPushButton* m_avgBtn = nullptr;
    QLabel* m_countLabel = nullptr;
    QLabel* m_ratesSource = nullptr;
    QPushButton* m_refreshRatesBtn = nullptr;

    QTimer* m_saveTimer = nullptr;
    QTimer* m_statusResetTimer = nullptr;
    QString m_transientStatus;
    ui::Tone m_transientTone = ui::Tone::Success;
};

} // namespace notecalc
