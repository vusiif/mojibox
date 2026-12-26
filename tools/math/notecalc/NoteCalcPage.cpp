#include "NoteCalcPage.h"
#include "NoteCalcEditor.h"
#include "NoteCalcEngine.h"
#include "NoteCalcRates.h"
#include "NoteCalcStore.h"
#include "UiTheme.h"
#include "WrapLayout.h"
#include "services/AppSettings.h"

#include <ElaComboBox.h>

#include <QActionGroup>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace notecalc {

namespace {

constexpr int kWideSidebarThreshold = 840;
constexpr int kSaveDelayMs = 400;
constexpr int kSaveRetryMs = 5000;

} // namespace

NoteCalcPage::NoteCalcPage(QWidget* parent, AppSettings* settings)
    : ToolPage(parent), m_settings(settings) {
    setObjectName(QStringLiteral("noteCalcPage"));

    QString ratesPath;
    if (m_settings && !m_settings->settingsDirectory().isEmpty()) {
        const QDir directory(m_settings->settingsDirectory());
        m_storePath = directory.filePath(QStringLiteral("note_calc_pads.json"));
        ratesPath = directory.filePath(QStringLiteral("note_calc_rates.json"));
    }

    m_rates = ExchangeRateStore::forFile(ratesPath);
    connect(m_rates.get(), &ExchangeRateStore::refreshStarted, this, &NoteCalcPage::showRefreshing);
    connect(m_rates.get(), &ExchangeRateStore::refreshFinished, this, [this](const bool ok, const QString& error) {
        showRefreshing();
        if (ok) {
            useRates();
            evaluateCurrentPad();
            const auto& rates = m_rates->rates();
            showStatusFeedback(tr("Downloaded rates for %1 currencies").arg(rates.unitsPerUsd.size() - rates.builtInCodes.size()));
        } else {
            showStatusFeedback(tr("Could not refresh the rates (%1). The earlier ones stay in use.").arg(error), ui::Tone::Danger);
        }
    });

    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    connect(m_saveTimer, &QTimer::timeout, this, &NoteCalcPage::flushSave);

    m_statusResetTimer = new QTimer(this);
    m_statusResetTimer->setSingleShot(true);
    m_statusResetTimer->setInterval(2600);
    connect(m_statusResetTimer, &QTimer::timeout, this, [this] {
        m_transientStatus.clear();
        updateSummaryBar();
    });

    buildUi();
    loadState();
    retranslate();
    applyTheme();
    updateResponsiveLayout();

    ui::onThemeChanged(this, [this] { applyTheme(); });
}

NoteCalcPage::~NoteCalcPage() {
    flushSave();
}

void NoteCalcPage::onDeactivated() {
    flushSave();
}

QList<ToolPage::Unfinished> NoteCalcPage::unfinished() const {
    if (m_saveError.isEmpty()) return {};
    return {{tr("the last changes to the notes could not be saved and will be lost.")}};
}

