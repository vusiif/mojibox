#include "HashPage.h"
#include "HashCalculator.h"
#include "fun_progress/FunProgressBar.h"

#include <ElaCheckBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace security {

namespace {
struct HashCancelled {};
} // namespace

HashPage::HashPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("hashPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);

    auto* textPart = m_frame->addMode("hashText");
    m_textPane = ui::makePane(m_frame->content());
    m_text = new ElaPlainTextEdit(m_textPane.widget);
    m_text->setObjectName("hashInput");
    m_text->setFont(ui::monoFont(ui::kBodySize));
    m_text->setMinimumHeight(84);
    m_textPane.body->addWidget(m_text, 1);
    textPart->addWidget(m_textPane.widget, 1);

    auto* filePart = m_frame->addMode("hashFile");
    m_filePane = ui::makePane(m_frame->content());
    auto* files = m_filePane.widget;
    m_browse = ui::flatButton(files, "hashBrowse", ElaIconType::FolderOpen);
    m_cancel = ui::flatButton(files, "hashCancel");
    m_cancel->hide();
    m_filePane.header->addWidget(m_cancel);
    m_filePane.header->addWidget(m_browse);
    auto* zone = new QFrame(files);
    zone->setProperty("tbDropZone", true);
    zone->setMinimumHeight(84);
    auto* zoneLayout = new QVBoxLayout(zone);
    m_fileInfo = ui::label({}, ui::kBodySize, ui::Tone::Secondary, zone);
    m_fileInfo->setObjectName("hashFileInfo");
    m_fileInfo->setTextFormat(Qt::PlainText);
    m_fileInfo->setAlignment(Qt::AlignCenter);
    zoneLayout->addWidget(m_fileInfo);
    m_filePane.body->addWidget(zone, 1);
    filePart->addWidget(files, 1);

    m_resultPane = ui::makePane(m_frame->content());
    auto* results = m_resultPane.widget;
    m_uppercase = new ElaCheckBox(results);
    m_uppercase->setObjectName("hashUppercase");
    m_resultPane.header->addWidget(m_uppercase);
    auto* form = ui::makeForm();
    form->setRowWrapPolicy(QFormLayout::DontWrapRows);
    constexpr std::array algorithms{"MD5", "SHA-1", "SHA-256", "SHA-512", "SHA3-256", "CRC32"};
    for (std::size_t i = 0; i < algorithms.size(); ++i) {
        auto* value = new ElaLineEdit(results);
        value->setFont(ui::monoFont(ui::kBodySize));
        value->setReadOnly(true);
        auto* copy = ui::flatButton(results, "hashCopy", ElaIconType::Copy);
        connect(copy, &QPushButton::clicked, this, [this, value] { m_frame->copy(value->text()); });
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        line->addWidget(value, 1);
        line->addWidget(copy);
        form->addRow(ui::label(algorithms[i], ui::kBodySize, ui::Tone::Secondary, results), line);
        m_rows[i] = {algorithms[i], value, copy};
    }
    m_expectedLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, results);
    m_expected = new ElaLineEdit(results);
    m_expected->setObjectName("hashExpected");
    m_expected->setFont(ui::monoFont(ui::kBodySize));
    m_expectedLabel->setBuddy(m_expected);
    m_verdict = ui::label({}, ui::kBodySize, ui::Tone::Secondary, results);
    m_verdict->setObjectName("hashVerdict");
    m_verdict->setWordWrap(false);
    auto* expected = new QHBoxLayout;
    expected->setSpacing(8);
    expected->addWidget(m_expected, 1);
    expected->addWidget(m_verdict);
    form->addRow(m_expectedLabel, expected);
    m_resultPane.body->addLayout(form);
    m_frame->body()->addWidget(results);

    m_progress = new ui::FunProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->hide();
    m_frame->addProgress(m_progress);
    m_copyAll = new ElaPushButton(this);
    m_copyAll->setObjectName("hashCopyAll");
    ui::primaryButton(m_copyAll);
    m_frame->addFooterButton(m_copyAll);

    m_progressTimer = new QTimer(this);
    m_progressTimer->setInterval(50);
    connect(m_progressTimer, &QTimer::timeout, this, [this] { m_progress->setValue(m_percent->load(std::memory_order_relaxed)); });
    connect(&m_worker, &QFutureWatcher<HashResult>::finished, this, &HashPage::fileFinished);
    connect(m_text, &ElaPlainTextEdit::textChanged, this, &HashPage::refresh);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        if (const auto path = QFileDialog::getOpenFileName(this, tr("Select File to Hash")); !path.isEmpty()) hashFile(path);
    });
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        cancelFile();
        m_filePath.clear();
        refresh();
    });
    connect(m_expected, &ElaLineEdit::textChanged, this, &HashPage::verify);
    connect(m_uppercase, &ElaCheckBox::toggled, this, &HashPage::showResult);
    connect(m_copyAll, &ElaPushButton::clicked, this, &HashPage::copyReport);
    m_frame->onModeChanged = [this](int) { refresh(); };
    retranslate();
    m_text->setPlainText("Hello World!");
}

HashPage::~HashPage() {
    cancelFile();
    m_worker.waitForFinished();
}

// Every mode shows its own result.
void HashPage::refresh() {
    m_result = m_frame->currentMode() == Text ? HashCalculator::calculateText(m_text->toPlainText()) : m_fileResult;
    showResult();
}

