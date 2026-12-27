#include "ThemeStudioPage.h"

#include "ThemePreviewWidget.h"
#include "ThemeStudioAudit.h"
#include "UiTheme.h"
#include "services/AppSettings.h"
#include "theme/ThemeColorMath.h"
#include "theme/ThemeManager.h"
#include "theme/ThemePackage.h"

#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>

#include <QEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QHideEvent>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace theme_studio {
namespace {

// Two colour names with their boxes fit side by side from this width on.
constexpr int kTwoColumnWidth = 540;
constexpr int kDebounceMs = 120;

QByteArray contentOf(const theme::ThemeManifest& manifest)
{
    return QJsonDocument(manifest.toJson()).toJson(QJsonDocument::Compact) + '\n' + manifest.overrideQss.toUtf8();
}

void styleSwatch(QToolButton* btn, const QColor& color)
{
    if (!btn) return;
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const int radius = std::min(m.radiusSm, 5);
    btn->setStyleSheet(QStringLiteral(
        "QToolButton { background: %1; border: 1px solid %2; border-radius: %3px; }"
        "QToolButton:focus { border: 2px solid %4; }")
        .arg(color.name(QColor::HexRgb), p.borderStrong.name())
        .arg(radius)
        .arg(p.primary.name()));
}

}  // namespace

