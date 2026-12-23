#include "SettingsPage.h"

#include "SettingsApiTab.h"
#include "SettingsNavigationTab.h"
#include "ThemeChoiceCard.h"
#include "ToolFrame.h"
#include "UiTheme.h"
#include "fun_progress/FunProgressBar.h"
#include "fun_progress/FunProgressCatalog.h"
#include "services/AppSettings.h"
#include "theme/ThemeManager.h"
#include "theme/ThemePackage.h"

#include <ElaComboBox.h>
#include <ElaFlowLayout.h>
#include <ElaScrollArea.h>
#include <ElaTheme.h>

#include <QAction>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {

QString sanitizeCloneBaseSlug(QString raw, const int maxLen)
{
    raw = raw.trimmed().toLower();
    raw.replace(QRegularExpression(QStringLiteral("[^a-z0-9_-]+")), QStringLiteral("-"));
    raw.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    if (raw.isEmpty() || !raw.at(0).isLetterOrNumber()) {
        raw = QStringLiteral("theme");
    }
    return raw.left(std::max(1, maxLen));
}

}  // namespace

SettingsPage::SettingsPage(AppSettings& settings, QWidget* parent,
                           const ToolRegistry* tools,
                           NavigationManager* navigation,
                           theme::ThemeManager* themeManager)
    : QWidget(parent),
      m_settings(settings),
      m_themeManager(themeManager ? themeManager : ui::themeManager())
{
    setObjectName(QStringLiteral("settingsPage"));
    auto [scroll, content, layout] = ui::makeToolPageScroll(this, {16, 14, 16, 20}, 12);
    m_scroll = scroll;
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->installEventFilter(this);
    content->setMinimumWidth(0);

    auto* header = new QHBoxLayout;
    header->setSpacing(12);
    m_title = ui::label({}, ui::kTitleSize, ui::Tone::Primary, content);
    m_title->setWordWrap(false);
    m_tabBar = new ui::Segmented(content);
    m_tabBar->add("settingsTabAppearance");
    m_tabBar->add("settingsTabApi");
    m_tabBar->add("settingsTabNavigation");
    header->addWidget(m_title);
    header->addWidget(m_tabBar);
    header->addStretch(1);
    layout->addLayout(header);

    m_tabs = new QStackedWidget(content);
    m_tabs->addWidget(buildAppearanceTab());
    m_apiTab = new SettingsApiTab(m_settings, this);
    m_tabs->addWidget(m_apiTab);
    m_navTab = new SettingsNavigationTab(
        m_settings, tools, navigation,
        [this](const QString& title, const QString& text) { return confirmDestructive(title, text); },
        this);
    connect(m_navTab, &SettingsNavigationTab::navigationResetRequested,
            this, &SettingsPage::navigationResetRequested);
    m_tabs->addWidget(m_navTab);
    layout->addWidget(m_tabs, 1);

    m_tabBar->onChanged = [this](const int index) { m_tabs->setCurrentIndex(index); };

    retranslate();
    synchronize();
    m_navTab->updateResponsiveLayout(m_scroll->viewport()->width());

    connect(m_language, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_settings.setLocale(m_language->currentData().toString())) {
            m_error->setText(tr("Could not load translation."));
            ui::setTone(m_error, ui::Tone::Danger);
            synchronize();
        } else {
            m_error->clear();
        }
    });
    connect(m_theme, &QComboBox::currentIndexChanged, this, [this] {
        m_settings.setThemePreference(m_theme->currentData().toString());
    });
    connect(&settings, &AppSettings::localeChanged, this, &SettingsPage::synchronize);
    connect(&settings, &AppSettings::themePreferenceChanged, this, &SettingsPage::synchronize);
    connect(&settings, &AppSettings::themeChanged, this, &SettingsPage::synchronize);
    connect(&settings, &AppSettings::activeThemeChanged, this, &SettingsPage::synchronizeThemeUi);
    connect(&settings, &AppSettings::progressBarStyleChanged, this, &SettingsPage::synchronize);
    if (m_themeManager) {
        connect(m_themeManager, &theme::ThemeManager::themesChanged, this, &SettingsPage::refreshThemeList);
        connect(m_themeManager, &theme::ThemeManager::activeThemeChanged, this, &SettingsPage::synchronizeThemeUi);
    }
    ui::onThemeChanged(this, [this] {
        refreshRules();
        const bool isDark = eTheme->getThemeMode() == ElaThemeType::Dark;
        for (auto* w : m_themeCards) {
            if (auto* card = dynamic_cast<ThemeChoiceCard*>(w)) {
                card->setDarkMode(isDark);
            }
        }
        if (m_navTab) m_navTab->updateButtonStates();
    });
}

