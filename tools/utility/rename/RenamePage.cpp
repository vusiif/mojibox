#include "RenamePage.h"
#include "RenameEngine.h"
#include "UiTheme.h"
#include "WrapLayout.h"
#include "fun_progress/FunProgressBar.h"

#include <ElaCheckBox.h>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>

#include <QColor>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QItemSelectionModel>
#include <QAction>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <utility>

namespace batch_rename {

namespace {

// Table columns.
enum Column { OriginalName, NewName, State, ColumnCount };

constexpr int kMaxCollectedFiles = 10000;
// The preview looks at every file on the disk. Up to this many it is done at once.
constexpr qsizetype kInstantPreviewFiles = 300;

QString normalizeRenamePath(const QString& path) {
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QString renamePathKey(const QString& normalizedPath) {
#ifdef Q_OS_WIN
    return normalizedPath.toCaseFolded();
#else
    return normalizedPath;
#endif
}

void collectFilesFromDirectory(const QString& rootDir,
                               QStringList& outPaths,
                               int maxCount,
                               const std::atomic_bool* cancel = nullptr) {
    if (cancel && cancel->load(std::memory_order_relaxed)) {
        return;
    }
    const QFileInfo rootInfo(rootDir);
    if (!rootInfo.exists() || !rootInfo.isDir() || rootInfo.isSymLink() || rootInfo.isJunction()) {
        return;
    }

    QSet<QString> visitedDirs;
    QStringList queue;
    const QString rootCanon = rootInfo.canonicalFilePath();
    if (!rootCanon.isEmpty()) {
        visitedDirs.insert(renamePathKey(rootCanon));
    }
    queue.append(rootInfo.absoluteFilePath());

    for (qsizetype q = 0; q < queue.size() && outPaths.size() < maxCount; ++q) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            return;
        }
        const QDir dir(queue[q]);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
            QDir::DirsFirst | QDir::Name);
        for (const QFileInfo& info : entries) {
            if (outPaths.size() >= maxCount || (cancel && cancel->load(std::memory_order_relaxed))) {
                return;
            }
            if (info.isSymLink() || info.isJunction()) {
                continue;
            }
            if (info.isDir()) {
                const QString canon = info.canonicalFilePath();
                const QString key = renamePathKey(canon.isEmpty() ? info.absoluteFilePath() : canon);
                if (!visitedDirs.contains(key)) {
                    visitedDirs.insert(key);
                    queue.append(info.absoluteFilePath());
                }
            } else if (info.isFile()) {
                outPaths.append(info.absoluteFilePath());
            }
        }
    }
}

void applyStatusForeground(QTableWidgetItem* item, RenameItemStatus status) {
    if (!item) return;
    const auto pal = ui::activePalette();
    switch (status) {
    case RenameItemStatus::Conflict:
    case RenameItemStatus::InvalidChars:
    case RenameItemStatus::Error:
        item->setForeground(QBrush(pal.danger));
        break;
    case RenameItemStatus::Success:
        item->setForeground(QBrush(pal.success));
        break;
    case RenameItemStatus::Reverted:
        item->setForeground(QBrush(pal.primary));
        break;
    case RenameItemStatus::Ready:
    default:
        item->setData(Qt::ForegroundRole, QVariant());
        break;
    }
}

} // namespace