ThemeStudioPage::ThemeStudioPage(QWidget* parent, theme::ThemeManager* themeManager, AppSettings* settings)
    : ToolPage(parent),
      m_themeManager(themeManager ? themeManager : ui::themeManager()),
      m_settings(settings)
{
    setObjectName(QStringLiteral("themeStudioPage"));

    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(kDebounceMs);
    connect(m_refreshTimer, &QTimer::timeout, this, &ThemeStudioPage::updatePreviewsAndAudits);

    m_frame = new ui::ToolFrame(this);
    m_frame->status()->setObjectName(QStringLiteral("studioStatusLabel"));
    m_frame->status()->setTextFormat(Qt::PlainText);
    auto* content = m_frame->content();

    m_parts = new ui::Segmented(this);
    m_parts->add("studioTabIdentity");
    m_parts->add("studioTabColors");
    m_parts->add("studioTabQss");
    m_parts->onChanged = [this](const int part) { showPart(part); };
    m_frame->setMode(m_parts);
    m_templateBtn = ui::menuButton(this, "studioTemplates");
    m_frame->addAction(m_templateBtn);

    m_editors = new QWidget(content);
    m_editors->installEventFilter(this);
    auto* editorRows = new QVBoxLayout(m_editors);
    editorRows->setContentsMargins(0, 0, 0, 0);
    m_partPages = {buildIdentityPart(), buildColorsPart(), buildQssPart()};
    for (auto* part : m_partPages) editorRows->addWidget(part);
    editorRows->addStretch();

    m_preview = ui::makePane(content);
    m_previewLight = new ui::ThemePreviewWidget(false, m_preview.widget);
    m_previewLight->setObjectName(QStringLiteral("studioPreviewLight"));
    m_previewDark = new ui::ThemePreviewWidget(true, m_preview.widget);
    m_previewDark->setObjectName(QStringLiteral("studioPreviewDark"));
    m_fixContrastBtn = ui::flatButton(m_preview.widget, "studioFixContrastBtn", ElaIconType::WandMagicSparkles);
    m_contrastSummary = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_preview.widget);
    m_contrastSummary->setObjectName(QStringLiteral("studioContrastSummary"));
    m_preview.header->addWidget(m_fixContrastBtn);
    m_preview.body->addWidget(m_previewLight);
    m_preview.body->addWidget(m_previewDark);
    m_preview.body->addWidget(m_contrastSummary);
    m_preview.body->addStretch();
    m_frame->addSplit(m_editors, m_preview.widget, 3, 2);

    m_tryOnBtn = ui::flatButton(this, "studioTryOnBtn", ElaIconType::Eye);
    m_tryOnBtn->setCheckable(true);
    m_exportBtn = new ElaPushButton(this);
    m_exportBtn->setObjectName(QStringLiteral("studioExportBtn"));
    m_saveBtn = new ElaPushButton(this);
    m_saveBtn->setObjectName(QStringLiteral("studioSaveBtn"));
    ui::primaryButton(m_saveBtn);
    m_frame->addFooterButton(m_tryOnBtn);
    m_frame->addFooterButton(m_exportBtn);
    m_frame->addFooterButton(m_saveBtn);

    connect(m_tryOnBtn, &QPushButton::toggled, this, [this](const bool checked) {
        m_tryOnActive = checked;
        showTryOnState();
        if (checked) {
            updateTryOnPreview();
            setStatus(tr("Live try-on active. Leaving Theme Studio will automatically restore your saved theme."));
        } else {
            stopTryOnPreview();
            setStatus(tr("Live try-on disabled; restored your saved theme."));
        }
    });
    connect(m_fixContrastBtn, &QPushButton::clicked, this, [this] {
        applyContrastFix();
        setStatus(tr("Adjusted foreground colors to meet WCAG AA (>= 4.5:1) contrast."), false, true);
    });
    connect(m_saveBtn, &ElaPushButton::clicked, this, [this] {
        QString err;
        if (!saveCurrentTheme(&err)) {
            setStatus(tr("Save failed: %1").arg(err), true);
            return;
        }
        setStatus(tr("Saved and activated theme '%1'.").arg(m_draft.id), false, true);
    });
    connect(m_exportBtn, &ElaPushButton::clicked, this, [this] {
        const QString defaultFile = m_draft.id + QStringLiteral(".tbtheme");
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Export Theme Package"), defaultFile, tr("Toolbox Theme Packages (*.tbtheme)"));
        if (path.isEmpty()) return;
        QString err;
        if (!exportCurrentThemeToPath(path, &err)) {
            setStatus(tr("Export failed: %1").arg(err), true);
            return;
        }
        setStatus(tr("Exported theme package to %1").arg(path), false, true);
    });

    if (m_themeManager) {
        connect(m_themeManager, &theme::ThemeManager::themesChanged, this, &ThemeStudioPage::themesChanged);
    }
    ui::onThemeChanged(this, [this] { refreshSwatches(); });

    theme::ThemeManifest starter = theme::ThemeManifest::builtinClassic();
    starter.id = QStringLiteral("my-custom-theme");
    starter.builtIn = false;
    starter.author = QStringLiteral("Custom");
    starter.name = {
        {QStringLiteral("en"), QStringLiteral("My Custom Theme")},
        {QStringLiteral("zh_CN"), QStringLiteral("我的自定义主题")},
        {QStringLiteral("zh_TW"), QStringLiteral("我的自訂主題")},
    };
    starter.description = {{QStringLiteral("en"), QStringLiteral("Created with Toolbox Theme Studio.")}};
    makeUnique(starter);
    loadDraft(starter);
    showPart(0);
    arrangeTokens();
    retranslate();
}

ThemeStudioPage::~ThemeStudioPage()
{
    stopTryOnPreview();
}

void ThemeStudioPage::hideEvent(QHideEvent* event)
{
    if (m_tryOnActive && !(window() && window()->isMinimized())) {
        stopTryOnPreview();
    }
    ToolPage::hideEvent(event);
}

void ThemeStudioPage::arrangeTokens()
{
    const int columns = m_editors->width() >= kTwoColumnWidth ? 2 : 1;
    if (columns == m_tokenColumns) return;
    m_tokenColumns = columns;
    while (QLayoutItem* item = m_tokenGrid->takeAt(0)) delete item;
    for (int i = 0; i < m_tokenRows.size(); ++i) {
        m_tokenGrid->addWidget(m_tokenRows[i].cellWidget, i / columns, i % columns);
    }
    m_tokenGrid->setColumnStretch(0, 1);
    m_tokenGrid->setColumnStretch(1, columns - 1);
}

