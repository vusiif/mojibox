#pragma once
#include "ClipboardSource.h"
#include <QWidget>
#include <QFutureWatcher>
class ElaPushButton;
class ElaPlainTextEdit;
class QFrame;
class QLabel;
class QPushButton;
namespace ui { class MoreOptions; class ToolFrame; }
class DiagnosticReportWidget;
class ClipboardSourcePage : public QWidget {
    Q_OBJECT
public:
    explicit ClipboardSourcePage(QWidget* parent = nullptr);
    ~ClipboardSourcePage() override;
    void inspect(const QMimeData& mime);
signals:
    void textChosen(const QString& text);
protected:
    void changeEvent(QEvent* event) override;
private:
    void retranslate();
    void refresh();
    ui::ToolFrame* m_frame;
    QFrame* m_zone;
    QLabel* m_zoneText;
    QWidget* m_previews;
    QPushButton *m_plain, *m_html, *m_clear;
    ElaPushButton *m_read, *m_use;  // one of them is the main button
    ui::MoreOptions* m_notes;
    ElaPlainTextEdit *m_formats, *m_plainPreview, *m_htmlPreview, *m_details;
    DiagnosticReportWidget* m_report;
    QFutureWatcher<mojibake::ClipboardTexts> m_worker;
    mojibake::ClipboardTexts m_snapshot;
    int m_selected = -1;
    bool m_readOnce = false;
    // True from inspect() until the watcher's queued finished() is handled.
    // QFutureWatcher::isRunning() alone is not enough: a fast extraction can
    // finish before refresh() runs, while m_snapshot is still empty.
    bool m_extracting = false;
};