RenamePage::RenamePage(QWidget* parent)
    : ToolPage(parent) {
    setObjectName("batchRenamePage");
    setAcceptDrops(true);
    setupUi();

    m_scanWatcher = new QFutureWatcher<ScanOutcome>(this);
    connect(m_scanWatcher, &QFutureWatcher<ScanOutcome>::finished, this, [this] {
        const bool cancelled = m_cancelToken && m_cancelToken->load(std::memory_order_relaxed);
        const ScanOutcome found = m_scanWatcher->result();
        m_cancelToken.reset();
        setBusy(false);
        if (cancelled) {
            refreshPreview({tr("Folder scan cancelled.")});
            return;
        }
        if (!found.files.isEmpty()) {
            addFilesToList(found.files, found.truncated);
        } else {
            refreshPreview();
        }
    });

    m_execWatcher = new QFutureWatcher<ExecutionOutcome>(this);
    connect(m_execWatcher, &QFutureWatcher<ExecutionOutcome>::finished, this, [this] {
        const ExecutionOutcome outcome = m_execWatcher->result();
        m_cancelToken.reset();
        m_previewItems = outcome.items;
        const auto& result = outcome.result;
        m_lastHistory = result.history;

        QStringList newPaths;
        newPaths.reserve(m_previewItems.size());
        for (const auto& item : m_previewItems) {
            newPaths.append(item.originalPath);
        }
        m_filePaths = newPaths;

        setBusy(false);
        updateTableDisplay();
        m_executeBtn->setEnabled(false);

        if (result.cancelled) {
            m_frame->setStatus(tr("Batch rename cancelled. Completed items were rolled back where possible."),
                               m_lastHistory.isEmpty() ? ui::Tone::Secondary : ui::Tone::Danger);
        } else if (result.failCount == 0) {
            m_frame->setStatus(tr("Renamed %1 file(s)").arg(m_lastHistory.size()), ui::Tone::Success);
        } else {
            m_frame->setStatus(tr("Renamed %1 of %2 file(s)").arg(result.successCount).arg(result.totalCount),
                               ui::Tone::Danger);
        }
        if (result.leftTemporary > 0) {
            m_frame->setStatus(tr("%1 file(s) could get neither the new nor the old name and are now called .tmp_rename_... in their folder. Close programs that use them, then choose Undo Rename.")
                                   .arg(result.leftTemporary), ui::Tone::Danger);
        }
    });

    m_undoWatcher = new QFutureWatcher<RenameRollbackResult>(this);
    connect(m_undoWatcher, &QFutureWatcher<RenameRollbackResult>::finished, this, &RenamePage::finishUndo);

    m_previewTimer = new QTimer(this);
    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(200);
    connect(m_previewTimer, &QTimer::timeout, this, &RenamePage::startPreview);
    m_previewWatcher = new QFutureWatcher<PreviewOutcome>(this);
    connect(m_previewWatcher, &QFutureWatcher<PreviewOutcome>::finished, this, [this] {
        if (!m_previewPending) return;
        auto outcome = m_previewWatcher->result();
        if (outcome.revision != m_previewRevision) {
            if (!m_previewTimer->isActive()) startPreview();
            return;
        }
        if (m_busy) return;  // whatever is running refreshes the preview at its end
        m_previewPending = false;
        m_previewItems = std::move(outcome.items);
        updateTableDisplay();
    });

    ui::onThemeChanged(this, [this] { refreshTableColors(); });
    retranslate();
}

RenamePage::~RenamePage() {
    if (m_cancelToken) {
        m_cancelToken->store(true, std::memory_order_relaxed);
    }
    if (m_scanWatcher) {
        m_scanWatcher->disconnect(this);
        if (m_scanWatcher->isRunning()) {
            m_scanWatcher->waitForFinished();
        }
    }
    if (m_execWatcher) {
        m_execWatcher->disconnect(this);
        if (m_execWatcher->isRunning()) {
            m_execWatcher->waitForFinished();
        }
    }
    m_previewWatcher->disconnect(this);
    m_previewWatcher->waitForFinished();
    m_undoWatcher->disconnect(this);
    m_undoWatcher->waitForFinished();
}

QList<ToolPage::Unfinished> RenamePage::unfinished() const {
    if (m_undoWatcher->isRunning()) return {{tr("The original names are still being restored. Closing waits until that is done."), true}};
    if (m_execWatcher->isRunning())
        return {{tr("Files are still being renamed. They will all get either their new or their old names, and you can no longer undo it."), true}};
    return {};
}

