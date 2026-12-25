#include "RepairHistoryDialog.h"
#include "DialogButtons.h"
#include "ElidedLabel.h"
#include "ToolFrame.h"
#include "services/AppSettings.h"
#include <ElaPushButton.h>
#include <ElaScrollArea.h>
#include <QFileInfo>
#include <QFrame>
#include <QLabel>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
RepairHistoryDialog::RepairHistoryDialog(QWidget* parent, RepairHistory* history, const AppSettings* settings, const QString& blocked)
    : QDialog(parent), m_history(history), m_blocked(!blocked.isEmpty()) {
    setObjectName("repairHistory");
    setWindowTitle(tr("Repair history"));
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) setAttribute(Qt::WA_DontShowOnScreen);
    resize(680, 520);
    auto* layout = new QVBoxLayout(this); layout->setContentsMargins(20, 18, 20, 16); layout->setSpacing(10);
    const bool on = settings && settings->keepsRepairHistory();
    layout->addWidget(ui::label((on ? tr("Each part the AI finishes is kept here, so closing the window does not lose it.")
                                    : tr("The history is turned off in Settings: new results are not kept."))
                                    + '\n' + tr("Entries are encrypted for your Windows account and stay until you delete them."),
                                ui::kBodySize, ui::Tone::Secondary, this));
    if (m_blocked) layout->addWidget(ui::label(blocked, ui::kBodySize, ui::Tone::Primary, this));
    auto* scroll = new ElaScrollArea(this); scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* list = new QWidget(scroll); list->setObjectName("repairHistoryList");
    m_rows = new QVBoxLayout(list); m_rows->setContentsMargins(0, 0, 8, 0); m_rows->setSpacing(8);
    scroll->setWidget(list);
    list->setAutoFillBackground(false); scroll->viewport()->setAutoFillBackground(false);
    layout->addWidget(scroll, 1);
    m_problem = ui::label({}, ui::kBodySize, ui::Tone::Danger, this); m_problem->setObjectName("repairHistoryProblem"); m_problem->hide();
    layout->addWidget(m_problem);
    auto* bottom = dialogButtons(this, nullptr, tr("Close"));
    m_total = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, this); m_total->setObjectName("repairHistoryTotal"); m_total->setWordWrap(false);
    m_clear = new ElaPushButton(tr("Delete all"), this); m_clear->setObjectName("repairHistoryClear"); m_clear->setMinimumWidth(90); m_clear->setAutoDefault(false);
    bottom->insertWidget(0, m_total);
    bottom->insertWidget(bottom->count() - 1, m_clear);
    layout->addLayout(bottom);
    connect(m_clear, &ElaPushButton::clicked, this, [this] {
        if (!confirm(tr("Delete all repairs in the history? They cannot be restored."))) return;
        const int left = m_history->clear();
        m_problem->setText(left ? tr("%1 entries could not be deleted. Another program may be using them.").arg(left) : QString());
        m_problem->setVisible(left);
        refresh();
    });
    refresh();
}
bool RepairHistoryDialog::confirm(const QString& question) {
    QDialog dialog(this); dialog.setObjectName("repairHistoryConfirm");
    if (testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.setWindowTitle(windowTitle()); dialog.setMinimumWidth(380);
    auto* layout = new QVBoxLayout(&dialog); layout->setContentsMargins(20, 18, 20, 16); layout->setSpacing(16);
    layout->addWidget(ui::label(question, ui::kBodySize, ui::Tone::Primary, &dialog));
    auto* yes = new ElaPushButton(tr("Delete"), &dialog); yes->setObjectName("repairHistoryConfirmed"); yes->setAutoDefault(false);
    layout->addLayout(dialogButtons(&dialog, yes, tr("Cancel")));
    auto* no = dialog.findChild<ElaPushButton*>("dialogReject"); no->setDefault(true); no->setFocus();  // Enter must not delete
    return dialog.exec() == QDialog::Accepted;
}
QWidget* RepairHistoryDialog::row(const RepairSummary& repair) {
    auto* card = new QFrame(this); card->setObjectName("repairHistoryRow"); ui::styleCard(card);
    auto* line = new QHBoxLayout(card); line->setContentsMargins(14, 10, 10, 10); line->setSpacing(8);
    auto* texts = new QVBoxLayout; texts->setSpacing(4);
    auto* title = new ElidedLabel(card, Qt::ElideRight); title->setObjectName("repairHistoryTitle");
    title->setFullText(repair.readable ? repair.title : tr("Cannot be read: damaged, or made by another Windows account"));
    texts->addWidget(title);
    QStringList facts;
    if (!repair.path.isEmpty()) facts << QFileInfo(repair.path).fileName();
    if (repair.readable) {
        if (!repair.needed) facts << tr("AI suggestion");
        else facts << (repair.complete ? tr("All %1 sections repaired").arg(repair.needed) : tr("%1 of %2 sections repaired").arg(repair.done).arg(repair.needed));
        if (repair.guess) facts << tr("with deep guess");
    }
    facts << QLocale().toString(repair.updated, QStringLiteral("yyyy-MM-dd HH:mm")) << QLocale().formattedDataSize(repair.bytes);
    auto* details = ui::label(facts.join(QStringLiteral(" · ")), ui::kNoteSize, ui::Tone::Secondary, card);
    details->setObjectName("repairHistoryFacts"); details->setTextFormat(Qt::PlainText);
    texts->addWidget(details);
    line->addLayout(texts, 1);
    auto* open = ui::flatButton(card, "repairHistoryOpen", ElaIconType::None, ui::FlatKind::Outline); open->setText(tr("Open")); open->setVisible(repair.readable); open->setEnabled(!m_blocked);
    auto* remove = ui::flatButton(card, "repairHistoryDelete", ElaIconType::TrashCan); remove->setText(tr("Delete"));
    for (auto* button : {open, remove}) { button->setAutoDefault(false); line->addWidget(button); }
    connect(open, &QPushButton::clicked, this, [this, id = repair.id] {
        m_chosen = m_history->load(id);
        if (m_chosen) { accept(); return; }
        m_problem->setText(tr("This entry could not be read.")); m_problem->show();
    });
    connect(remove, &QPushButton::clicked, this, [this, id = repair.id] {
        if (!confirm(tr("Delete this repair from the history? It cannot be restored."))) return;
        const bool removed = m_history->remove(id);
        m_problem->setText(removed ? QString() : tr("%1 entries could not be deleted. Another program may be using them.").arg(1));
        m_problem->setVisible(!removed);
        refresh();
    });
    return card;
}
void RepairHistoryDialog::refresh() {
    while (auto* item = m_rows->takeAt(0)) {
        if (auto* widget = item->widget()) { widget->hide(); widget->deleteLater(); }  // its own button may have asked for this
        delete item;
    }
    const auto repairs = m_history->list();
    qint64 bytes = 0;
    for (const auto& repair : repairs) { m_rows->addWidget(row(repair)); bytes += repair.bytes; }
    if (repairs.isEmpty()) m_rows->addWidget(ui::label(tr("Nothing here yet."), ui::kBodySize, ui::Tone::Secondary, this), 0, Qt::AlignCenter);
    m_rows->addStretch();
    m_total->setText(tr("%n repair(s)", nullptr, static_cast<int>(repairs.size())) + QStringLiteral(" · ") + QLocale().formattedDataSize(bytes));
    m_clear->setEnabled(!repairs.isEmpty());
}
std::optional<RepairRecord> RepairHistoryDialog::ask(QWidget* parent, RepairHistory* history, const AppSettings* settings, const QString& blocked) {
    QPointer<RepairHistoryDialog> dialog(new RepairHistoryDialog(parent, history, settings, blocked));
    const bool accepted = dialog->exec() == QDialog::Accepted;
    if (!dialog) return std::nullopt;  // the page was closed underneath it
    auto chosen = std::move(dialog->m_chosen);
    delete dialog.data();
    return accepted ? chosen : std::nullopt;
}