void ThemeStudioPage::fillTemplateMenu()
{
    auto* menu = m_templateBtn->menu();
    menu->clear();
    const auto add = [this, menu](const QString& name, const QString& id) {
        auto* action = menu->addAction(QString(name).replace('&', "&&"), this, [this, id] { loadTemplateById(id); });
        action->setData(id);
    };
    add(tr("Blank theme"), QStringLiteral("__blank__"));
    menu->addSeparator();
    if (!m_themeManager) return;
    const QString locale = m_settings ? m_settings->locale() : QStringLiteral("en");
    for (const auto& known : m_themeManager->themes()) {
        const QString name = known.localizedName(locale);
        add(known.builtIn ? name : tr("%1 (own theme)").arg(name), known.id);
    }
}

// A new draft never starts with the ID of a saved theme.
void ThemeStudioPage::makeUnique(theme::ThemeManifest& manifest) const
{
    if (!m_themeManager || !m_themeManager->findTheme(manifest.id)) return;
    int number = 2;
    // An ID has at most 48 characters, the number included.
    const auto id = [&] {
        const QString tail = QStringLiteral("-%1").arg(number);
        return manifest.id.left(48 - tail.size()) + tail;
    };
    while (m_themeManager->findTheme(id())) ++number;
    manifest.id = id();
    for (auto& name : manifest.name) name += QStringLiteral(" %1").arg(number);
}

void ThemeStudioPage::loadTemplateById(const QString& templateId)
{
    if (templateId == QLatin1String("__blank__") || !m_themeManager) {
        theme::ThemeManifest m = theme::ThemeManifest::builtinClassic();
        m.id = QStringLiteral("my-custom-theme");
        m.builtIn = false;
        m.sourceDir.clear();
        m.name = {{QStringLiteral("en"), QStringLiteral("My Custom Theme")}};
        m.description = {{QStringLiteral("en"), QStringLiteral("Created with Toolbox Theme Studio.")}};
        makeUnique(m);
        loadDraft(m);
        setStatus(tr("Loaded blank starter template."));
        return;
    }

    const auto found = m_themeManager->findTheme(templateId);
    if (!found.has_value()) return;
    theme::ThemeManifest copy = *found;
    if (copy.builtIn) {
        copy.id = ThemeStudioAudit::sanitizeSlug(copy.id + QStringLiteral("-custom"));
        copy.builtIn = false;
        copy.sourceDir.clear();
        const QString enName = copy.name.value(QStringLiteral("en"), copy.id);
        copy.name[QStringLiteral("en")] = enName + QStringLiteral(" Custom");
        if (copy.name.contains(QStringLiteral("zh_CN"))) {
            copy.name[QStringLiteral("zh_CN")] += QString::fromUtf8("（自定义）");
        }
        if (copy.name.contains(QStringLiteral("zh_TW"))) {
            copy.name[QStringLiteral("zh_TW")] += QString::fromUtf8("（自訂）");
        }
        makeUnique(copy);
    }
    loadDraft(copy);
    setStatus(tr("Loaded template '%1'.").arg(templateId));
}

void ThemeStudioPage::loadDraft(const theme::ThemeManifest& manifest)
{
    if (m_refreshTimer) m_refreshTimer->stop();
    m_draft = manifest;
    m_draft.builtIn = false;
    m_ownId = manifest.builtIn || manifest.sourceDir.isEmpty() ? QString() : manifest.id;
    syncUiFromDraft();
    updatePreviewsAndAudits();
    rememberSaved();
}

void ThemeStudioPage::rememberSaved()
{
    m_savedContent = contentOf(m_draft);
    const auto own = m_themeManager && !m_ownId.isEmpty() ? m_themeManager->findTheme(m_ownId) : std::nullopt;
    m_ownContent = own ? contentOf(*own) : QByteArray();
}