void NoteCalcPage::buildUi() {
    m_frame = new ui::ToolFrame(this);
    m_frame->status()->setObjectName(QStringLiteral("noteCalcStatus"));

    m_newPadBtn = ui::menuButton(this, "noteCalcNewBtn", ElaIconType::Plus);
    m_formatBtn = ui::menuButton(this, "noteCalcFormatBtn");
    m_exportBtn = ui::menuButton(this, "noteCalcExportBtn");
    m_frame->addAction(m_newPadBtn);
    m_frame->addAction(m_formatBtn);
    m_frame->addAction(m_exportBtn);

    auto* row = new QHBoxLayout;
    row->setSpacing(ui::activeDensity().gap);
    m_padList = new QListWidget(m_frame->content());
    m_padList->setObjectName(QStringLiteral("noteCalcPadList"));
    m_padList->setFrameShape(QFrame::NoFrame);
    m_padList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_padList->setTextElideMode(Qt::ElideRight);
    m_padList->setFixedWidth(180);
    m_padList->setMinimumHeight(200);
    connect(m_padList, &QListWidget::currentRowChanged, this, [this](int current) {
        if (m_updatingUi || current < 0) return;
        if (auto* item = m_padList->item(current)) selectPadById(item->data(Qt::UserRole).toString());
    });
    row->addWidget(m_padList);

    m_note = ui::makePane(m_frame->content());
    // A long title must not widen the page.
    m_note.title->setTextFormat(Qt::PlainText);
    m_note.title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_note.header->setStretch(0, 1);
    m_padCombo = new ElaComboBox(m_note.widget);
    m_padCombo->setObjectName(QStringLiteral("noteCalcPadCombo"));
    m_padCombo->setMinimumWidth(140);
    connect(m_padCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_updatingUi || idx < 0) return;
        selectPadById(m_padCombo->itemData(idx).toString());
    });
    m_note.header->insertWidget(1, m_padCombo, 1);
    m_renamePadBtn = ui::flatButton(m_note.widget, "noteCalcRenameBtn", ElaIconType::Pen);
    m_pinPadBtn = ui::flatButton(m_note.widget, "noteCalcPinBtn", ElaIconType::Thumbtack);
    m_deletePadBtn = ui::flatButton(m_note.widget, "noteCalcDeleteBtn", ElaIconType::TrashCan);
    connect(m_renamePadBtn, &QPushButton::clicked, this, &NoteCalcPage::renameCurrentPad);
    connect(m_pinPadBtn, &QPushButton::clicked, this, &NoteCalcPage::togglePinCurrentPad);
    connect(m_deletePadBtn, &QPushButton::clicked, this, &NoteCalcPage::deleteCurrentPad);
    m_note.header->addWidget(m_renamePadBtn);
    m_note.header->addWidget(m_pinPadBtn);
    m_note.header->addWidget(m_deletePadBtn);

    m_editor = new NoteCalcEditor(m_note.widget);
    m_editor->setMinimumHeight(200);
    connect(m_editor, &NoteCalcEditor::textChanged, this, [this] {
        if (m_updatingUi) return;
        if (auto* pad = activePad()) {
            pad->content = m_editor->text();
            pad->updatedAtMs = QDateTime::currentMSecsSinceEpoch();
        }
        evaluateCurrentPad();
        scheduleSave();
    });
    connect(m_editor, &NoteCalcEditor::selectionLinesChanged, this, &NoteCalcPage::updateSummaryBar);
    connect(m_editor, &NoteCalcEditor::resultCopied, this, [this](int, const QString& copied) {
        showStatusFeedback(tr("Copied to clipboard: %1").arg(copied));
    });
    m_note.body->addWidget(m_editor, 1);

    auto* totals = new ui::WrapLayout(8, 4);
    m_sumBtn = ui::flatButton(m_note.widget, "noteCalcSumBtn", ElaIconType::Copy);
    m_avgBtn = ui::flatButton(m_note.widget, "noteCalcAvgBtn", ElaIconType::Copy);
    m_countLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_note.widget);
    m_countLabel->setWordWrap(false);
    connect(m_sumBtn, &QPushButton::clicked, this, [this] {
        copyText(m_activeSummary.formattedSum, tr("Copied sum: %1").arg(m_activeSummary.formattedSum));
    });
    connect(m_avgBtn, &QPushButton::clicked, this, [this] {
        copyText(m_activeSummary.formattedAvg, tr("Copied average: %1").arg(m_activeSummary.formattedAvg));
    });
    totals->addWidget(m_sumBtn);
    totals->addWidget(m_avgBtn);
    totals->addWidget(m_countLabel);
    m_note.body->addLayout(totals);
    row->addWidget(m_note.widget, 1);
    m_frame->body()->addLayout(row, 1);

    m_ratesSource = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, this);
    m_ratesSource->setObjectName(QStringLiteral("noteCalcRatesSource"));
    m_ratesSource->setTextFormat(Qt::RichText);
    m_ratesSource->setOpenExternalLinks(true);
    m_frame->addStatusLine(m_ratesSource);
    m_refreshRatesBtn = ui::flatButton(this, "noteCalcRefreshRatesBtn", ElaIconType::ArrowsRotate);
    connect(m_refreshRatesBtn, &QPushButton::clicked, m_rates.get(), &ExchangeRateStore::refresh);
    m_frame->addFooterButton(m_refreshRatesBtn);
}

void NoteCalcPage::applyTheme() {
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    if (m_padList) {
        m_padList->setStyleSheet(QStringLiteral(
            "QListWidget#noteCalcPadList {"
            "  background-color: transparent;"
            "  color: %1;"
            "  outline: none;"
            "}"
            "QListWidget#noteCalcPadList::item {"
            "  padding: 6px 8px;"
            "  border-radius: %2px;"
            "}"
            "QListWidget#noteCalcPadList::item:selected {"
            "  background-color: %3;"
            "  color: %4;"
            "  font-weight: 600;"
            "}"
            "QListWidget#noteCalcPadList::item:hover:!selected {"
            "  background-color: %5;"
            "}")
            .arg(p.textPrimary.name())
            .arg(m.radiusSm)
            .arg(p.primaryTint.name(), p.primaryTintText.name(), p.wellBg.name()));
    }
    if (m_editor) {
        m_editor->applyTheme();
    }
    showRatesSource();  // the link has a colour of the theme
}

