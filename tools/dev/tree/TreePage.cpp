#include "TreePage.h"
#include "TreeEngine.h"
#include "WrapLayout.h"
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaPlainTextEdit.h>
#include <ElaCheckBox.h>
#include <ElaComboBox.h>
#include <ElaSlider.h>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QFileDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QtConcurrentRun>

namespace tree_generator {

TreePage::TreePage(QWidget* parent) : ToolPage(parent)
{
    setObjectName("treePage");
    setAcceptDrops(true);

    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();
    m_pathLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_pathLabel->setWordWrap(false);
    m_pathEdit = new ElaLineEdit(content);
    m_pathEdit->setObjectName("treePath");
    m_browseBtn = ui::flatButton(content, "treeBrowse", ElaIconType::FolderOpen);
    auto* pathRow = new QHBoxLayout;
    pathRow->setSpacing(8);
    pathRow->addWidget(m_pathLabel);
    pathRow->addWidget(m_pathEdit, 1);
    pathRow->addWidget(m_browseBtn);
    m_frame->body()->addLayout(pathRow);

    m_depthLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_depthLabel->setWordWrap(false);
    m_depthSlider = new ElaSlider(Qt::Horizontal, content);
    m_depthSlider->setRange(0, 10);
    m_depthSlider->setValue(4);
    m_depthSlider->setMinimumWidth(100);
    m_depthValueLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, content);
    m_depthValueLabel->setWordWrap(false);
    m_formatLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_formatLabel->setWordWrap(false);
    m_formatCombo = new ElaComboBox(content);
    m_formatCombo->setObjectName("treeFormat");
    m_formatCombo->addItems({QString(), QString(), QString()});
    m_formatCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_formatCombo->setMinimumContentsLength(12);
    auto* mainOptions = new QHBoxLayout;
    mainOptions->setSpacing(8);
    mainOptions->addWidget(m_depthLabel);
    mainOptions->addWidget(m_depthSlider, 1);
    mainOptions->addWidget(m_depthValueLabel);
    mainOptions->addSpacing(8);
    mainOptions->addWidget(m_formatLabel);
    mainOptions->addWidget(m_formatCombo, 1);
    m_frame->body()->addLayout(mainOptions);