// A theme deleted or imported again elsewhere is no longer the one this draft came from.
void ThemeStudioPage::themesChanged()
{
    if (!m_ownId.isEmpty()) {
        const auto own = m_themeManager->findTheme(m_ownId);
        if (!own || contentOf(*own) != m_ownContent) m_ownId.clear();
    }
    fillTemplateMenu();
}

QList<ToolPage::Unfinished> ThemeStudioPage::unfinished() const
{
    if (contentOf(m_draft) == m_savedContent) return {};
    return {{tr("The changes to the theme '%1' were not saved and will be lost.").arg(m_draft.id)}};
}

void ThemeStudioPage::showPart(const int index)
{
    for (int i = 0; i < m_partPages.size(); ++i) if (i != index) m_partPages[i]->hide();
    ui::setVisibleInPage(m_partPages[index], true);
}

void ThemeStudioPage::syncUiFromDraft()
{
    m_syncing = true;
    m_idEdit->setText(m_draft.id);
    m_nameEnEdit->setText(m_draft.name.value(QStringLiteral("en")));
    m_nameZhCnEdit->setText(m_draft.name.value(QStringLiteral("zh_CN")));
    m_nameZhTwEdit->setText(m_draft.name.value(QStringLiteral("zh_TW")));
    m_descEnEdit->setText(m_draft.description.value(QStringLiteral("en")));
    m_authorEdit->setText(m_draft.author);
    m_versionEdit->setText(m_draft.version);

    if (const int idx = m_shellCombo->findData(m_draft.layout.shell); idx >= 0) m_shellCombo->setCurrentIndex(idx);
    if (const int idx = m_homeLayoutCombo->findData(m_draft.layout.homeLayout); idx >= 0) m_homeLayoutCombo->setCurrentIndex(idx);
    m_sidebarWidthSpin->setValue(m_draft.layout.sidebarWidth);
    if (const int idx = m_densityCombo->findData(m_draft.layout.density); idx >= 0) m_densityCombo->setCurrentIndex(idx);
    if (const int idx = m_typographyCombo->findData(m_draft.metrics.typography); idx >= 0) m_typographyCombo->setCurrentIndex(idx);
    if (const int idx = m_buttonStyleCombo->findData(m_draft.metrics.buttonStyle); idx >= 0) m_buttonStyleCombo->setCurrentIndex(idx);
    m_radiusSmSpin->setValue(m_draft.metrics.radiusSm);
    m_radiusMdSpin->setValue(m_draft.metrics.radiusMd);
    m_radiusLgSpin->setValue(m_draft.metrics.radiusLg);
    m_borderWidthSpin->setValue(m_draft.metrics.borderWidth);

    m_brandHexEdit->setText(m_draft.light.primary.name(QColor::HexRgb).toUpper());
    styleSwatch(m_brandSwatchBtn, m_draft.light.primary);
    m_qssEdit->setPlainText(m_draft.overrideQss);
    m_syncing = false;

    syncTokenEditorsFromDraft();
    syncAccentListFromDraft();
}

void ThemeStudioPage::syncTokenEditorsFromDraft()
{
    m_syncing = true;
    const theme::ThemePalette& pal = m_editingDarkPalette ? m_draft.dark : m_draft.light;
    for (const auto& row : m_tokenRows) {
        const QColor c = ThemeStudioAudit::tokenColor(pal, row.key);
        styleSwatch(row.swatch, c);
        row.hexEdit->setText(c.name(QColor::HexRgb).toUpper());
    }
    m_syncing = false;
}