void RenamePage::setupUi() {
    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();

    m_rules = new ui::Segmented(this);
    m_rules->setObjectName("renameRules");
    for (const auto* name : {"renameRuleReplace", "renameRuleInsert", "renameRuleNumber", "renameRuleCase"}) m_rules->add(name);
    m_frame->setMode(m_rules);

    m_addBtn = ui::flatButton(this, "renameAdd", ElaIconType::Plus, ui::FlatKind::Outline);
    auto* addMenu = ui::themedMenu(m_addBtn);
    m_addFilesAction = addMenu->addAction({}, this, &RenamePage::onAddFilesClicked);
    m_addFolderAction = addMenu->addAction({}, this, &RenamePage::onAddFolderClicked);
    m_addBtn->setMenu(addMenu);
    m_frame->addAction(m_addBtn);

    m_more = new ui::MoreOptions(content);
    auto* moreLayout = new QVBoxLayout(m_more->box());
    moreLayout->setContentsMargins(22, 0, 0, 0);
    const auto addOptions = [&] {
        auto* row = new QWidget(m_more->box());
        moreLayout->addWidget(row);
        m_optionRows.append(row);
        return row;
    };
    const auto addRule = [&] {
        auto* row = new QWidget(content);
        m_frame->body()->addWidget(row);
        m_ruleRows.append(row);
        return row;
    };
    const auto numberLabel = [this](QWidget* parent) {
        auto* label = ui::label({}, ui::kBodySize, ui::Tone::Secondary, parent);
        label->setWordWrap(false);
        m_numberLabels.append(label);
        return label;
    };

    // Replace & Regex
    auto* replaceRow = addRule();
    auto* replaceLayout = new QHBoxLayout(replaceRow);
    replaceLayout->setContentsMargins(0, 0, 0, 0);
    m_findEdit = new ElaLineEdit(replaceRow);
    m_findEdit->setObjectName("renameFind");
    m_replaceEdit = new ElaLineEdit(replaceRow);
    m_replaceEdit->setObjectName("renameReplace");
    // Ela finds its text inset by the default object name, which these no longer have.
    for (auto* edit : {m_findEdit, m_replaceEdit}) edit->setTextMargins(10, 0, 0, 0);
    m_regexCheck = new ElaCheckBox(replaceRow);
    replaceLayout->addWidget(m_findEdit, 1);
    replaceLayout->addWidget(m_replaceEdit, 1);
    replaceLayout->addWidget(m_regexCheck);
    auto* replaceOptions = addOptions();
    auto* replaceOptionsLayout = new ui::WrapLayout(16, 8);
    replaceOptions->setLayout(replaceOptionsLayout);
    m_caseSensitiveCheck = new ElaCheckBox(replaceOptions);
    m_applyExtCheck = new ElaCheckBox(replaceOptions);
    replaceOptionsLayout->addWidget(m_caseSensitiveCheck);
    replaceOptionsLayout->addWidget(m_applyExtCheck);

    // Insert
    auto* insertRow = addRule();
    auto* insertLayout = new QHBoxLayout(insertRow);
    insertLayout->setContentsMargins(0, 0, 0, 0);
    m_prefixEdit = new ElaLineEdit(insertRow);
    m_suffixEdit = new ElaLineEdit(insertRow);
    insertLayout->addWidget(m_prefixEdit, 1);
    insertLayout->addWidget(m_suffixEdit, 1);
    addOptions();

    // Numbering
    auto* numberRow = addRule();
    auto* numberLayout = new ui::WrapLayout(16, 8);
    numberRow->setLayout(numberLayout);
    m_startSpinBox = new ElaSpinBox(numberRow);
    m_startSpinBox->setRange(0, 999999);
    m_startSpinBox->setValue(1);
    m_digitsSpinBox = new ElaSpinBox(numberRow);
    m_digitsSpinBox->setRange(1, 10);
    m_digitsSpinBox->setValue(3);
    m_numberPosCombo = new ElaComboBox(numberRow);
    m_numberPosCombo->addItems({{}, {}, {}});
    numberLayout->addGroup({numberLabel(numberRow), m_startSpinBox});
    numberLayout->addGroup({numberLabel(numberRow), m_digitsSpinBox});
    numberLayout->addWidget(m_numberPosCombo);
    auto* numberOptions = addOptions();
    auto* numberOptionsLayout = new ui::WrapLayout(16, 8);
    numberOptions->setLayout(numberOptionsLayout);
    m_stepSpinBox = new ElaSpinBox(numberOptions);
    m_stepSpinBox->setRange(1, 1000);
    m_stepSpinBox->setValue(1);
    m_numberSeparatorEdit = new ElaLineEdit(numberOptions);
    m_numberSeparatorEdit->setText("_");
    m_numberSeparatorEdit->setFixedWidth(80);
    numberOptionsLayout->addGroup({numberLabel(numberOptions), m_stepSpinBox});
    numberOptionsLayout->addGroup({numberLabel(numberOptions), m_numberSeparatorEdit});

    // Change Case
    auto* caseRow = addRule();
    auto* caseLayout = new ui::WrapLayout(16, 8);
    caseRow->setLayout(caseLayout);
    m_caseTypeCombo = new ElaComboBox(caseRow);
    m_caseTypeCombo->addItems({{}, {}, {}, {}, {}, {}});
    caseLayout->addWidget(m_caseTypeCombo);
    auto* caseOptions = addOptions();
    auto* caseOptionsLayout = new ui::WrapLayout(16, 8);
    caseOptions->setLayout(caseOptionsLayout);
    m_caseScopeCombo = new ElaComboBox(caseOptions);
    m_caseScopeCombo->addItems({{}, {}, {}});
    caseOptionsLayout->addWidget(m_caseScopeCombo);
    for (auto* combo : {m_numberPosCombo, m_caseTypeCombo, m_caseScopeCombo}) combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);

    m_frame->body()->addWidget(m_more);

    // File list
    m_list = ui::makePane(content);
    m_moveUpBtn = ui::flatButton(m_list.widget, "renameUp", ElaIconType::ArrowUp);
    m_moveDownBtn = ui::flatButton(m_list.widget, "renameDown", ElaIconType::ArrowDown);
    m_removeSelectedBtn = ui::flatButton(m_list.widget, "renameRemove");
    m_clearBtn = ui::flatButton(m_list.widget, "renameClear");
    for (auto* button : {m_moveUpBtn, m_moveDownBtn, m_removeSelectedBtn, m_clearBtn}) m_list.header->addWidget(button);

    m_dropZone = new QFrame(m_list.widget);
    m_dropZone->setObjectName("renameDropZone");
    m_dropZone->setProperty("tbDropZone", true);
    m_dropZone->setMinimumHeight(120);
    auto* dropLayout = new QVBoxLayout(m_dropZone);
    dropLayout->setSpacing(12);
    m_dropLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_dropZone);
    m_dropLabel->setAlignment(Qt::AlignCenter);
    m_chooseBtn = ui::flatButton(m_dropZone, "renameChoose", ElaIconType::FolderOpen, ui::FlatKind::Outline);
    dropLayout->addStretch();
    dropLayout->addWidget(m_dropLabel);
    dropLayout->addWidget(m_chooseBtn, 0, Qt::AlignHCenter);
    dropLayout->addStretch();
    m_list.body->addWidget(m_dropZone, 1);

    m_previewTable = new QTableWidget(m_list.widget);
    m_previewTable->setObjectName("renamePreview");
    m_previewTable->setColumnCount(ColumnCount);
    ui::styleTableWidget(m_previewTable);
    m_previewTable->setShowGrid(false);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_previewTable->horizontalHeader()->setSectionResizeMode(OriginalName, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(NewName, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(State, QHeaderView::ResizeToContents);
    m_previewTable->setTextElideMode(Qt::ElideMiddle);
    m_previewTable->setMinimumHeight(160);
    m_list.body->addWidget(m_previewTable, 1);
    m_frame->body()->addWidget(m_list.widget, 1);

    // Footer
    m_progressBar = new ui::FunProgressBar(this);
    m_progressBar->setObjectName(QStringLiteral("renameProgress"));
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    m_frame->addProgress(m_progressBar);
    m_undoBtn = ui::flatButton(this, "renameUndo", ElaIconType::RotateLeft, ui::FlatKind::Outline);
    m_undoBtn->hide();
    m_cancelBtn = new ElaPushButton(this);
    m_cancelBtn->setObjectName("renameCancel");
    m_cancelBtn->hide();
    m_executeBtn = new ElaPushButton(this);
    m_executeBtn->setObjectName("renameExecute");
    m_executeBtn->setEnabled(false);
    ui::primaryButton(m_executeBtn);
    m_frame->addFooterButton(m_undoBtn);
    m_frame->addFooterButton(m_cancelBtn);
    m_frame->addFooterButton(m_executeBtn);

    // Signal connections
    m_rules->onChanged = [this](int) { showRule(); refreshPreview(); };
    connect(m_previewTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &RenamePage::updateFileActions);
    for (auto* edit : {m_findEdit, m_replaceEdit, m_prefixEdit, m_suffixEdit, m_numberSeparatorEdit})
        connect(edit, &ElaLineEdit::textChanged, this, &RenamePage::onRuleChanged);
    for (auto* check : {m_caseSensitiveCheck, m_regexCheck, m_applyExtCheck})
        connect(check, &ElaCheckBox::toggled, this, &RenamePage::onRuleChanged);
    for (auto* spin : {m_startSpinBox, m_stepSpinBox, m_digitsSpinBox})
        connect(spin, &ElaSpinBox::valueChanged, this, &RenamePage::onRuleChanged);
    for (auto* combo : {m_numberPosCombo, m_caseTypeCombo, m_caseScopeCombo})
        connect(combo, &ElaComboBox::currentIndexChanged, this, &RenamePage::onRuleChanged);

    connect(m_chooseBtn, &QPushButton::clicked, this, &RenamePage::onAddFilesClicked);
    connect(m_clearBtn, &QPushButton::clicked, this, &RenamePage::onClearClicked);
    connect(m_removeSelectedBtn, &QPushButton::clicked, this, &RenamePage::onRemoveSelectedClicked);
    connect(m_moveUpBtn, &QPushButton::clicked, this, &RenamePage::onMoveUpClicked);
    connect(m_moveDownBtn, &QPushButton::clicked, this, &RenamePage::onMoveDownClicked);
    connect(m_executeBtn, &ElaPushButton::clicked, this, &RenamePage::onExecuteClicked);
    connect(m_cancelBtn, &ElaPushButton::clicked, this, &RenamePage::onCancelClicked);
    connect(m_undoBtn, &QPushButton::clicked, this, &RenamePage::onUndoClicked);
    showRule();
}

void RenamePage::showRule() {
    const int rule = m_rules->current();
    for (int i = 0; i < m_ruleRows.size(); ++i) {
        m_ruleRows[i]->setVisible(i == rule);
        m_optionRows[i]->setVisible(i == rule);
    }
    // Adding text before or after a name has no further options.
    m_more->setVisible(m_optionRows[rule]->layout() != nullptr);
    updateOptionsHint();
}

void RenamePage::updateOptionsHint() {
    const bool modified[] = {
        m_caseSensitiveCheck->isChecked() || m_applyExtCheck->isChecked(),
        false,
        m_stepSpinBox->value() != 1 || m_numberSeparatorEdit->text() != QLatin1String("_"),
        m_caseScopeCombo->currentIndex() > 0
    };
    m_more->setModified(modified[m_rules->current()]);
}

void RenamePage::retranslate() {
    m_frame->setTitle(tr("Batch Rename"), tr("Replace text, add numbering, or change case. Preview the new names before applying."));
    m_rules->setText(0, tr("Find & replace").replace("&", "&&"));
    m_rules->setText(1, tr("Add text"));
    m_rules->setText(2, tr("Numbering"));
    m_rules->setText(3, tr("Change Case"));

    const auto name = [](ElaLineEdit* edit, const QString& text) {
        edit->setPlaceholderText(text);
        edit->setAccessibleName(text);
        edit->setToolTip(text);
    };
    name(m_findEdit, tr("Find"));
    name(m_replaceEdit, tr("Replace with"));
    name(m_prefixEdit, tr("Add in front"));
    name(m_suffixEdit, tr("Add at the end"));
    m_regexCheck->setText(tr("Regex"));
    m_regexCheck->setToolTip(tr("Use regular expression (supports $1, $2)"));
    m_caseSensitiveCheck->setText(tr("Case sensitive"));
    m_applyExtCheck->setText(tr("Apply to extension"));

    const QStringList labels{tr("Start at"), tr("Digits"), tr("Step"), tr("Separator")};
    for (int i = 0; i < m_numberLabels.size(); ++i) m_numberLabels[i]->setText(labels[i]);
    const auto items = [](ElaComboBox* combo, const QStringList& texts) {
        const QSignalBlocker blocker(combo);
        for (int i = 0; i < texts.size(); ++i) combo->setItemText(i, texts[i]);
    };
    items(m_numberPosCombo, {tr("Prefix (e.g. 001_name)"), tr("Suffix (e.g. name_001)"), tr("Replace Name (e.g. 001)")});
    items(m_caseTypeCombo, {
        tr("lowercase (e.g. hello world)"),
        tr("UPPERCASE (e.g. HELLO WORLD)"),
        tr("Title Case (e.g. Hello World)"),
        tr("camelCase (e.g. helloWorld)"),
        tr("snake_case (e.g. hello_world)"),
        tr("kebab-case (e.g. hello-world)")
    });
    items(m_caseScopeCombo, {
        tr("File Name Only (preserve extension)"),
        tr("Extension Only"),
        tr("Full Name (including extension)")
    });

    m_addBtn->setText(tr("Add"));
    m_addFilesAction->setText(tr("Add Files..."));
    m_addFolderAction->setText(tr("Add Folder..."));
    m_dropLabel->setText(tr("Drop files or folders here"));
    m_chooseBtn->setText(tr("Choose files..."));
    m_removeSelectedBtn->setText(tr("Remove"));
    const auto iconOnly = [](QPushButton* button, const QString& text) {
        button->setToolTip(text);
        button->setAccessibleName(text);
    };
    iconOnly(m_moveUpBtn, tr("Move Up"));
    iconOnly(m_moveDownBtn, tr("Move Down"));
    m_clearBtn->setText(tr("Clear All"));
    ui::setButtonText(m_cancelBtn, tr("Cancel"));
    m_undoBtn->setText(tr("Undo Rename"));
    m_previewTable->setHorizontalHeaderLabels({tr("Original Name"), tr("New Name"), tr("Status")});

    // While a batch runs its files are changing; the finished batch redraws the table.
    if (!m_busy) refreshPreview();
}

RenameRule RenamePage::currentRule() const {
    RenameRule rule;
    const int currentTab = m_rules->current();

    if (currentTab == 0) {
        rule.mode = m_regexCheck->isChecked() ? RenameMode::Regex : RenameMode::Replace;
        rule.findText = m_findEdit->text();
        rule.replaceText = m_replaceEdit->text();
        rule.caseSensitive = m_caseSensitiveCheck->isChecked();
        rule.isRegex = m_regexCheck->isChecked();
        rule.applyToExtension = m_applyExtCheck->isChecked();
    } else if (currentTab == 1) {
        rule.mode = RenameMode::Insert;
        rule.prefix = m_prefixEdit->text();
        rule.suffix = m_suffixEdit->text();
    } else if (currentTab == 2) {
        rule.mode = RenameMode::Numbering;
        rule.startNumber = m_startSpinBox->value();
        rule.step = m_stepSpinBox->value();
        rule.paddingDigits = m_digitsSpinBox->value();
        rule.numberPosition = static_cast<NumberPosition>(m_numberPosCombo->currentIndex());
        rule.separator = m_numberSeparatorEdit->text();
    } else if (currentTab == 3) {
        rule.mode = RenameMode::ChangeCase;
        rule.caseTransform = static_cast<CaseTransformType>(m_caseTypeCombo->currentIndex());
        rule.caseScope = static_cast<CaseScope>(m_caseScopeCombo->currentIndex());
    }

    return rule;
}

void RenamePage::onRuleChanged() {
    updateOptionsHint();
    refreshPreview();
}

void RenamePage::onAddFilesClicked() {
    if (m_busy) return;
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Select Files to Rename"), {}, tr("All Files (*.*)"));
    if (!files.isEmpty()) {
        addFilesToList(files);
    }
}

void RenamePage::onAddFolderClicked() {
    if (m_busy) return;
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Folder to Add"), {}, QFileDialog::ShowDirsOnly);
    if (!dir.isEmpty()) {
        startDirectoryScan({dir});
    }
}

void RenamePage::startDirectoryScan(const QStringList& dirs, const QStringList& directFiles) {
    if (m_busy || !m_scanWatcher) return;
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    const auto token = m_cancelToken;
    setBusy(true, tr("Scanning folder..."));
    m_scanWatcher->setFuture(QtConcurrent::run([dirs, directFiles, token]() {
        // One more than allowed tells whether some are left out.
        constexpr int limit = kMaxCollectedFiles + 1;
        ScanOutcome found{directFiles};
        for (const auto& dir : dirs) {
            if (found.files.size() >= limit || token->load(std::memory_order_relaxed)) {
                break;
            }
            collectFilesFromDirectory(dir, found.files, limit, token.get());
        }
        found.truncated = found.files.size() > kMaxCollectedFiles;
        if (found.truncated) found.files.resize(kMaxCollectedFiles);
        return found;
    }));
}

void RenamePage::setBusy(bool busy, const QString& statusText) {
    m_busy = busy;
    m_addBtn->setEnabled(!busy);
    m_chooseBtn->setEnabled(!busy);
    m_rules->setEnabled(!busy);
    m_more->setEnabled(!busy);
    for (auto* row : m_ruleRows) row->setEnabled(!busy);
    m_executeBtn->setVisible(!busy);
    m_cancelBtn->setVisible(busy);
    m_cancelBtn->setEnabled(busy);
    if (busy && !statusText.isEmpty()) m_frame->setStatus(statusText);
    updateFileActions();
    m_progressBar->setVisible(busy);
}

void RenamePage::onCancelClicked() {
    if (m_cancelToken) {
        m_cancelToken->store(true, std::memory_order_relaxed);
    }
    m_cancelBtn->setEnabled(false);
    m_frame->setStatus(tr("Cancelling..."));
}

void RenamePage::addFilesToList(const QStringList& paths, const bool truncated) {
    QSet<QString> seen;
    seen.reserve(m_filePaths.size() + paths.size());
    for (QString& existing : m_filePaths) {
        existing = normalizeRenamePath(existing);
        seen.insert(renamePathKey(existing));
    }

    for (const auto& path : paths) {
        const QString clean = normalizeRenamePath(path);
        const QString key = renamePathKey(clean);
        if (!seen.contains(key)) {
            seen.insert(key);
            m_filePaths.append(clean);
        }
    }
    refreshPreview(truncated ? Notice{tr("Only the first %1 files were added. Add the folders with the other files one by one.").arg(kMaxCollectedFiles), ui::Tone::Danger} : Notice{});
}

void RenamePage::onClearClicked() {
    m_filePaths.clear();
    refreshPreview();
}

void RenamePage::onRemoveSelectedClicked() {
    auto selectedItems = m_previewTable->selectionModel()->selectedRows();
    if (selectedItems.isEmpty()) return;

    // Remove in descending index order
    QList<int> rows;
    for (const auto& index : selectedItems) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());

    for (int row : rows) {
        if (row >= 0 && row < m_filePaths.size()) {
            m_filePaths.removeAt(row);
        }
    }
    refreshPreview();
}

