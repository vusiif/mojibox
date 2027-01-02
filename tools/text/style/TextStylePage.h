#pragma once
#include "tool/ToolPage.h"
#include "TextStyleEngine.h"
#include "TextStyleRestore.h"
#include "ai/AiService.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <QTimer>
#include <array>
#include <optional>
class QJsonObject;
namespace ai { class AiService; }
class ElaCheckBox;
class AppSettings;
class ElaPlainTextEdit;
class ElaLineEdit;
class ElaComboBox;
class ElaPushButton;
class QLabel;
class QPushButton;
class QGridLayout;
namespace ui { class FunProgressBar; }
class TextStylePage : public ToolPage {
    Q_OBJECT
public:
    explicit TextStylePage(QWidget* parent = nullptr, AppSettings* settings = nullptr);
    ~TextStylePage() override;
    QList<Unfinished> unfinished() const override;
    // Narrow execution seam for deterministic lifecycle tests; production uses Engine.
    using Runner = std::function<textstyle::Result(const QString&, std::shared_ptr<const textstyle::Definition>, const QString&, uint64_t, const textstyle::Control&)>;
    void setRunner(Runner runner) { m_runner = std::move(runner); }
    void setClipboardWriter(std::function<bool(const QString&)> writer) { m_clipboardWriter = std::move(writer); }
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    struct VariantBatch {
        uint64_t revision;
        QList<textstyle::Result> results;
    };
    using AiSuggestion = ai::Suggestion;
    QString inputText() const;
    const textstyle::Loaded& currentStyle() const;
    textstyle::Control buildControl(const std::shared_ptr<std::atomic_bool>& token) const;
    void syncGroupCheckboxes();
    void scheduleLiveConvert();
    void scheduleVariants(const QString& input, uint64_t baseSeed);
    void invalidate();
    void run();
    void randomizeSeed();
    void refresh();
    void retranslate() override;
    void savePreferences();
    bool restoring() const;
    bool busy() const;
    QString m_keptAi;  // AI text the user copied
    static std::optional<AiSuggestion> parseAiReply(const QJsonObject& object, int candidateCount);
    void runAi();
    void showOutput();
    void refreshAi();
    void selectMode(bool restore);
    void arrangeChoices();
    AppSettings* m_settings;
    textstyle::Loaded m_loaded;
    QList<textstyle::Loaded> m_builtins;
    textstyle::Result m_result;
    textstyle::Error m_error = textstyle::Error::None;
    QFutureWatcher<textstyle::Result> m_worker;
    QFutureWatcher<VariantBatch> m_variantWorker;
    QFutureWatcher<textstyle::Restoration> m_restoreWorker;
    textstyle::Restoration m_restored;
    int m_selectedRestore = 0;
    QList<textstyle::Result> m_variants;
    ai::AiService* m_aiService;
    AiSuggestion m_aiReply;
    uint64_t m_aiRevision = UINT64_MAX;
    bool m_showAi = false;
    QString m_aiMessage;
    QElapsedTimer m_aiElapsed;
    QTimer m_aiTimer;
    QTimer m_liveTimer;
    int m_aiCharacters = 0;
    bool m_aiThinking = false;
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    uint64_t m_revision = 0, m_submittedRevision = 0;
    bool m_success = false, m_copied = false;
    bool m_clipboardFailed = false;
    std::function<bool(const QString&)> m_clipboardWriter;
    Runner m_runner;
    ui::ToolFrame* m_frame;
    ui::Segmented* m_modes;
    QWidget* m_presetArea;
    QLabel *m_styleLabel, *m_presetLabel;
    ElaComboBox *m_styles, *m_presets;
    ui::Pane m_inputPane, m_outputPane;
    ElaPlainTextEdit *m_input, *m_output;
    QPushButton *m_clear, *m_copy;
    // Local result or AI suggestion, once there is a suggestion.
    ui::Segmented* m_views;

    ui::MoreOptions* m_more;
    QWidget *m_styleOptions, *m_customArea;
    QLabel *m_seedLabel, *m_protectedLabel;
    ElaLineEdit *m_seed, *m_protectedWords;
    QPushButton *m_randomSeed, *m_copySeed;
    ElaCheckBox *m_removeWrappers, *m_liveConvert, *m_useCustomRules;
    ElaCheckBox *m_groupCore, *m_groupExtended, *m_groupExpressive, *m_groupDictionary, *m_decorationsCheck;

    QWidget *m_restoreArea, *m_variantArea;
    QLabel* m_variantLabel;
    QGridLayout *m_restoreChoiceLayout, *m_variantLayout;
    std::array<ElaPushButton*, 5> m_restoreChoices{};
    std::array<QPushButton*, 4> m_variantButtons{};

    QPushButton *m_aiRun, *m_aiCancel, *m_aiReport;
    QLabel *m_aiHint, *m_aiStatus;
    QPushButton* m_cancel;
    ElaPushButton *m_convert, *m_randomConvert;
    ui::FunProgressBar* m_aiProgress = nullptr;
};