void ThemeStudioPage::refreshSwatches()
{
    QColor brand;
    if (!ThemeStudioAudit::parseStrictHexColor(m_brandHexEdit->text(), &brand)) {
        brand = m_draft.light.primary;
    }
    styleSwatch(m_brandSwatchBtn, brand);
    const theme::ThemePalette& pal = m_editingDarkPalette ? m_draft.dark : m_draft.light;
    for (const auto& row : m_tokenRows) {
        styleSwatch(row.swatch, ThemeStudioAudit::tokenColor(pal, row.key));
    }
}

void ThemeStudioPage::syncAccentListFromDraft()
{
    m_accentList->clear();
    for (const auto& acc : m_draft.accents) {
        m_accentList->addItem(QStringLiteral("%1 (%2) — Light %3 / Dark %4")
            .arg(acc.name, acc.id, acc.light.name().toUpper(), acc.dark.name().toUpper()));
    }
}

void ThemeStudioPage::setTokenColor(const QString& key, const QColor& color)
{
    if (!color.isValid()) return;
    theme::ThemePalette& pal = m_editingDarkPalette ? m_draft.dark : m_draft.light;
    if (QColor* field = ThemeStudioAudit::mutableTokenField(pal, key)) {
        *field = color;
    }
    for (const auto& row : m_tokenRows) {
        if (row.key == key) {
            styleSwatch(row.swatch, color);
            if (row.hexEdit->text().trimmed().compare(color.name(QColor::HexRgb), Qt::CaseInsensitive) != 0) {
                const QSignalBlocker b(row.hexEdit);
                row.hexEdit->setText(color.name(QColor::HexRgb).toUpper());
            }
            break;
        }
    }
    scheduleAuditRefresh();
}

void ThemeStudioPage::scheduleAuditRefresh()
{
    if (m_refreshTimer) {
        m_refreshTimer->start();
    } else {
        updatePreviewsAndAudits();
    }
}

void ThemeStudioPage::applyContrastFix()
{
    ThemeStudioAudit::fixPaletteContrast(m_draft.light);
    ThemeStudioAudit::fixPaletteContrast(m_draft.dark);
    syncTokenEditorsFromDraft();
    updatePreviewsAndAudits();
}

void ThemeStudioPage::updatePreviewsAndAudits()
{
    if (m_refreshTimer) m_refreshTimer->stop();
    m_previewLight->setManifest(m_draft);
    m_previewDark->setManifest(m_draft);

    const auto report = ThemeStudioAudit::auditManifest(m_draft);
    const bool pass = report.allPass();
    const QString tag = pass ? tr("[AA PASS]") : tr("[AA FAIL]");
    const QString detail = pass
        ? tr("%1 %2/%3 pairs passed · min contrast %4:1")
              .arg(tag).arg(report.passCount).arg(report.totalPairs).arg(report.worstRatio, 0, 'f', 2)
        : tr("%1 %2/%3 pairs passed · lowest: %4 (%5:1)")
              .arg(tag).arg(report.passCount).arg(report.totalPairs)
              .arg(report.worstFailureLabel).arg(report.worstRatio, 0, 'f', 2);
    m_contrastSummary->setText(detail);
    ui::setTone(m_contrastSummary, pass ? ui::Tone::Success : ui::Tone::Danger);
    m_fixContrastBtn->setVisible(!pass);

    // Validate QSS live
    QString qssErr;
    if (m_draft.overrideQss.trimmed().isEmpty()) {
        m_qssStatus->setText(tr("No custom QSS override (optional)."));
        ui::setTone(m_qssStatus, ui::Tone::Secondary);
    } else if (theme::ThemePackage::validateSafeQss(m_draft.overrideQss, &qssErr)) {
        m_qssStatus->setText(tr("Safe QSS check passed."));
        ui::setTone(m_qssStatus, ui::Tone::Success);
    } else {
        m_qssStatus->setText(tr("Unsafe QSS blocked (ignored in live preview): %1").arg(qssErr));
        ui::setTone(m_qssStatus, ui::Tone::Danger);
    }

    m_jsonPreview->setPlainText(QString::fromUtf8(QJsonDocument(m_draft.toJson()).toJson(QJsonDocument::Indented)));

    if (m_tryOnActive) {
        updateTryOnPreview();
    }
}