QWidget* SettingsPage::buildAppearanceTab()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(14);

    // One group; every setting is a line of it, separated by thin rules.
    auto* group = ui::makeCard(page);
    auto* rows = new QVBoxLayout(group);
    rows->setContentsMargins(16, 6, 16, 6);
    rows->setSpacing(0);
    const auto addRule = [this, group, rows] {
        auto* rule = new QFrame(group);
        rule->setFixedHeight(1);
        rows->addWidget(rule);
        m_rules.append(rule);
    };
    const auto addRow = [group, rows](QLabel*& label, QWidget* control) {
        auto* host = new QWidget(group);
        auto* line = new QHBoxLayout(host);
        line->setContentsMargins(0, 7, 0, 7);
        line->setSpacing(12);
        label = ui::label({}, ui::kBodySize, ui::Tone::Primary, host);
        label->setWordWrap(false);
        line->addWidget(label);
        line->addStretch(1);
        // Selection boxes shrink before the page needs sideways scrolling.
        line->addWidget(control, qobject_cast<ElaComboBox*>(control) ? 4 : 0);
        rows->addWidget(host);
        return line;
    };
    const auto makeCombo = [group](const char* name) {
        auto* combo = new ElaComboBox(group);
        combo->setObjectName(name);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        combo->setMinimumWidth(130);
        combo->setMaximumWidth(230);
        return combo;
    };

    m_language = makeCombo("languageCombo");
    m_language->addItem(QString(), QStringLiteral("system"));
    m_language->addItem("English", "en");
    m_language->addItem(QString::fromUtf8("简体中文"), "zh_CN");
    m_language->addItem(QString::fromUtf8("繁體中文"), "zh_TW");
    addRow(m_languageLabel, m_language);
    addRule();

    m_theme = makeCombo("themeCombo");
    m_theme->addItem(QString(), QStringLiteral("system"));
    m_theme->addItem(QString(), QStringLiteral("light"));
    m_theme->addItem(QString(), QStringLiteral("dark"));
    addRow(m_themeLabel, m_theme);
    addRule();

    m_manageThemesBtn = ui::flatButton(group, "manageThemesButton", ElaIconType::None, ui::FlatKind::Outline);
    m_manageThemesBtn->setFixedHeight(28);
    auto* themeMenu = ui::themedMenu(m_manageThemesBtn);
    const auto addThemeAction = [this, themeMenu](const char* name) {
        auto* action = themeMenu->addAction(QString());
        action->setObjectName(name);
        action->setEnabled(m_themeManager != nullptr);
        return action;
    };
    m_openStudio = addThemeAction("openThemeStudioButton");
    themeMenu->addSeparator();
    m_importTheme = addThemeAction("importThemeButton");
    m_exportTheme = addThemeAction("exportThemeButton");
    m_cloneTheme = addThemeAction("cloneThemeButton");
    m_deleteTheme = addThemeAction("deleteThemeButton");
    m_manageThemesBtn->setMenu(themeMenu);
    addRow(m_uiThemeLabel, m_manageThemesBtn);
    connect(m_openStudio, &QAction::triggered, this, &SettingsPage::openThemeStudioRequested);

    m_themeCardHost = new QWidget(group);
    m_themeCardHost->setObjectName(QStringLiteral("uiThemeCardPicker"));
    m_themeCardLayout = new ElaFlowLayout(m_themeCardHost, 0, 8, 8);
    m_themeCardLayout->setContentsMargins(0, 0, 0, 4);
    m_themeCardHost->installEventFilter(this);
    rows->addWidget(m_themeCardHost);
    m_uiThemeDesc = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, group);
    m_uiThemeDesc->setContentsMargins(0, 0, 0, 4);
    rows->addWidget(m_uiThemeDesc);
    m_uiThemeStatus = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, group);
    m_uiThemeStatus->setObjectName(QStringLiteral("uiThemeStatus"));
    m_uiThemeStatus->setContentsMargins(0, 0, 0, 4);
    m_uiThemeStatus->hide();
    rows->addWidget(m_uiThemeStatus);
    addRule();

    m_uiAccentCombo = makeCombo("uiAccentCombo");
    m_accentRow = addRow(m_uiAccentLabel, m_uiAccentCombo)->parentWidget();
    addRule();
    m_accentRule = m_rules.last();

    m_openProgressGalleryBtn = ui::flatButton(group, "openProgressGalleryButton");
    m_openProgressGalleryBtn->setFixedHeight(28);
    m_progressStyleCombo = makeCombo("progressBarStyleCombo");
    addRow(m_progressStyleLabel, m_progressStyleCombo);
    m_progressPreview = new ui::FunProgressBar(group, ui::FunProgressBar::DisplayMode::Inline);
    m_progressPreview->setObjectName(QStringLiteral("settingsProgressPreview"));
    m_progressPreview->setRange(0, 0);
    auto* previewLine = new QHBoxLayout;
    previewLine->setContentsMargins(0, 0, 0, 6);
    previewLine->setSpacing(12);
    previewLine->addWidget(m_progressPreview, 1);
    previewLine->addWidget(m_openProgressGalleryBtn);
    rows->addLayout(previewLine);
    layout->addWidget(group);

    connect(m_progressStyleCombo, &QComboBox::currentIndexChanged, this, [this] {
        const QString styleId = m_progressStyleCombo->currentData().toString();
        if (!styleId.isEmpty()) {
            m_settings.setProgressBarStyle(styleId);
        }
    });
    connect(m_openProgressGalleryBtn, &QPushButton::clicked,
            this, &SettingsPage::openProgressGalleryRequested);

    m_error = ui::label({}, 10, ui::Tone::Danger, page);
    layout->addWidget(m_error);
    layout->addStretch(1);

    connect(m_uiAccentCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_themeManager || !m_uiAccentCombo->isEnabled()) return;
        const QString accentId = m_uiAccentCombo->currentData().toString();
        m_settings.setActiveAccentId(accentId);
        m_themeManager->setActiveAccent(accentId);
    });
    connect(m_importTheme, &QAction::triggered, this, [this] {
        if (!m_themeManager) return;
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Import UI Theme Package"), {}, tr("Toolbox Theme Packages (*.tbtheme *.zip)"));
        if (path.isEmpty()) return;

        const auto inspected = theme::ThemePackage::inspectPackage(path);
        if (!inspected.ok) {
            showThemeStatus(tr("Import failed: %1").arg(inspected.error), ui::Tone::Danger);
            return;
        }
        if (const auto existing = m_themeManager->findTheme(inspected.manifest.id); existing && !existing->builtIn) {
            if (!confirmDestructive(
                    tr("Overwrite Custom Theme"),
                    tr("A custom theme named '%1' already exists. Overwrite it?")
                        .arg(existing->localizedName(m_settings.locale())))) {
                return;
            }
        }

        QString err;
        const auto imported = m_themeManager->importPackage(path, &err);
        if (!imported) {
            showThemeStatus(tr("Import failed: %1").arg(err), ui::Tone::Danger);
            return;
        }
        m_settings.setActiveThemeId(imported->id);
        m_settings.setActiveAccentId({});
        m_themeManager->setActiveTheme(imported->id, {});
        refreshThemeList();
        showThemeStatus(tr("Imported and activated theme: %1").arg(imported->localizedName(m_settings.locale())), ui::Tone::Success);
    });
    connect(m_cloneTheme, &QAction::triggered, this, [this] {
        if (!m_themeManager) return;
        const QString sourceId = m_themeManager->activeThemeId();
        const auto sourceTheme = m_themeManager->findTheme(sourceId);
        const QString sourceName = sourceTheme
            ? sourceTheme->localizedName(m_settings.locale())
            : m_themeManager->activeTheme().localizedName(m_settings.locale());
        bool ok = false;
        const QString newName = QInputDialog::getText(
            this, tr("Clone Theme"), tr("Name for your custom copy:"), QLineEdit::Normal,
            sourceName + tr(" Copy"), &ok).trimmed();
        if (!ok || newName.isEmpty()) return;

        // Keep total ID length <= 48 chars including "-custom" and any numeric suffix.
        const QString suffixTag = QStringLiteral("-custom");
        QString candidateId = sanitizeCloneBaseSlug(sourceId, 48 - suffixTag.size()) + suffixTag;
        for (int n = 2; m_themeManager->findTheme(candidateId).has_value() && n < 100; ++n) {
            const QString num = QString::number(n);
            candidateId = sanitizeCloneBaseSlug(sourceId, 48 - suffixTag.size() - num.size()) + suffixTag + num;
        }
        QString err;
        const auto cloned = m_themeManager->cloneTheme(sourceId, candidateId, newName, &err);
        if (!cloned) {
            showThemeStatus(tr("Clone failed: %1").arg(err), ui::Tone::Danger);
            return;
        }
        m_settings.setActiveThemeId(cloned->id);
        m_settings.setActiveAccentId({});
        m_themeManager->setActiveTheme(cloned->id, {});
        refreshThemeList();
        showThemeStatus(tr("Created custom theme %1 in %2").arg(cloned->id, cloned->sourceDir), ui::Tone::Success);
    });
    connect(m_exportTheme, &QAction::triggered, this, [this] {
        if (!m_themeManager || m_themeManager->isPreviewActive()) return;
        const QString id = m_themeManager->activeThemeId();
        const QString dest = QFileDialog::getSaveFileName(
            this, tr("Export Theme Package"), id + QStringLiteral(".tbtheme"),
            tr("Toolbox Theme Package (*.tbtheme)"));
        if (dest.isEmpty()) return;
        QString err;
        if (!m_themeManager->exportTheme(id, dest, &err)) {
            showThemeStatus(tr("Export failed: %1").arg(err), ui::Tone::Danger);
            return;
        }
        showThemeStatus(tr("Exported theme package to %1").arg(dest), ui::Tone::Success);
    });
    connect(m_deleteTheme, &QAction::triggered, this, [this] {
        if (!m_themeManager || m_themeManager->isPreviewActive()) return;
        const QString id = m_themeManager->activeThemeId();
        const auto saved = m_themeManager->findTheme(id);
        if (!saved || saved->builtIn) return;
        if (!confirmDestructive(
                tr("Delete Custom Theme"),
                tr("Delete custom theme '%1'? This cannot be undone.")
                    .arg(saved->localizedName(m_settings.locale())))) {
            return;
        }
        QString err;
        if (!m_themeManager->deleteUserTheme(id, &err)) {
            showThemeStatus(tr("Delete failed: %1").arg(err), ui::Tone::Danger);
            return;
        }
        m_settings.setActiveThemeId(m_themeManager->activeThemeId());
        m_settings.setActiveAccentId(m_themeManager->activeAccentId());
        refreshThemeList();
        showThemeStatus(tr("Removed custom theme %1.").arg(id), ui::Tone::Secondary);
    });

    refreshRules();
    return page;
}