void RenamePage::onMoveUpClicked() {
    auto selectedItems = m_previewTable->selectionModel()->selectedRows();
    if (selectedItems.size() != 1) return;

    int row = selectedItems.first().row();
    if (row > 0 && row < m_filePaths.size()) {
        m_filePaths.swapItemsAt(row, row - 1);
        refreshPreview();
        m_previewTable->selectRow(row - 1);
    }
}

void RenamePage::onMoveDownClicked() {
    auto selectedItems = m_previewTable->selectionModel()->selectedRows();
    if (selectedItems.size() != 1) return;

    int row = selectedItems.first().row();
    if (row >= 0 && row < m_filePaths.size() - 1) {
        m_filePaths.swapItemsAt(row, row + 1);
        refreshPreview();
        m_previewTable->selectRow(row + 1);
    }
}

void RenamePage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void RenamePage::dropEvent(QDropEvent* event) {
    if (m_busy) return;
    const auto urls = event->mimeData()->urls();
    QStringList directFiles;
    QStringList dirs;
    for (const auto& url : urls) {
        if (directFiles.size() > kMaxCollectedFiles) {
            break;
        }
        if (url.isLocalFile()) {
            const QString localPath = url.toLocalFile();
            const QFileInfo fi(localPath);
            if (fi.isSymLink() || fi.isJunction()) {
                continue;
            }
            if (fi.isDir()) {
                dirs.append(localPath);
            } else if (fi.isFile()) {
                directFiles.append(fi.absoluteFilePath());
            }
        }
    }
    if (!dirs.isEmpty()) {
        startDirectoryScan(dirs, directFiles);
        event->acceptProposedAction();
    } else if (!directFiles.isEmpty()) {
        const bool truncated = directFiles.size() > kMaxCollectedFiles;
        if (truncated) directFiles.resize(kMaxCollectedFiles);
        addFilesToList(directFiles, truncated);
        event->acceptProposedAction();
    }
}