void NoteCalcPage::resizeEvent(QResizeEvent* event) {
    ToolPage::resizeEvent(event);
    updateResponsiveLayout();
}

void NoteCalcPage::updateResponsiveLayout() {
    const bool wide = width() >= kWideSidebarThreshold;
    if (!m_padList) return;
    m_padList->setVisible(wide);
    m_note.title->setVisible(wide);
    m_padCombo->setVisible(!wide);
}

void NoteCalcPage::loadState() {
    const QString locale = m_settings ? m_settings->locale() : QStringLiteral("en");
    if (!m_storePath.isEmpty()) {
        bool recovered = false;
        m_state = NoteCalcStore::loadFromFile(m_storePath, locale, &recovered);
        if (recovered) {
            showStatusFeedback(tr("Previous notebook data was corrupted and restored to defaults."), ui::Tone::Danger);
        }
    } else {
        m_state = NoteCalcStore::defaultState(locale);
    }

    useRates();

    refreshPadSelectors();
    if (const auto* pad = activePad()) {
        m_updatingUi = true;
        m_editor->setText(pad->content);
        m_updatingUi = false;
    }
    evaluateCurrentPad();
}

void NoteCalcPage::scheduleSave() {
    if (m_storePath.isEmpty()) return;
    m_dirty = true;
    m_saveTimer->start(kSaveDelayMs);
}

void NoteCalcPage::flushSave() {
    if (!m_dirty || m_storePath.isEmpty()) return;
    m_saveTimer->stop();
    const bool failedBefore = !m_saveError.isEmpty();
    m_saveError.clear();
    if (NoteCalcStore::saveToFile(m_storePath, m_state, &m_saveError)) {
        m_dirty = false;
        m_saveError.clear();
    } else {
        if (m_saveError.isEmpty()) m_saveError = tr("Unknown error");
        m_saveTimer->start(kSaveRetryMs);
    }
    if (failedBefore || m_dirty) updateSummaryBar();
}

void NoteCalcPage::refreshPadSelectors() {
    // Keep pinned pads first while preserving relative order
    std::stable_sort(m_state.pads.begin(), m_state.pads.end(), [](const PadDocument& a, const PadDocument& b) {
        return a.pinned && !b.pinned;
    });

    m_updatingUi = true;
    m_padList->clear();
    m_padCombo->clear();

    int activeIdx = 0;
    for (int i = 0; i < m_state.pads.size(); ++i) {
        const auto& pad = m_state.pads.at(i);
        const QString display = pad.pinned ? (QStringLiteral("★ ") + pad.title) : pad.title;

        auto* item = new QListWidgetItem(display, m_padList);
        item->setData(Qt::UserRole, pad.id);
        m_padCombo->addItem(display, pad.id);

        if (pad.id == m_state.activePadId) {
            activeIdx = i;
        }
    }

    if (!m_state.pads.isEmpty()) {
        m_state.activePadId = m_state.pads.at(activeIdx).id;
        m_padList->setCurrentRow(activeIdx);
        m_padCombo->setCurrentIndex(activeIdx);
    }
    m_updatingUi = false;

    const auto* pad = activePad();
    m_note.title->setText(pad ? pad->title : QString());
    m_deletePadBtn->setEnabled(m_state.pads.size() > 1);
    m_pinPadBtn->setText(pad && pad->pinned ? tr("Unpin") : tr("Pin"));
}

void NoteCalcPage::selectPadById(const QString& id) {
    if (id.isEmpty() || id == m_state.activePadId) return;
    m_state.activePadId = id;
    refreshPadSelectors();
    if (const auto* pad = activePad()) {
        m_updatingUi = true;
        m_editor->setText(pad->content);
        m_updatingUi = false;
    }
    evaluateCurrentPad();
    scheduleSave();
}

PadDocument* NoteCalcPage::activePad() {
    for (auto& pad : m_state.pads) {
        if (pad.id == m_state.activePadId) return &pad;
    }
    return m_state.pads.isEmpty() ? nullptr : &m_state.pads.first();
}

