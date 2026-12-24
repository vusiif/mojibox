#pragma once

#include "tool/ToolPage.h"
#include "HashTypes.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <array>
#include <atomic>
#include <memory>

class ElaCheckBox;
class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class QLabel;
class QPushButton;
class QTimer;
namespace ui { class FunProgressBar; }

namespace security {

class HashPage : public ToolPage {
    Q_OBJECT

public:
    explicit HashPage(QWidget* parent = nullptr);
    ~HashPage() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    enum Mode { Text, File };
    struct Row {
        const char* algorithm;
        ElaLineEdit* value;
        QPushButton* copy;
    };

    void retranslate() override;
    void refresh();
    void hashFile(const QString& path);
    void cancelFile();
    void fileFinished();
    void showResult();
    void verify();
    void copyReport();

    ui::ToolFrame* m_frame;
    ui::Pane m_textPane;
    ElaPlainTextEdit* m_text;
    ui::Pane m_filePane;
    QLabel* m_fileInfo;
    QPushButton* m_browse;
    QPushButton* m_cancel;
    ui::FunProgressBar* m_progress;

    ui::Pane m_resultPane;
    ElaCheckBox* m_uppercase;
    std::array<Row, 6> m_rows{};
    QLabel* m_expectedLabel;
    ElaLineEdit* m_expected;
    QLabel* m_verdict;
    ElaPushButton* m_copyAll;

    HashResult m_result;
    HashResult m_fileResult;
    QString m_filePath;
    QFutureWatcher<HashResult> m_worker;
    QTimer* m_progressTimer;
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    std::shared_ptr<std::atomic<int>> m_percent;
    // The running calculation, or 0. A cancelled one may still finish later.
    quint64 m_revision{0};
    quint64 m_active{0};
};

} // namespace security