void RenamePage::refreshPreview(const Notice& notice) {
    ++m_previewRevision;
    if (!notice.text.isEmpty()) m_notice = notice;
    m_previewPending = m_filePaths.size() > kInstantPreviewFiles;
    if (m_previewPending) {
        m_executeBtn->setEnabled(false);
        m_frame->setStatus(tr("Working out the new names..."));
        updateFileActions();
        m_previewTimer->start();
        return;
    }
    m_previewTimer->stop();
    m_previewItems = m_filePaths.isEmpty() ? QList<FileRenameItem>{} : RenameEngine::generatePreview(m_filePaths, currentRule());
    updateTableDisplay();
}

void RenamePage::startPreview() {
    if (m_previewWatcher->isRunning()) return;  // its end starts the next one
    m_previewWatcher->setFuture(QtConcurrent::run([revision = m_previewRevision, paths = m_filePaths, rule = currentRule()] {
        return PreviewOutcome{revision, RenameEngine::generatePreview(paths, rule)};
    }));
}

void RenamePage::updateTableDisplay() {
    m_previewTable->setRowCount(m_previewItems.size());

    int problems = 0;
    int changes = 0;
    for (int i = 0; i < m_previewItems.size(); ++i) {
        const auto& item = m_previewItems.at(i);
        auto* original = new QTableWidgetItem(item.originalName);
        original->setToolTip(ui::plainToolTip(QDir::toNativeSeparators(item.originalPath)));
        m_previewTable->setItem(i, OriginalName, original);

        const bool changed = item.newName != item.originalName;
        auto* renamed = new QTableWidgetItem(changed || item.status != RenameItemStatus::Ready ? item.newName : tr("Unchanged"));
        renamed->setToolTip(ui::plainToolTip(item.newName));
        m_previewTable->setItem(i, NewName, renamed);

        QString state;
        QString detail;
        switch (item.status) {
        case RenameItemStatus::Conflict: state = tr("Name taken"); detail = tr("Another file has or will get this name."); break;
        case RenameItemStatus::InvalidChars: state = tr("Invalid name"); detail = tr("Windows does not allow this file name."); break;
        case RenameItemStatus::Error: state = tr("Failed"); detail = tr("Error: %1").arg(item.statusMessage); break;
        case RenameItemStatus::Success: state = tr("Done"); break;
        case RenameItemStatus::Reverted: state = tr("Reverted"); break;
        default: if (changed) ++changes; break;
        }
        if (!detail.isEmpty()) ++problems;
        auto* status = new QTableWidgetItem(state);
        status->setToolTip(ui::plainToolTip(detail));
        m_previewTable->setItem(i, State, status);
    }
    refreshTableColors();

    const bool empty = m_previewItems.isEmpty();
    m_dropZone->setVisible(empty);
    m_previewTable->setVisible(!empty);
    m_list.title->setText(empty ? tr("Files") : tr("%1 file(s)").arg(m_previewItems.size()));
    const bool canExecute = problems == 0 && changes > 0;
    m_executeBtn->setEnabled(canExecute);
    ui::setButtonText(m_executeBtn, canExecute ? tr("Rename %1 file(s)").arg(changes) : tr("Rename"));
    updateFileActions();

    if (empty) m_frame->setStatus(tr("No files added yet"));
    else if (problems > 0) m_frame->setStatus(tr("%1 name(s) have a problem. Change the rule first.").arg(problems), ui::Tone::Danger);
    else if (changes == 0) m_frame->setStatus(tr("This rule changes no names"));
    else m_frame->setStatus({});
    if (const auto notice = std::exchange(m_notice, {}); !notice.text.isEmpty()) m_frame->setStatus(notice.text, notice.tone);
}