void ThemeStudioPage::updateTryOnPreview()
{
    if (!m_themeManager) return;
    theme::ThemeManifest previewCopy = m_draft;
    if (!previewCopy.overrideQss.isEmpty() && !theme::ThemePackage::validateSafeQss(previewCopy.overrideQss)) {
        // Strip unsafe QSS so MainWindow never retains stale dirty QSS during preview.
        previewCopy.overrideQss.clear();
    }
    m_themeManager->setPreviewTheme(previewCopy);
}

void ThemeStudioPage::stopTryOnPreview()
{
    if (m_tryOnActive) {
        m_tryOnActive = false;
        if (m_tryOnBtn) {
            const QSignalBlocker blocker(m_tryOnBtn);
            m_tryOnBtn->setChecked(false);
            showTryOnState();
        }
    }
    if (m_themeManager && m_themeManager->isPreviewActive()) {
        m_themeManager->setPreviewTheme(std::nullopt);
    }
}

void ThemeStudioPage::showTryOnState()
{
    m_tryOnBtn->setText(m_tryOnBtn->isChecked() ? tr("Stop trying") : tr("Try on"));
    ui::setFlatIcon(m_tryOnBtn, m_tryOnBtn->isChecked() ? ElaIconType::EyeSlash : ElaIconType::Eye);
}

bool ThemeStudioPage::saveCurrentTheme(QString* error)
{
    if (!m_themeManager) {
        if (error) *error = tr("Theme manager is unavailable.");
        return false;
    }
    if (!theme::ThemeManifest::isValidId(m_draft.id)) {
        if (error) *error = tr("Theme ID must match [a-z0-9][a-z0-9_-]{0,47}.");
        return false;
    }
    if (!m_draft.overrideQss.isEmpty() && !theme::ThemePackage::validateSafeQss(m_draft.overrideQss, error)) {
        return false;
    }

    if (m_draft.id != m_ownId && m_themeManager->findTheme(m_draft.id)) {
        if (error) *error = tr("a theme with the ID '%1' exists already. Choose another ID, or open that theme from the templates to change it.").arg(m_draft.id);
        return false;
    }

    // Save first so try-on state stays intact on failure; then atomically activate without double flash.
    if (!m_themeManager->saveUserTheme(m_draft, error)) {
        return false;
    }
    m_ownId = m_draft.id;
    if (m_settings) {
        m_settings->setActiveThemeId(m_draft.id);
        m_settings->setActiveAccentId({});
    }
    m_themeManager->setActiveTheme(m_draft.id, {});
    rememberSaved();
    stopTryOnPreview();
    fillTemplateMenu();
    return true;
}

bool ThemeStudioPage::exportCurrentThemeToPath(const QString& destinationPath, QString* error)
{
    if (!theme::ThemeManifest::isValidId(m_draft.id)) {
        if (error) *error = tr("Theme ID must match [a-z0-9][a-z0-9_-]{0,47}.");
        return false;
    }
    if (!m_draft.overrideQss.isEmpty() && !theme::ThemePackage::validateSafeQss(m_draft.overrideQss, error)) {
        return false;
    }
    return theme::ThemePackage::exportPackage(m_draft, destinationPath, error);
}

void ThemeStudioPage::setStatus(const QString& text, const bool isError, const bool isSuccess)
{
    m_frame->setStatus(text, isError ? ui::Tone::Danger : (isSuccess ? ui::Tone::Success : ui::Tone::Secondary));
}

bool ThemeStudioPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_editors && event->type() == QEvent::Resize && m_tokenGrid) arrangeTokens();
    return ToolPage::eventFilter(watched, event);
}

}  // namespace theme_studio