    m_more = new ui::MoreOptions(content);
    auto* moreRows = new QVBoxLayout(m_more->box());
    moreRows->setContentsMargins(0, 0, 0, 0);
    moreRows->setSpacing(8);
    auto* switches = new ui::WrapLayout(16, 4);
    const auto option = [this, switches](const bool checked) {
        auto* box = new ElaCheckBox(m_more->box());
        box->setChecked(checked);
        switches->addWidget(box);
        connect(box, &ElaCheckBox::toggled, this, &TreePage::refreshOptions);
        return box;
    };
    m_chkIgnoreCommon = option(true);
    m_chkGitignore = option(true);
    m_chkDirsOnly = option(false);
    m_chkShowSize = option(true);
    m_chkShowIcons = option(false);
    m_chkShowHidden = option(false);
    moreRows->addLayout(switches);
    m_customFilterLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_more->box());
    moreRows->addWidget(m_customFilterLabel);
    m_customExcludeEdit = new ElaLineEdit(m_more->box());
    m_customIncludeEdit = new ElaLineEdit(m_more->box());
    auto* filters = new QHBoxLayout;
    filters->setSpacing(8);
    filters->addWidget(m_customExcludeEdit);
    filters->addWidget(m_customIncludeEdit);
    moreRows->addLayout(filters);
    m_frame->body()->addWidget(m_more);

    m_resultPane = ui::makePane(content);
    m_copyBtn = ui::flatButton(m_resultPane.widget, "treeCopy", ElaIconType::Copy);
    m_saveBtn = ui::flatButton(m_resultPane.widget, "treeExport", ElaIconType::FloppyDisk);
    m_clearBtn = ui::flatButton(m_resultPane.widget, "treeClear");
    for (auto* button : {m_copyBtn, m_saveBtn, m_clearBtn}) m_resultPane.header->addWidget(button);
    m_resultText = new ElaPlainTextEdit(m_resultPane.widget);
    m_resultText->setObjectName("treeResultText");
    m_resultText->setReadOnly(true);
    m_resultText->setMinimumHeight(180);
    m_resultText->setFont(ui::monoFont(ui::kBodySize));
    m_resultText->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_resultPane.body->addWidget(m_resultText, 1);
    m_frame->body()->addWidget(m_resultPane.widget, 1);

    m_cancelBtn = ui::flatButton(this, "treeCancel", ElaIconType::None, ui::FlatKind::Outline);
    m_generateBtn = new ElaPushButton(this);
    m_generateBtn->setObjectName("treeGenerate");
    ui::primaryButton(m_generateBtn);
    m_frame->addFooterButton(m_cancelBtn);
    m_frame->addFooterButton(m_generateBtn);

    m_rescan.setSingleShot(true);
    m_rescan.setInterval(300);
    connect(&m_rescan, &QTimer::timeout, this, &TreePage::onGenerateTree);
    connect(m_depthSlider, &ElaSlider::valueChanged, this, &TreePage::refreshOptions);
    connect(m_formatCombo, &ElaComboBox::currentIndexChanged, this, &TreePage::refreshOptions);
    connect(m_customExcludeEdit, &ElaLineEdit::textChanged, this, &TreePage::refreshOptions);
    connect(m_customIncludeEdit, &ElaLineEdit::textChanged, this, &TreePage::refreshOptions);
    connect(m_pathEdit, &ElaLineEdit::returnPressed, this, &TreePage::onGenerateTree);
    connect(m_browseBtn, &QPushButton::clicked, this, &TreePage::onBrowsePath);
    connect(m_generateBtn, &ElaPushButton::clicked, this, &TreePage::onGenerateTree);
    connect(m_cancelBtn, &QPushButton::clicked, this, &TreePage::cancelScan);
    connect(m_copyBtn, &QPushButton::clicked, this, &TreePage::onCopyResult);
    connect(m_saveBtn, &QPushButton::clicked, this, &TreePage::onSaveToFile);
    connect(m_clearBtn, &QPushButton::clicked, this, &TreePage::onClear);

    connect(&m_watcher, &QFutureWatcher<TreeResult>::finished, this, [this]() {
        if (m_submittedRevision != m_revision) {
            return;
        }
        const TreeResult res = m_watcher.result();
        m_lastResult = res;
        if (!res.success) {
            m_resultText->clear();
            m_hasResult = false;
            m_statsState = StatsState::Error;
            m_lastErrorMessage = res.errorMessage;
            updateStatsLabel();
            return;
        }

        m_hasResult = true;
        m_resultText->setPlainText(res.renderedText);
        m_statsState = StatsState::Ready;
        m_lastErrorMessage.clear();
        updateStatsLabel();
    });

    retranslate();
}

TreePage::~TreePage()
{
    if (m_cancelToken) {
        m_cancelToken->store(true);
    }
    m_watcher.disconnect(this);
    if (m_watcher.isRunning()) {
        m_watcher.waitForFinished();
    }
}

void TreePage::refreshOptions()
{
    const int depth = m_depthSlider->value();
    m_depthValueLabel->setText(depth == 0 ? tr("Unlimited") : tr("%1 levels").arg(depth));
    m_more->setModified(!m_chkIgnoreCommon->isChecked() || !m_chkGitignore->isChecked() || m_chkDirsOnly->isChecked() || !m_chkShowSize->isChecked()
                        || m_chkShowIcons->isChecked() || m_chkShowHidden->isChecked() || !m_customExcludeEdit->text().isEmpty()
                        || !m_customIncludeEdit->text().isEmpty());
    if (m_hasResult || m_statsState == StatsState::Scanning) m_rescan.start();
}

void TreePage::refreshButtons()
{
    const bool scanning = m_statsState == StatsState::Scanning;
    m_generateBtn->setVisible(!scanning);
    m_cancelBtn->setVisible(scanning);
    m_copyBtn->setVisible(m_hasResult);
    m_saveBtn->setVisible(m_hasResult);
    m_clearBtn->setVisible(m_hasResult);
}

void TreePage::cancelScan()
{
    if (m_cancelToken) m_cancelToken->store(true);
    ++m_revision;
    m_rescan.stop();
    m_resultText->clear();
    m_statsState = StatsState::Cancelled;
    updateStatsLabel();
}