const PadDocument* NoteCalcPage::activePad() const {
    for (const auto& pad : m_state.pads) {
        if (pad.id == m_state.activePadId) return &pad;
    }
    return m_state.pads.isEmpty() ? nullptr : &m_state.pads.first();
}

void NoteCalcPage::evaluateCurrentPad() {
    const QString text = m_editor ? m_editor->text() : QString();
    m_lastResult = NoteCalcEngine::evaluateDocument(text, m_state.options);
    if (m_editor) {
        m_editor->setEvaluationResult(m_lastResult);
    }
    updateSummaryBar();
}

void NoteCalcPage::updateSummaryBar() {
    bool isSelection = false;
    int s = 0, e = -1;
    if (m_editor && m_editor->hasMultiLineSelection()) {
        m_editor->selectionLineRange(&s, &e);
        isSelection = true;
        m_activeSummary = NoteCalcEngine::computeSummary(
            m_lastResult.lines, m_state.options, m_lastResult.currencyUnitsPerUsd, s, e);
    } else {
        m_activeSummary = m_lastResult.summary;
    }

    const QString dash = QStringLiteral("—");
    const QString sumVal = m_activeSummary.numericCount > 0 ? m_activeSummary.formattedSum : dash;
    const QString avgVal = m_activeSummary.numericCount > 0 ? m_activeSummary.formattedAvg : dash;

    m_sumBtn->setText(isSelection ? tr("Selected Sum: %1").arg(sumVal) : tr("Sum: %1").arg(sumVal));
    m_avgBtn->setText(isSelection ? tr("Selected Avg: %1").arg(avgVal) : tr("Avg: %1").arg(avgVal));
    m_sumBtn->setEnabled(m_activeSummary.numericCount > 0);
    m_avgBtn->setEnabled(m_activeSummary.numericCount > 0);

    m_countLabel->setText(tr("%1 values").arg(m_activeSummary.numericCount));

    if (!m_saveError.isEmpty()) {
        m_frame->setStatus(tr("The notes could not be saved: %1. Trying again every few seconds; copy important text elsewhere.").arg(m_saveError), ui::Tone::Danger);
    } else if (!m_transientStatus.isEmpty()) {
        m_frame->setStatus(m_transientStatus, m_transientTone);
    } else {
        m_frame->setStatus(ratesText());
    }
}

QString NoteCalcPage::ratesText() const {
    const auto& rates = m_rates->rates();
    if (!rates.isLive) return tr("Built-in exchange rates, may be out of date");
    const auto count = rates.unitsPerUsd.size() - rates.builtInCodes.size();
    QStringList parts{rates.ratesDate.isValid()
        ? tr("Daily rates of %1, %2 currencies").arg(rates.ratesDate.toString(Qt::ISODate)).arg(count)
        : tr("Rates downloaded on %1, %2 currencies").arg(NoteCalcRates::downloadDay(rates)).arg(count)};
    if (!rates.builtInCodes.isEmpty()) {
        auto codes = rates.builtInCodes.values();
        codes.sort();
        parts << tr("built-in and maybe out of date: %1").arg(codes.join(QStringLiteral(", ")));
    }
    return parts.join(QStringLiteral(" · "));
}

void NoteCalcPage::useRates() {
    const auto& rates = m_rates->rates();
    if (rates.isLive) m_state.options.baseCurrencyUnitsPerUsd = rates.unitsPerUsd;
    showRatesSource();
}

void NoteCalcPage::showRatesSource() {
    m_ratesSource->setText(NoteCalcRates::sourceLink(m_rates->rates(), ui::activePalette().primary.name()));
    m_ratesSource->setVisible(m_rates->rates().isLive);
}

void NoteCalcPage::showStatusFeedback(const QString& message, const ui::Tone tone) {
    m_transientStatus = message;
    m_transientTone = tone;
    m_frame->setStatus(message, tone);
    m_statusResetTimer->start();
}

void NoteCalcPage::copyText(const QString& text, const QString& message) {
    if (text.isEmpty()) return;
    auto* clipboard = QGuiApplication::clipboard();
    clipboard->setText(text);
    // Windows refuses the text while another program holds the clipboard.
    if (clipboard->ownsClipboard()) showStatusFeedback(message);
    else showStatusFeedback(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger);
}

