#pragma once
#include "tool/ToolPage.h"
#include "CaseTypes.h"
#include "ToolFrame.h"
#include <array>
#include <vector>

class ElaPlainTextEdit;
class QAction;
class QGridLayout;
class QPushButton;
class QTimer;

namespace case_converter {

class CasePage : public ToolPage {
    Q_OBJECT
public:
    explicit CasePage(QWidget* parent = nullptr);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Preview {
        CaseMode mode;
        const char* name;
        ui::Pane pane;
        ElaPlainTextEdit* edit;
        QPushButton* copy;
    };

    void retranslate() override;
    void addPreview(CaseMode mode, const char* name);
    void arrangePreviews(int width);
    void update();

    ui::ToolFrame* m_frame;
    ui::Pane m_inputPane;
    ElaPlainTextEdit* m_input;
    QPushButton* m_change;
    std::array<QAction*, 5> m_changeActions{};
    QPushButton* m_paste;
    QPushButton* m_clear;

    QGridLayout* m_grid;
    int m_columns = 0;
    std::vector<Preview> m_previews;
    QTimer* m_delay;
};

} // namespace case_converter