void TreePage::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void TreePage::dropEvent(QDropEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        QString localPath = event->mimeData()->urls().first().toLocalFile();
        const QFileInfo fi(localPath);
        if (!fi.isSymLink() && !fi.isJunction() && fi.isDir()) {
            m_pathEdit->setText(localPath);
            onGenerateTree();
            event->acceptProposedAction();
        }
    }
}

void TreePage::onBrowsePath()
{
    QString dir = QFileDialog::getExistingDirectory(this, tr("Select Folder"), m_pathEdit->text());
    if (!dir.isEmpty()) {
        m_pathEdit->setText(dir);
        onGenerateTree();
    }
}

TreeOptions TreePage::buildOptions() const
{
    TreeOptions opt;
    opt.maxDepth = m_depthSlider->value();
    opt.ignoreCommon = m_chkIgnoreCommon->isChecked();
    opt.useGitignore = m_chkGitignore->isChecked();
    opt.directoriesOnly = m_chkDirsOnly->isChecked();
    opt.showHidden = m_chkShowHidden->isChecked();
    opt.showSize = m_chkShowSize->isChecked();
    opt.showIcons = m_chkShowIcons->isChecked();

    int fmtIdx = m_formatCombo->currentIndex();
    if (fmtIdx == 1) {
        opt.format = TreeFormat::MarkdownList;
    } else if (fmtIdx == 2) {
        opt.format = TreeFormat::JsonTree;
    } else {
        opt.format = TreeFormat::AsciiTree;
    }

    if (!m_customExcludeEdit->text().trimmed().isEmpty()) {
        opt.customExcludePatterns = m_customExcludeEdit->text().split(';', Qt::SkipEmptyParts);
    }
    if (!m_customIncludeEdit->text().trimmed().isEmpty()) {
        opt.customIncludePatterns = m_customIncludeEdit->text().split(';', Qt::SkipEmptyParts);
    }
    return opt;
}

void TreePage::onGenerateTree()
{
    m_rescan.stop();
    if (m_cancelToken) {
        m_cancelToken->store(true);
    }
    ++m_revision;

    QString path = m_pathEdit->text().trimmed();
    if (path.isEmpty()) {
        m_resultText->clear();
        m_hasResult = false;
        m_statsState = StatsState::SelectFolder;
        updateStatsLabel();
        return;
    }

    m_hasResult = false;
    m_statsState = StatsState::Scanning;
    updateStatsLabel();

    const TreeOptions opt = buildOptions();
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_submittedRevision = m_revision;
    const auto token = m_cancelToken;
    m_watcher.setFuture(QtConcurrent::run([path, opt, token]() {
        return TreeEngine::generate(path, opt, token);
    }));
}

void TreePage::onCopyResult()
{
    if (!m_hasResult) return;
    m_frame->copy(m_resultText->toPlainText());
}

void TreePage::onSaveToFile()
{
    if (!m_hasResult) return;
    QString text = m_resultText->toPlainText();
    if (text.isEmpty()) return;

    QString defaultFilter;
    if (m_formatCombo->currentIndex() == 1) {
        defaultFilter = tr("Markdown files (*.md)");
    } else if (m_formatCombo->currentIndex() == 2) {
        defaultFilter = tr("JSON files (*.json)");
    } else {
        defaultFilter = tr("Text files (*.txt)");
    }

    QString savePath = QFileDialog::getSaveFileName(
        this,
        tr("Save Directory Tree"),
        QString(),
        tr("Text files (*.txt);;Markdown files (*.md);;JSON files (*.json);;All files (*.*)"),
        &defaultFilter,
        QFileDialog::DontConfirmOverwrite
    );

    if (!savePath.isEmpty()) {
        QFile file(savePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Text)) {
            m_statsState = StatsState::ExportOpenError;
            m_lastErrorMessage = file.errorString();
            updateStatsLabel();
            return;
        }
        QTextStream out(&file);
        out << text;
        out.flush();
        const bool ok = (out.status() == QTextStream::Ok && file.flush() && file.error() == QFileDevice::NoError);
        file.close();
        if (!ok || file.error() != QFileDevice::NoError) {
            m_lastErrorMessage = file.errorString();
            file.remove();
            m_statsState = StatsState::ExportWriteError;
            updateStatsLabel();
            return;
        }
        m_statsState = StatsState::Exported;
        m_lastErrorMessage = QDir::toNativeSeparators(savePath);
        updateStatsLabel();
    }
}