void RenamePage::refreshTableColors() {
    for (int i = 0; i < m_previewItems.size() && i < m_previewTable->rowCount(); ++i) {
        const auto& item = m_previewItems.at(i);
        applyStatusForeground(m_previewTable->item(i, State), item.status);
        if (item.status == RenameItemStatus::Ready && item.newName == item.originalName)
            if (auto* renamed = m_previewTable->item(i, NewName)) renamed->setForeground(ui::activePalette().textMuted);
    }
}

void RenamePage::updateFileActions() {
    const auto rows = m_previewTable->selectionModel()->selectedRows();
    const int row = rows.size() == 1 ? rows.first().row() : -1;
    m_removeSelectedBtn->setVisible(!m_busy && !rows.isEmpty());
    m_moveUpBtn->setVisible(!m_busy && row >= 0);
    m_moveDownBtn->setVisible(!m_busy && row >= 0);
    // Until then the rows of the table are not those of the file list.
    m_removeSelectedBtn->setEnabled(!m_previewPending);
    m_undoBtn->setEnabled(!m_previewPending);
    m_moveUpBtn->setEnabled(!m_previewPending && row > 0);
    m_moveDownBtn->setEnabled(!m_previewPending && row >= 0 && row + 1 < m_previewTable->rowCount());
    m_clearBtn->setVisible(!m_busy && m_previewTable->rowCount() > 0);
    m_undoBtn->setVisible(!m_busy && !m_lastHistory.isEmpty());
}

