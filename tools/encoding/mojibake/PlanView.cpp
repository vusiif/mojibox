#include "PlanView.h"
#include <QEvent>
#include "ElidedLabel.h"
#include "RecoveryWorkspace.h"
#include "fun_progress/FunProgressBar.h"
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaTreeView.h>
#include <QFileInfo>
#include <QHeaderView>
#include <QMimeData>
#include <QPushButton>
#include <QStandardItemModel>
#include <QUrl>
#include <QVBoxLayout>

namespace {
// Shares the width of the tree among its four columns, whatever the window's size.
class ColumnFitter final : public QObject {
public:
    explicit ColumnFitter(QTreeView* tree) : QObject(tree), m_tree(tree) { tree->viewport()->installEventFilter(this); }
    void fit() const {
        if (m_tree->model()->columnCount() < 4) return;
        const int width = m_tree->viewport()->width();
        if (width < 100) return;
        const int name = width * 36 / 100, note = width * 29 / 100, state = width * 20 / 100;
        m_tree->setColumnWidth(0, name); m_tree->setColumnWidth(1, note); m_tree->setColumnWidth(2, state);
        m_tree->setColumnWidth(3, width - name - note - state);
    }
protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Resize) fit();
        return QObject::eventFilter(watched, event);
    }
private:
    QTreeView* m_tree;
};
}

PlanView::PlanView(QWidget* page, const QString& prefix) : frame(new ui::ToolFrame(page)) {
    const auto name = [&prefix](const char* suffix) { return QByteArray((prefix + QLatin1String(suffix)).toLatin1()); };
    frame->hideTitle();
    auto* content = frame->content();
    auto* body = frame->body();

    zone = new QFrame(content);
    zone->setProperty("tbDropZone", true);
    zone->setMinimumHeight(140);
    zoneText = ui::label({}, ui::kBodySize, ui::Tone::Secondary, zone);
    zoneText->setAlignment(Qt::AlignCenter);
    (new QVBoxLayout(zone))->addWidget(zoneText);
    sourceLine = new QWidget(content);
    path = new ElidedLabel(sourceLine);
    path->setObjectName(name("Path"));
    rescan = ui::flatButton(sourceLine, name("Rescan"), ElaIconType::ArrowsRotate);
    other = ui::flatButton(sourceLine, name("Other"), ElaIconType::FolderOpen);
    auto* source = new QHBoxLayout(sourceLine);
    source->setContentsMargins(0, 0, 0, 0);
    source->setSpacing(4);
    source->addWidget(path, 1);
    source->addWidget(rescan);
    source->addWidget(other);
    body->addWidget(sourceLine);
    body->addWidget(zone, 1);

    work = new QWidget(content);
    auto* columns = new QVBoxLayout(work);
    columns->setContentsMargins(0, 0, 0, 0);
    list = ui::makePane(work);
    tree = new ElaTreeView(list.widget);
    tree->setObjectName(name("Tree"));
    tree->setMinimumHeight(200);
    tree->setAnimated(false);
    tree->setIndentation(20);
    tree->setUniformRowHeights(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->setExpandsOnDoubleClick(true);
    model = new QStandardItemModel(page);
    tree->setModel(model);
    tree->header()->setSectionResizeMode(QHeaderView::Interactive);
    tree->header()->setStretchLastSection(false);
    tree->header()->setMinimumSectionSize(40);
    auto* fitter = new ColumnFitter(tree);
    QObject::connect(model, &QStandardItemModel::columnsInserted, fitter, [fitter] { fitter->fit(); });
    list.body->addWidget(tree, 1);
    summary = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, list.widget);
    summary->setObjectName(name("Summary"));
    listFooter = new QHBoxLayout;
    listFooter->setSpacing(8);
    listFooter->addWidget(summary, 1);
    list.body->addLayout(listFooter);

    entry = ui::makePane(work);
    auto* cards = new QVBoxLayout;
    cards->setSpacing(4);
    for (int i = 0; i < 5; ++i) {
        auto* card = new CandidateCard(entry.widget);
        card->setObjectName(name("Candidate") + QByteArray::number(i + 1));
        card->hide();
        cards->addWidget(card);
        candidates[i] = card;
    }
    entry.body->addLayout(cards);
    extra = new QVBoxLayout;
    extra->setSpacing(6);
    entry.body->addLayout(extra);
    details = new ElaPlainTextEdit(entry.widget);
    details->setObjectName(name("Details"));
    details->setReadOnly(true);
    details->setMinimumHeight(90);
    entry.body->addWidget(details, 1);
    frame->addSplit(columns, {{list.widget, 3}, {entry.widget, 2}});
    body->addWidget(work, 1);
    options = new ui::MoreOptions(content);
    options->setFloating();
    options->placeButton(source, 1);
    body->insertWidget(body->indexOf(sourceLine) + 1, options);

    frame->status()->setObjectName(name("Status"));
    frame->status()->setTextFormat(Qt::PlainText);
    progress = new ui::FunProgressBar(page);
    progress->setObjectName(name("Progress"));
    progress->setTextVisible(false);
    progress->hide();
    frame->addProgress(progress);
    cancel = ui::flatButton(page, name("Cancel"), ElaIconType::None, ui::FlatKind::Outline);
    frame->addFooterButton(cancel);
    open = new ElaPushButton(page);
    open->setObjectName(name("Open"));
    save = new ElaPushButton(page);
    save->setObjectName(name("Export"));
    for (auto* button : {open, save}) {
        ui::primaryButton(button);
        frame->addFooterButton(button);
    }
}

void PlanView::show(const bool chosen, const bool working, const bool planned) {
    // What goes away first: both parts at once would need more height than there is.
    ui::setVisibleInPage(planned ? static_cast<QWidget*>(zone) : work, false);
    ui::setVisibleInPage(planned ? work : static_cast<QWidget*>(zone), true);
    sourceLine->setVisible(chosen || optionsFirst);
    rescan->setVisible(chosen);
    rescan->setEnabled(chosen && !working);
    open->setEnabled(!working);
    other->setEnabled(!working);
    tree->setEnabled(!working);
    cancel->setVisible(working);
    open->setVisible(!working && !planned);
    other->setVisible(working || planned);
    save->setVisible(!working && planned);
}

void PlanView::setCandidate(const int index, const bool available, const bool checked, const bool enabled,
                            const QString& title, const QString& note, const double score) {
    auto* card = candidates[index];
    WorkspaceCandidate content;
    if (available) {
        content.title = title;
        content.subtitle = note;
        content.score = score;
    }
    card->setContent(content);
    card->setToolTip(ui::plainToolTip(title));
    card->setEnabled(available && enabled);
    card->setChecked(available && checked);
    card->setVisible(available);
}

QString droppedDirectory(const QMimeData* mime) {
    if (!mime || !mime->hasUrls() || mime->urls().size() != 1 || !mime->urls().first().isLocalFile()) return {};
    const auto path = mime->urls().first().toLocalFile();
    const QFileInfo info(path);
    return info.isDir() && !info.isSymLink() && !info.isJunction() ? path : QString();
}