void SettingsPage::refreshRules()
{
    const auto style = QStringLiteral("background: %1; border: none;").arg(ui::activePalette().border.name());
    for (auto* rule : m_rules) rule->setStyleSheet(style);
}

void SettingsPage::showThemeStatus(const QString& text, const ui::Tone tone)
{
    m_uiThemeStatus->setText(text);
    ui::setTone(m_uiThemeStatus, tone);
    m_uiThemeStatus->setVisible(!text.isEmpty());
}

bool SettingsPage::confirmDestructive(const QString& title, const QString& text) const
{
    if (window() && window()->testAttribute(Qt::WA_DontShowOnScreen)) {
        return true;
    }
    return QMessageBox::question(
               const_cast<SettingsPage*>(this), title, text,
               QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        == QMessageBox::Yes;
}

void SettingsPage::refreshNavigationView()
{
    if (m_navTab) m_navTab->refreshNavigationView();
}

void SettingsPage::updateThemeCardSizing()
{
    if (!m_themeCardHost || m_themeCards.isEmpty()) return;
    const int avail = m_themeCardHost->width() > 0
        ? m_themeCardHost->width()
        : (m_scroll && m_scroll->viewport()->width() > 0 ? m_scroll->viewport()->width() - 80 : 0);
    if (avail <= 0) return;

    // The preview inside a card needs 148 px. Never leave one of five cards alone in a row.
    constexpr int gap = 8, narrowest = 148;
    const int count = static_cast<int>(m_themeCards.size());
    int cols = std::clamp((avail + gap) / (narrowest + gap), 1, count);
    if (cols == 4 && count == 5) cols = 3;
    const int cardW = std::clamp((avail - 4 - gap * (cols - 1)) / cols, 138, 210);
    for (auto* w : m_themeCards) {
        if (w) w->setFixedWidth(cardW);
    }
}

void SettingsPage::refreshThemeList()
{
    if (!m_themeManager) return;

    if (m_themeCardLayout) {
        for (auto* card : m_themeCards) {
            m_themeCardLayout->removeWidget(card);
            card->setObjectName(QString());
            card->hide();
            card->setParent(nullptr);
            card->deleteLater();
        }
        m_themeCards.clear();
    }

    const QString loc = m_settings.locale();
    const QString activeId = m_themeManager->activeThemeId();
    const bool isDark = eTheme->getThemeMode() == ElaThemeType::Dark;

    for (const auto& t : m_themeManager->themes()) {
        const QString displayName = t.localizedName(loc);

        if (m_themeCardLayout && m_themeCardHost) {
            auto* card = new ThemeChoiceCard(t, displayName, t.id == activeId, isDark, m_themeCardHost);
            const QString author = t.author.isEmpty() ? tr("Unknown author") : t.author;
            card->setToolTip(QStringLiteral("%1 (%2)\n%3").arg(displayName, t.builtIn ? tr("Built-in") : tr("Custom"),
                tr("Author: %1 · Version %2 · Shell: %3")
                    .arg(author, t.version, ThemeChoiceCard::localizedShellName(t.layout.shell))));
            const QString tid = t.id;
            card->onClicked = [this, tid] {
                if (!m_themeManager) return;
                m_settings.setActiveThemeId(tid);
                m_settings.setActiveAccentId({});
                m_themeManager->setActiveTheme(tid, {});
            };
            m_themeCardLayout->addWidget(card);
            m_themeCards.append(card);
        }
    }
    m_lastThemeListLocale = loc;
    m_themeCardsBuilt = true;
    if (m_themeCardHost) m_themeCardHost->setVisible(!m_themeCards.isEmpty());
    updateThemeCardSizing();
    synchronizeThemeUi();
}

void SettingsPage::synchronizeThemeUi()
{
    if (!m_themeManager) return;
    const bool previewActive = m_themeManager->isPreviewActive();
    const QString savedId = m_themeManager->activeThemeId();
    const auto savedOpt = m_themeManager->findTheme(savedId);
    const theme::ThemeManifest active = savedOpt.value_or(m_themeManager->activeTheme());

    const bool isDark = eTheme->getThemeMode() == ElaThemeType::Dark;
    for (auto* w : m_themeCards) {
        if (auto* card = dynamic_cast<ThemeChoiceCard*>(w)) {
            card->setActive(card->themeId() == savedId);
            card->setDarkMode(isDark);
        }
    }
    {
        const QSignalBlocker blocker(m_uiAccentCombo);
        m_uiAccentCombo->clear();
        m_uiAccentCombo->addItem(tr("Theme default"), QString());
        for (const auto& acc : active.accents) {
            m_uiAccentCombo->addItem(acc.name.isEmpty() ? acc.id : acc.name, acc.id);
        }
        m_uiAccentCombo->setCurrentIndex(std::max(0, m_uiAccentCombo->findData(m_themeManager->activeAccentId())));
        m_uiAccentCombo->setEnabled(!previewActive && !active.accents.isEmpty());
        m_accentRow->setVisible(!active.accents.isEmpty());
        m_accentRule->setVisible(!active.accents.isEmpty());
    }
    const QString desc = active.localizedDescription(m_settings.locale());
    m_uiThemeDesc->setText(desc);
    m_uiThemeDesc->setVisible(!desc.isEmpty());
    m_deleteTheme->setEnabled(!previewActive && !active.builtIn);
    m_exportTheme->setEnabled(!previewActive);
}

void SettingsPage::populateProgressStyleCombo()
{
    if (!m_progressStyleCombo) return;
    const QSignalBlocker blocker(m_progressStyleCombo);
    m_progressStyleCombo->clear();
    m_progressStyleCombo->addItem(tr("Random Fun (Default)"), QStringLiteral("random"));
    m_progressStyleCombo->addItem(tr("Classic Minimal"), QStringLiteral("classic"));
    for (const auto& info : ui::allFunProgressStyles()) {
        const QString label = QStringLiteral("%1 · %2")
            .arg(info.index, 2, 10, QLatin1Char('0'))
            .arg(ui::localizedFunProgressName(info));
        m_progressStyleCombo->addItem(label, info.id);
    }
    const int idx = m_progressStyleCombo->findData(m_settings.progressBarStyle());
    m_progressStyleCombo->setCurrentIndex(std::max(0, idx));
}

void SettingsPage::synchronize()
{
    const QSignalBlocker languageBlock(m_language);
    m_language->setCurrentIndex(m_language->findData(m_settings.localePreference()));
    const QSignalBlocker themeBlock(m_theme);
    m_theme->setCurrentIndex(m_theme->findData(m_settings.themePreference()));
    if (m_progressStyleCombo) {
        const QSignalBlocker progBlock(m_progressStyleCombo);
        const int idx = m_progressStyleCombo->findData(m_settings.progressBarStyle());
        if (idx >= 0) m_progressStyleCombo->setCurrentIndex(idx);
    }

    if (!m_themeCardsBuilt || m_lastThemeListLocale != m_settings.locale()) {
        refreshThemeList();
    } else {
        synchronizeThemeUi();
    }
}

void SettingsPage::retranslate()
{
    const QSignalBlocker blocker(m_language);
    const QSignalBlocker themeBlocker(m_theme);
    m_title->setText(tr("Settings"));
    m_tabBar->setText(0, tr("Appearance"));
    m_tabBar->setText(1, tr("AI services"));
    m_tabBar->setText(2, tr("Sidebar"));

    m_languageLabel->setText(tr("Display Language"));
    m_language->setItemText(0, tr("Follow system"));
    m_themeLabel->setText(tr("Light or dark"));
    m_theme->setItemText(0, tr("Follow system"));
    m_theme->setItemText(1, tr("Light"));
    m_theme->setItemText(2, tr("Dark"));

    m_uiThemeLabel->setText(tr("Theme"));
    m_uiAccentLabel->setText(tr("Accent preset"));
    m_manageThemesBtn->setText(tr("Manage themes"));
    m_openStudio->setText(tr("Open Theme Studio"));
    m_importTheme->setText(tr("Import .tbtheme…"));
    m_exportTheme->setText(tr("Export .tbtheme…"));
    m_cloneTheme->setText(tr("Clone as custom"));
    m_deleteTheme->setText(tr("Delete this custom theme"));

    m_progressStyleLabel->setText(tr("Loading Progress Bar"));
    m_progressStyleLabel->setToolTip(tr("Applies to long-running tool tasks. Real progress percentage is always shown accurately."));
    m_openProgressGalleryBtn->setText(tr("Open Progress Gallery"));
    populateProgressStyleCombo();

    if (m_apiTab) m_apiTab->retranslate();
    if (m_navTab) m_navTab->retranslate();
    refreshThemeList();
}

void SettingsPage::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) retranslate();
}

bool SettingsPage::eventFilter(QObject* watched, QEvent* event)
{
    if (m_scroll && watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        const auto* re = static_cast<QResizeEvent*>(event);
        if (m_navTab) m_navTab->updateResponsiveLayout(re->size().width());
    }
    // The cards depend on the width of their own row, which changes after the page's.
    if (m_themeCardHost && watched == m_themeCardHost && event->type() == QEvent::Resize
        && static_cast<QResizeEvent*>(event)->size().width() != static_cast<QResizeEvent*>(event)->oldSize().width()) {
        updateThemeCardSizing();
    }
    return QWidget::eventFilter(watched, event);
}
