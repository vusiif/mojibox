#pragma once

#include "tool/ToolPage.h"
#include "ToolFrame.h"
#include "UrlTypes.h"
#include <array>

class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class QAction;
class QPushButton;
class QTableWidget;

namespace urlcodec {

class UrlPage : public ToolPage {
    Q_OBJECT

public:
    explicit UrlPage(QWidget* parent = nullptr);

private:
    enum Operation { DecodeAll, DecodeOnce, Encode };

    void retranslate() override;
    void convert();
    void copyParameters();

    ui::ToolFrame* m_frame;
    ui::Segmented* m_operation;
    ElaPushButton* m_copy;

    ui::Pane m_inputPane;
    ui::Pane m_outputPane;
    ElaPlainTextEdit* m_input;
    ElaPlainTextEdit* m_output;
    QPushButton* m_samples;
    std::array<QAction*, 3> m_sampleActions{};
    QPushButton* m_clear;

    // The same bytes read as UTF-8, GBK, Big5 and Shift-JIS.
    ui::Pane m_encodings;
    std::array<ElaLineEdit*, 4> m_candidates{};

    ui::Pane m_parameters;
    QTableWidget* m_parameterTable;
    QPushButton* m_copyParameters;

    UrlAnalysisResult m_result;
};

} // namespace urlcodec
