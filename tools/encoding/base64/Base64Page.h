#pragma once
#include "tool/ToolPage.h"
#include "ToolFrame.h"
class ElaPlainTextEdit;
class ElaPushButton;
class QPushButton;
class QTimer;
class Base64Page : public ToolPage
{
    Q_OBJECT
public:
    explicit Base64Page(QWidget* parent = nullptr);
private:
    enum class Status { Ready, Encoded, Decoded, DecodedBinary, Invalid, Copied, CopyFailed };
    void retranslate() override;
    void setInput(const QString& text);
    void convert();
    void showResult(Status status, const QString& result);
    void refreshStatus();
    ui::ToolFrame* m_frame;
    ui::Segmented* m_mode;
    ui::Pane m_inputPane;
    ui::Pane m_outputPane;
    ElaPlainTextEdit* m_input;
    ElaPlainTextEdit* m_output;
    QPushButton* m_paste;
    QPushButton* m_clear;
    QPushButton* m_reuse;
    ElaPushButton* m_copy;
    QTimer* m_delay;
    Status m_status = Status::Ready;
    qint64 m_from = 0;
    qint64 m_to = 0;
};
