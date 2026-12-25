#pragma once
#include "RepairHistory.h"
#include <QDialog>
class AppSettings;
class QLabel;
class QVBoxLayout;
class QWidget;
class ElaPushButton;
// Lists the AI repairs kept on this computer, to open or delete them.
class RepairHistoryDialog : public QDialog {
    Q_OBJECT
public:
    // The repair the user wants to open, if any. blocked says why none can be opened now.
    static std::optional<RepairRecord> ask(QWidget* parent, RepairHistory* history, const AppSettings* settings, const QString& blocked);
private:
    RepairHistoryDialog(QWidget* parent, RepairHistory* history, const AppSettings* settings, const QString& blocked);
    void refresh();
    QWidget* row(const RepairSummary& repair);
    bool confirm(const QString& question);
    RepairHistory* m_history;
    bool m_blocked;
    QVBoxLayout* m_rows;
    QLabel *m_total, *m_problem;
    ElaPushButton* m_clear;
    std::optional<RepairRecord> m_chosen;
};