void HashPage::cancelFile() {
    ++m_revision;
    m_active = 0;
    m_progressTimer->stop();
    m_progress->hide();
    m_cancel->hide();
    if (m_cancelToken) m_cancelToken->store(true, std::memory_order_relaxed);
}

void HashPage::hashFile(const QString& path) {
    if (!QFileInfo(path).isFile()) return;
    cancelFile();
    m_active = m_revision;
    m_filePath = path;
    m_fileResult = {};
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_percent = std::make_shared<std::atomic<int>>(0);
    m_progress->setValue(0);
    m_progress->show();
    m_cancel->show();
    m_worker.setFuture(QtConcurrent::run([path, cancelled = m_cancelToken, percent = m_percent] {
        try {
            return HashCalculator::calculateFile(path, [&](const qint64 processed, const qint64 total) {
                if (cancelled->load(std::memory_order_relaxed)) throw HashCancelled{};
                if (total > 0) percent->store(static_cast<int>(std::clamp<qint64>(processed * 100 / total, 0, 100)), std::memory_order_relaxed);
            });
        } catch (const HashCancelled&) {
            return HashResult{};
        }
    }));
    m_progressTimer->start();
    refresh();
}

void HashPage::fileFinished() {
    if (m_active == 0 || m_active != m_revision || !m_worker.isFinished()) return;
    m_fileResult = m_worker.result();
    m_active = 0;
    m_progressTimer->stop();
    m_progress->hide();
    m_cancel->hide();
    refresh();
}

void HashPage::showResult() {
    const bool available = !m_result.allHashes.empty();
    for (const auto& row : m_rows) {
        const auto entry = std::ranges::find(m_result.allHashes, QLatin1String(row.algorithm), &HashEntry::algorithmName);
        row.value->setText(entry == m_result.allHashes.end() ? QString() : m_uppercase->isChecked() ? entry->hashHexUpper : entry->hashHexLower);
        row.value->setCursorPosition(0);
        row.copy->setVisible(available);
    }
    m_copyAll->setEnabled(available);

    const QFileInfo file(m_filePath);
    m_fileInfo->setText(m_filePath.isEmpty() ? tr("Drag and drop any file here, or click Browse")
                                             : tr("%1 (%2 bytes)").arg(file.fileName()).arg(file.size()));
    if (m_frame->currentMode() == File && m_active != 0) m_frame->setStatus(tr("Hashing %1...").arg(file.fileName()));
    else if (available) m_frame->setStatus(tr("%1 bytes  ·  %2 ms").arg(m_result.dataSize).arg(QString::number(m_result.elapsedMs, 'f', 2)));
    else if (m_frame->currentMode() == File && !m_filePath.isEmpty()) m_frame->setStatus(tr("The file could not be read."), ui::Tone::Danger);
    else m_frame->setStatus({});
    verify();
}

void HashPage::verify() {
    const auto expected = m_expected->text().trimmed();
    m_verdict->setVisible(!expected.isEmpty() && !m_result.allHashes.empty());
    if (expected.isEmpty()) return;
    const auto algorithm = HashCalculator::verifyMatch(m_result, expected);
    m_verdict->setText(algorithm.isEmpty() ? tr("No match") : tr("Match (%1)").arg(algorithm));
    ui::setTone(m_verdict, algorithm.isEmpty() ? ui::Tone::Danger : ui::Tone::Success);
}

void HashPage::copyReport() {
    QStringList report{QString("Source: %1").arg(m_result.sourceName), QString("Size: %1 bytes").arg(m_result.dataSize)};
    for (const auto& entry : m_result.allHashes)
        report << QString("%1: %2").arg(entry.algorithmName, m_uppercase->isChecked() ? entry.hashHexUpper : entry.hashHexLower);
    m_frame->copy(report.join('\n'));
}

void HashPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void HashPage::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (urls.isEmpty() || urls.first().toLocalFile().isEmpty()) return;
    event->acceptProposedAction();
    m_frame->setCurrentMode(File);
    hashFile(urls.first().toLocalFile());
}

void HashPage::retranslate() {
    m_frame->setTitle(tr("Hash & Checksum"), tr("Calculates MD5, SHA and CRC32 of a text or a file. Paste a published value under Expected to check it; case and spaces do not matter. A file can also be dropped anywhere on this page."));
    m_frame->setModeText(Text, tr("Text"));
    m_frame->setModeText(File, tr("File"));
    m_textPane.title->setText(tr("Text"));
    m_text->setPlaceholderText(tr("Type or paste text here to compute hash immediately..."));
    m_filePane.title->setText(tr("File"));
    m_browse->setText(tr("Browse File..."));
    m_cancel->setText(tr("Cancel"));
    m_resultPane.title->setText(tr("Hashes"));
    m_uppercase->setText(tr("Uppercase hex"));
    for (const auto& row : m_rows) {
        row.copy->setToolTip(tr("Copy"));
        row.copy->setAccessibleName(tr("Copy"));
    }
    m_expectedLabel->setText(tr("Expected"));
    m_expected->setPlaceholderText(tr("Paste a hash to compare"));
    ui::setButtonText(m_copyAll, tr("Copy All"));
    showResult();
}

} // namespace security