void NoteCalcPage::createNewPad(const QString& title, const QString& content) {
    PadDocument pad;
    pad.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    pad.title = title.isEmpty() ? tr("Note %1").arg(m_state.pads.size() + 1) : title;
    pad.content = content;
    pad.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_state.pads.push_back(pad);
    m_state.activePadId = pad.id;
    refreshPadSelectors();

    m_updatingUi = true;
    m_editor->setText(pad.content);
    m_updatingUi = false;
    evaluateCurrentPad();
    scheduleSave();
}

void NoteCalcPage::renameCurrentPad() {
    auto* pad = activePad();
    if (!pad) return;
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Rename Note"), tr("Note title:"), QLineEdit::Normal, pad->title, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    pad->title = name;
    pad->updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    refreshPadSelectors();
    scheduleSave();
}

void NoteCalcPage::togglePinCurrentPad() {
    auto* pad = activePad();
    if (!pad) return;
    pad->pinned = !pad->pinned;
    pad->updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    refreshPadSelectors();
    scheduleSave();
}

void NoteCalcPage::deleteCurrentPad() {
    if (m_state.pads.size() <= 1) return;
    const auto* pad = activePad();
    if (!pad) return;
    if (!pad->content.trimmed().isEmpty()) {
        const auto reply = QMessageBox::question(
            this,
            tr("Delete Note"),
            tr("Delete \"%1\"? This cannot be undone.").arg(pad->title),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
    }

    const QString targetId = pad->id;
    for (int i = 0; i < m_state.pads.size(); ++i) {
        if (m_state.pads.at(i).id == targetId) {
            m_state.pads.removeAt(i);
            break;
        }
    }
    m_state.activePadId = m_state.pads.first().id;
    refreshPadSelectors();
    if (const auto* next = activePad()) {
        m_updatingUi = true;
        m_editor->setText(next->content);
        m_updatingUi = false;
    }
    evaluateCurrentPad();
    scheduleSave();
}

void NoteCalcPage::insertTemplate(int index) {
    const QString locale = m_settings ? m_settings->locale() : QStringLiteral("en");
    const auto templates = NoteCalcStore::defaultTemplates(locale);
    if (index < 0 || index >= templates.size()) return;
    const auto& tpl = templates.at(index);

    auto* cur = activePad();
    if (cur && cur->content.trimmed().isEmpty()) {
        cur->title = tpl.title;
        cur->content = tpl.content;
        cur->updatedAtMs = QDateTime::currentMSecsSinceEpoch();
        refreshPadSelectors();
        m_updatingUi = true;
        m_editor->setText(cur->content);
        m_updatingUi = false;
        evaluateCurrentPad();
        scheduleSave();
    } else {
        createNewPad(tpl.title, tpl.content);
    }
}

void NoteCalcPage::exportMarkdownComments() {
    const QString md = NoteCalcStore::exportAsMarkdownComments(m_editor->text(), m_lastResult);
    copyText(md, tr("Copied Markdown with inline results."));
}

void NoteCalcPage::exportMarkdownTable() {
    const QString md = NoteCalcStore::exportAsMarkdownTable(m_editor->text(), m_lastResult);
    copyText(md, tr("Copied Markdown table."));
}

void NoteCalcPage::exportPlainText() {
    const QString txt = NoteCalcStore::exportAsPlainText(m_editor->text(), m_lastResult);
    copyText(txt, tr("Copied plain text."));
}

void NoteCalcPage::saveMarkdownFile() {
    const QString defaultName = activePad() ? (activePad()->title + QStringLiteral(".md")) : QStringLiteral("note.md");
    const QString filePath = QFileDialog::getSaveFileName(
        this, tr("Export Markdown"), defaultName, tr("Markdown Files (*.md);;Text Files (*.txt)"));
    if (filePath.isEmpty()) return;

    const QString md = NoteCalcStore::exportAsMarkdownComments(m_editor->text(), m_lastResult);
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        showStatusFeedback(tr("Failed to save file: %1").arg(file.errorString()), ui::Tone::Danger);
        return;
    }
    const QByteArray utf8 = md.toUtf8();
    if (file.write(utf8) != utf8.size() || !file.commit()) {
        file.cancelWriting();
        showStatusFeedback(tr("Failed to save file: %1").arg(file.errorString()), ui::Tone::Danger);
        return;
    }
    showStatusFeedback(tr("Saved to %1").arg(QFileInfo(filePath).fileName()));
}

void NoteCalcPage::showRefreshing() {
    const bool busy = m_rates->isRefreshing();
    m_refreshRatesBtn->setEnabled(!busy);
    m_refreshRatesBtn->setText(busy ? tr("Refreshing...") : tr("Refresh Rates"));
}