void TreePage::onClear()
{
    if (m_cancelToken) {
        m_cancelToken->store(true);
    }
    ++m_revision;
    m_rescan.stop();
    m_hasResult = false;
    m_pathEdit->clear();
    m_resultText->clear();
    m_lastResult = {};
    m_lastErrorMessage.clear();
    m_statsState = StatsState::Empty;
    updateStatsLabel();
}

void TreePage::updateStatsLabel()
{
    refreshButtons();
    switch (m_statsState) {
    case StatsState::Empty:
        m_frame->setStatus({});
        break;
    case StatsState::SelectFolder:
        m_frame->setStatus(tr("Select a folder to generate its tree."));
        break;
    case StatsState::Scanning:
        m_frame->setStatus(tr("Scanning folder…"));
        break;
    case StatsState::Error:
        m_frame->setStatus(tr("Could not generate the tree: %1").arg(m_lastErrorMessage), ui::Tone::Danger);
        break;
    case StatsState::Ready:
        if (m_lastResult.truncated) {
            m_frame->setStatus(tr("%1 folders · %2 files · %3 (truncated at entry limit)")
                .arg(m_lastResult.dirCount)
                .arg(m_lastResult.fileCount)
                .arg(TreeEngine::formatSize(m_lastResult.totalSize)), ui::Tone::Danger);
        } else {
            m_frame->setStatus(tr("%1 folders · %2 files · %3")
                .arg(m_lastResult.dirCount)
                .arg(m_lastResult.fileCount)
                .arg(TreeEngine::formatSize(m_lastResult.totalSize)));
        }
        break;
    case StatsState::Cancelled:
        m_frame->setStatus(tr("Scan cancelled."));
        break;
    case StatsState::Exported:
        m_frame->setStatus(tr("Saved to %1").arg(m_lastErrorMessage), ui::Tone::Success);
        break;
    case StatsState::ExportOpenError:
        m_frame->setStatus(tr("Failed to open file for export: %1").arg(m_lastErrorMessage), ui::Tone::Danger);
        break;
    case StatsState::ExportWriteError:
        m_frame->setStatus(tr("Failed to write export file: %1").arg(m_lastErrorMessage), ui::Tone::Danger);
        break;
    }
}

void TreePage::retranslate()
{
    m_frame->setTitle(tr("Directory Tree"), tr("Lists a folder as a text tree, Markdown list or JSON for a readme or a message. A folder can also be dropped on this page. Filters accept several patterns separated with semicolons."));
    m_resultPane.title->setText(tr("Result"));
    m_cancelBtn->setText(tr("Cancel"));
    m_pathLabel->setText(tr("Folder"));
    m_depthLabel->setText(tr("Scan depth"));
    m_formatLabel->setText(tr("Output format"));
    m_customFilterLabel->setText(tr("Filters (separate with semicolons)"));
    m_pathEdit->setPlaceholderText(tr("Select or drop a folder"));
    m_formatCombo->setItemText(0, tr("ASCII tree (Markdown)"));
    m_formatCombo->setItemText(1, tr("Markdown list"));
    m_formatCombo->setItemText(2, tr("JSON tree"));
    m_customExcludeEdit->setPlaceholderText(tr("Exclude patterns, e.g. *.log; *.tmp"));
    m_customIncludeEdit->setPlaceholderText(tr("Include only, e.g. *.cpp; *.h"));

    m_chkIgnoreCommon->setText(tr("Skip common build folders"));
    m_chkGitignore->setText(tr("Respect .gitignore"));
    m_chkDirsOnly->setText(tr("Folders only"));
    m_chkShowSize->setText(tr("File sizes"));
    m_chkShowIcons->setText(tr("Use emoji icons"));
    m_chkShowHidden->setText(tr("Hidden files"));

    m_browseBtn->setText(tr("Browse…"));
    ui::setButtonText(m_generateBtn, tr("Generate"));
    m_copyBtn->setText(tr("Copy"));
    m_saveBtn->setText(tr("Export…"));
    m_clearBtn->setText(tr("Clear"));

    refreshOptions();
    updateStatsLabel();
}

} // namespace tree_generator