void RenamePage::onExecuteClicked() {
    if (m_busy || m_previewPending || m_previewItems.isEmpty() || !m_execWatcher) return;

    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    const auto token = m_cancelToken;
    QList<FileRenameItem> itemsCopy = m_previewItems;
    setBusy(true, tr("Renaming %1 file(s)...").arg(itemsCopy.size()));
    m_execWatcher->setFuture(QtConcurrent::run([itemsCopy, token]() mutable {
        ExecutionOutcome outcome;
        outcome.items = std::move(itemsCopy);
        outcome.result = RenameEngine::execute(outcome.items, token.get());
        return outcome;
    }));
}

void RenamePage::onUndoClicked() {
    if (m_busy || m_previewPending || m_lastHistory.isEmpty()) return;
    setBusy(true, tr("Restoring the original names..."));
    m_cancelBtn->hide();  // half an undo would help nobody
    m_undoWatcher->setFuture(QtConcurrent::run([history = m_lastHistory] { return RenameEngine::rollback(history); }));
}

void RenamePage::finishUndo() {
    auto result = m_undoWatcher->result();
    QHash<QString, QString> paths;
    for (qsizetype i = 0; i < m_lastHistory.size(); ++i) {
        paths.insert(m_lastHistory[i].newPath, result.currentPaths[i]);
    }
    for (auto& path : m_filePaths) {
        path = paths.value(path, path);
    }
    m_lastHistory = std::move(result.pending);
    setBusy(false);
    refreshPreview(m_lastHistory.isEmpty()
        ? Notice{tr("Restored %1 original name(s)").arg(result.restoredCount), ui::Tone::Success}
        : Notice{tr("Could not restore %1 file(s). Check the original and current paths, then retry undo.").arg(m_lastHistory.size()), ui::Tone::Danger});
}

} // namespace batch_rename