void NoteCalcPage::changeOptions() {
    fillFormatMenu();
    evaluateCurrentPad();
    scheduleSave();
}

void NoteCalcPage::fillNewMenu() {
    auto* menu = m_newPadBtn->menu();
    menu->clear();
    menu->addAction(tr("Blank note"), this, [this] { createNewPad(); });
    menu->addSeparator();
    const QStringList templates{tr("Monthly Budget & Split"), tr("Project Quote (Tax & Discount)"), tr("Units, Data & Schedule"),
                                tr("Quick Scratchpad"), tr("Functions & Table Sheet")};
    for (int i = 0; i < templates.size(); ++i)
        // Menus read '&' as a shortcut marker.
        menu->addAction(QString(templates[i]).replace('&', "&&"), this, [this, i] { insertTemplate(i); });
}

void NoteCalcPage::fillFormatMenu() {
    auto* menu = m_formatBtn->menu();
    qDeleteAll(menu->findChildren<QActionGroup*>(Qt::FindDirectChildrenOnly));
    menu->clear();
    auto& options = m_state.options;
    const auto choice = [this, menu](QActionGroup* group, const QString& text, const bool on, std::function<void()> apply) {
        auto* action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(on);
        group->addAction(action);
        // Filling the menu again deletes the action, so wait until it has finished.
        connect(action, &QAction::triggered, this, [this, apply = std::move(apply)] { apply(); changeOptions(); }, Qt::QueuedConnection);
    };
    auto* percent = new QActionGroup(menu);
    choice(percent, tr("100 + 20% = 120 (business)"), options.percentMode == PercentMode::Business,
           [this] { m_state.options.percentMode = PercentMode::Business; });
    choice(percent, tr("100 + 20% = 100.2 (mathematics)"), options.percentMode == PercentMode::Math,
           [this] { m_state.options.percentMode = PercentMode::Math; });
    menu->addSeparator();
    auto* decimals = new QActionGroup(menu);
    for (const int precision : {-1, 0, 2, 4, 6})
        choice(decimals, precision < 0 ? tr("Decimals as needed") : tr("%1 decimals").arg(precision), options.precision == precision,
               [this, precision] { m_state.options.precision = precision; });
    menu->addSeparator();
    auto* thousands = menu->addAction(tr("Separate thousands (1,000)"));
    thousands->setCheckable(true);
    thousands->setChecked(options.thousandsSeparator);
    connect(thousands, &QAction::triggered, this, [this](const bool on) {
        m_state.options.thousandsSeparator = on;
        changeOptions();
    }, Qt::QueuedConnection);
    // The percent rule changes results, so it shows without opening the menu.
    m_formatBtn->setText(options.percentMode == PercentMode::Math ? tr("Format (20% = 0.2)") : tr("Format"));
}

void NoteCalcPage::retranslate() {
    m_frame->setTitle(tr("Note Calculator"), tr("Write notes, variables, units, dates and currencies on the left; each line's result appears on the right. Click a result to copy it. Write \"1 USD = 7.25 CNY\" in a note to use your own exchange rate."));
    m_editor->setPlaceholderText(
        tr("Type expressions, variables (rent = 3500), units (5 km + 300 m -> mi), dates (today + 14 days), or notes..."));
    m_newPadBtn->setText(tr("New"));
    m_exportBtn->setText(tr("Export"));
    m_renamePadBtn->setText(tr("Rename"));
    m_pinPadBtn->setText(activePad() && activePad()->pinned ? tr("Unpin") : tr("Pin"));
    m_deletePadBtn->setText(tr("Delete"));
    showRefreshing();
    m_refreshRatesBtn->setToolTip(tr("Downloads the exchange rates of the day for more than 160 currencies. Nothing is downloaded unless you click."));

    fillNewMenu();
    fillFormatMenu();
    auto* menu = m_exportBtn->menu();
    menu->clear();
    menu->addAction(tr("Copy Markdown (// => results)"), this, &NoteCalcPage::exportMarkdownComments);
    menu->addAction(tr("Copy Markdown Table"), this, &NoteCalcPage::exportMarkdownTable);
    menu->addAction(tr("Copy Plain Text"), this, &NoteCalcPage::exportPlainText);
    menu->addSeparator();
    menu->addAction(tr("Save as Markdown File..."), this, &NoteCalcPage::saveMarkdownFile);
    updateSummaryBar();
}

} // namespace notecalc
