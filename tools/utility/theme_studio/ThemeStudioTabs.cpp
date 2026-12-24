#include "ThemeStudioPage.h"

#include "ThemeStudioAudit.h"
#include "WrapLayout.h"
#include "theme/ThemeColorMath.h"

#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>

#include <QColorDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace theme_studio {
namespace {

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

QWidget* ThemeStudioPage::buildIdentityPart()
{
    auto* page = new QWidget(m_frame->content());
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    auto* form = ui::makeForm();
    layout->addLayout(form);
    auto* more = new ui::MoreOptions(page);
    auto* moreForm = ui::makeForm();
    more->box()->setLayout(moreForm);
    layout->addWidget(more);

    const auto addField = [](QFormLayout* into, QLabel*& name, QWidget* field, const char* objectName) {
        name = ui::label({}, ui::kBodySize, ui::Tone::Secondary, field->parentWidget());
        field->setObjectName(QString::fromLatin1(objectName));
        into->addRow(name, field);
    };
    const auto addEdit = [&](QFormLayout* into, QWidget* parent, QLabel*& name, ElaLineEdit*& edit, const char* objectName) {
        edit = new ElaLineEdit(parent);
        edit->setMinimumWidth(140);
        addField(into, name, edit, objectName);
    };
    const auto addChoice = [&](QLabel*& name, ElaComboBox*& combo, const char* objectName, const std::initializer_list<const char*> values) {
        combo = new ElaComboBox(page);
        for (const char* value : values) combo->addItem(QString(), QString::fromLatin1(value));
        addField(form, name, combo, objectName);
    };
    const auto addNumber = [&](QLabel*& name, ElaSpinBox*& spin, const char* objectName, const int low, const int high) {
        spin = new ElaSpinBox(more->box());
        spin->setRange(low, high);
        spin->setSuffix(QStringLiteral(" px"));
        addField(moreForm, name, spin, objectName);
    };
    addEdit(form, page, m_nameEnLabel, m_nameEnEdit, "studioNameEnEdit");
    addEdit(form, page, m_idLabel, m_idEdit, "studioIdEdit");
    addChoice(m_shellLabel, m_shellCombo, "studioShellCombo", {"classic", "workbench", "top-nav", "rail-drawer", "inset-canvas", "sidebar"});
    addChoice(m_homeLayoutLabel, m_homeLayoutCombo, "studioHomeLayoutCombo", {"cards", "workbench", "chapters", "matrix", "bento", "list"});
    addChoice(m_densityLabel, m_densityCombo, "studioDensityCombo", {"compact", "comfortable", "spacious"});
    addChoice(m_typographyLabel, m_typographyCombo, "studioTypographyCombo", {"sans", "serif", "mono"});
    addChoice(m_buttonStyleLabel, m_buttonStyleCombo, "studioButtonStyleCombo", {"fluent", "flat", "industrial", "pill"});

    addNumber(m_sidebarWidthLabel, m_sidebarWidthSpin, "studioSidebarWidthSpin", 180, 320);
    addNumber(m_radiusSmLabel, m_radiusSmSpin, "studioRadiusSmSpin", 0, 16);
    addNumber(m_radiusMdLabel, m_radiusMdSpin, "studioRadiusMdSpin", 0, 20);
    addNumber(m_radiusLgLabel, m_radiusLgSpin, "studioRadiusLgSpin", 0, 24);
    addNumber(m_borderWidthLabel, m_borderWidthSpin, "studioBorderWidthSpin", 0, 3);
    addEdit(moreForm, more->box(), m_nameZhCnLabel, m_nameZhCnEdit, "studioNameZhCnEdit");
    addEdit(moreForm, more->box(), m_nameZhTwLabel, m_nameZhTwEdit, "studioNameZhTwEdit");
    addEdit(moreForm, more->box(), m_descEnLabel, m_descEnEdit, "studioDescEnEdit");
    addEdit(moreForm, more->box(), m_authorLabel, m_authorEdit, "studioAuthorEdit");
    addEdit(moreForm, more->box(), m_versionLabel, m_versionEdit, "studioVersionEdit");

    auto bindText = [this](ElaLineEdit* edit, auto setter) {
        connect(edit, &QLineEdit::textChanged, this, [this, setter](const QString& text) {
            if (m_syncing) return;
            setter(text);
            scheduleAuditRefresh();
        });
    };
    bindText(m_idEdit, [this](const QString& t) { m_draft.id = t.trimmed(); });
    bindText(m_nameEnEdit, [this](const QString& t) { m_draft.name[QStringLiteral("en")] = t.trimmed(); });
    bindText(m_nameZhCnEdit, [this](const QString& t) {
        if (t.trimmed().isEmpty()) m_draft.name.remove(QStringLiteral("zh_CN"));
        else m_draft.name[QStringLiteral("zh_CN")] = t.trimmed();
    });
    bindText(m_nameZhTwEdit, [this](const QString& t) {
        if (t.trimmed().isEmpty()) m_draft.name.remove(QStringLiteral("zh_TW"));
        else m_draft.name[QStringLiteral("zh_TW")] = t.trimmed();
    });
    bindText(m_descEnEdit, [this](const QString& t) { m_draft.description[QStringLiteral("en")] = t.trimmed(); });
    bindText(m_authorEdit, [this](const QString& t) { m_draft.author = t.trimmed(); });
    bindText(m_versionEdit, [this](const QString& t) { m_draft.version = t.trimmed(); });

    connect(m_shellCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_draft.layout.shell = m_shellCombo->currentData().toString();
        scheduleAuditRefresh();
    });
    connect(m_homeLayoutCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_draft.layout.homeLayout = m_homeLayoutCombo->currentData().toString();
        scheduleAuditRefresh();
    });
    connect(m_sidebarWidthSpin, &ElaSpinBox::valueChanged, this, [this](const int v) {
        if (m_syncing) return;
        m_draft.layout.sidebarWidth = v;
        scheduleAuditRefresh();
    });
    connect(m_densityCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_draft.layout.density = m_densityCombo->currentData().toString();
        scheduleAuditRefresh();
    });
    connect(m_typographyCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_draft.metrics.typography = m_typographyCombo->currentData().toString();
        scheduleAuditRefresh();
    });
    connect(m_buttonStyleCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_syncing) return;
        m_draft.metrics.buttonStyle = m_buttonStyleCombo->currentData().toString();
        m_draft.metrics.shadowStyle = (m_draft.metrics.buttonStyle == QLatin1String("fluent"))
            ? QStringLiteral("subtle")
            : QStringLiteral("none");
        scheduleAuditRefresh();
    });
    connect(m_radiusSmSpin, &ElaSpinBox::valueChanged, this, [this](const int v) {
        if (m_syncing) return;
        m_draft.metrics.radiusSm = v;
        scheduleAuditRefresh();
    });
    connect(m_radiusMdSpin, &ElaSpinBox::valueChanged, this, [this](const int v) {
        if (m_syncing) return;
        m_draft.metrics.radiusMd = v;
        scheduleAuditRefresh();
    });
    connect(m_radiusLgSpin, &ElaSpinBox::valueChanged, this, [this](const int v) {
        if (m_syncing) return;
        m_draft.metrics.radiusLg = v;
        scheduleAuditRefresh();
    });
    connect(m_borderWidthSpin, &ElaSpinBox::valueChanged, this, [this](const int v) {
        if (m_syncing) return;
        m_draft.metrics.borderWidth = v;
        scheduleAuditRefresh();
    });

    return page;
}

QWidget* ThemeStudioPage::buildColorsPart()
{
    auto* page = new QWidget(m_frame->content());
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(ui::activeDensity().gap);

    auto generator = ui::makePane(page);
    m_generatorHeading = generator.title;
    auto* genRow = new ui::WrapLayout(8, 6);
    m_brandSwatchBtn = new QToolButton(generator.widget);
    m_brandSwatchBtn->setObjectName(QStringLiteral("studioBrandPickBtn"));
    m_brandSwatchBtn->setFixedSize(32, 32);
    m_brandSwatchBtn->setCursor(Qt::PointingHandCursor);
    styleSwatch(m_brandSwatchBtn, QColor(QStringLiteral("#2563EB")));

    m_brandHexEdit = new ElaLineEdit(generator.widget);
    m_brandHexEdit->setObjectName(QStringLiteral("studioBrandHexEdit"));
    m_brandHexEdit->setFont(ui::monoFont(9));
    m_brandHexEdit->setText(QStringLiteral("#2563EB"));
    m_brandHexEdit->setFixedWidth(104);

    m_greyTempCombo = new ElaComboBox(generator.widget);
    m_greyTempCombo->setObjectName(QStringLiteral("studioGreyTempCombo"));
    m_greyTempCombo->addItem(QString(), static_cast<int>(theme::GreyTemperature::Cool));
    m_greyTempCombo->addItem(QString(), static_cast<int>(theme::GreyTemperature::Neutral));
    m_greyTempCombo->addItem(QString(), static_cast<int>(theme::GreyTemperature::Warm));

    m_greyLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, generator.widget);
    m_greyLabel->setWordWrap(false);
    m_generateBtn = ui::flatButton(generator.widget, "studioGeneratePaletteBtn", ElaIconType::WandMagicSparkles, ui::FlatKind::Outline);

    genRow->addGroup({m_brandSwatchBtn, m_brandHexEdit});
    genRow->addGroup({m_greyLabel, m_greyTempCombo});
    genRow->addWidget(m_generateBtn);
    generator.body->addLayout(genRow);
    layout->addWidget(generator.widget);

    connect(m_brandHexEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        QColor c;
        if (ThemeStudioAudit::parseStrictHexColor(text, &c)) {
            styleSwatch(m_brandSwatchBtn, c);
        }
    });
    connect(m_brandSwatchBtn, &QToolButton::clicked, this, [this] {
        QColor current;
        if (!ThemeStudioAudit::parseStrictHexColor(m_brandHexEdit->text(), &current)) {
            current = QColor(QStringLiteral("#2563EB"));
        }
        const QColor picked = QColorDialog::getColor(current, this, tr("Choose Brand Primary Color"));
        if (picked.isValid()) {
            m_brandHexEdit->setText(picked.name(QColor::HexRgb).toUpper());
        }
    });
    connect(m_generateBtn, &QPushButton::clicked, this, [this] {
        QColor brand;
        if (!ThemeStudioAudit::parseStrictHexColor(m_brandHexEdit->text(), &brand)) {
            setStatus(tr("Please enter a valid #RRGGBB brand hex color."), true);
            return;
        }
        const auto temp = static_cast<theme::GreyTemperature>(m_greyTempCombo->currentData().toInt());
        m_draft.light = theme::ThemePalette::generateFromBrand(brand, temp, false);
        m_draft.dark = theme::ThemePalette::generateFromBrand(brand, temp, true);
        syncTokenEditorsFromDraft();
        updatePreviewsAndAudits();
        setStatus(tr("Generated Light and Dark semantic palettes from %1.").arg(brand.name().toUpper()), false, true);
    });

    auto tokens = ui::makePane(page);
    m_tokensHeading = tokens.title;
    m_tokenSide = new ui::Segmented(tokens.widget);
    m_tokenSide->add("studioEditLightBtn");
    m_tokenSide->add("studioEditDarkBtn");
    tokens.header->addWidget(m_tokenSide);
    m_tokenGrid = new QGridLayout;
    m_tokenGrid->setSpacing(8);
    for (const auto& def : ThemeStudioAudit::tokenDefinitions()) {
        auto* cell = new QWidget(tokens.widget);
        auto* cellRow = new QHBoxLayout(cell);
        cellRow->setContentsMargins(0, 0, 0, 0);
        cellRow->setSpacing(6);
        auto* lbl = ui::label(tr(def.labelSource), ui::kNoteSize, ui::Tone::Secondary, cell);
        lbl->setWordWrap(false);
        auto* swatch = new QToolButton(cell);
        swatch->setFixedSize(26, 26);
        swatch->setCursor(Qt::PointingHandCursor);
        auto* edit = new ElaLineEdit(cell);
        edit->setObjectName(QStringLiteral("studioToken_") + def.key);
        edit->setFont(ui::monoFont(9));
        edit->setFixedWidth(92);
        cellRow->addWidget(lbl, 1);
        cellRow->addWidget(swatch);
        cellRow->addWidget(edit);

        const QString key = def.key;
        m_tokenRows.append({key, def.labelSource, lbl, swatch, edit, cell});

        connect(swatch, &QToolButton::clicked, this, [this, key] {
            const theme::ThemePalette& pal = m_editingDarkPalette ? m_draft.dark : m_draft.light;
            const QColor cur = ThemeStudioAudit::tokenColor(pal, key);
            const QColor picked = QColorDialog::getColor(cur, this, tr("Pick color for %1").arg(key));
            if (picked.isValid()) {
                setTokenColor(key, picked);
            }
        });
        connect(edit, &QLineEdit::textEdited, this, [this, key](const QString& text) {
            if (m_syncing) return;
            QColor parsed;
            if (ThemeStudioAudit::parseStrictHexColor(text, &parsed)) {
                setTokenColor(key, parsed);
            }
        });
    }
    tokens.body->addLayout(m_tokenGrid);
    layout->addWidget(tokens.widget);

    m_tokenSide->onChanged = [this](const int side) {
        m_editingDarkPalette = side == 1;
        syncTokenEditorsFromDraft();
    };

    auto accents = ui::makePane(page);
    m_accentsHeading = accents.title;
    m_accentList = new QListWidget(accents.widget);
    m_accentList->setObjectName(QStringLiteral("studioAccentList"));
    m_accentList->setFixedHeight(84);
    accents.body->addWidget(m_accentList);
    m_removeAccentBtn = ui::flatButton(accents.widget, "studioRemoveAccentBtn", ElaIconType::TrashCan);
    accents.header->addWidget(m_removeAccentBtn);
    const auto showRemove = [this] { m_removeAccentBtn->setVisible(m_accentList->currentRow() >= 0); };
    showRemove();
    connect(m_accentList, &QListWidget::currentRowChanged, this, showRemove);

    auto* accRow = new ui::WrapLayout(8, 6);
    m_accentNameEdit = new ElaLineEdit(accents.widget);
    m_accentNameEdit->setObjectName(QStringLiteral("studioAccentNameEdit"));
    m_accentNameEdit->setMinimumWidth(140);
    m_accentLightEdit = new ElaLineEdit(accents.widget);
    m_accentLightEdit->setObjectName(QStringLiteral("studioAccentLightEdit"));
    m_accentLightEdit->setFont(ui::monoFont(9));
    m_accentLightEdit->setFixedWidth(92);
    m_accentDarkEdit = new ElaLineEdit(accents.widget);
    m_accentDarkEdit->setObjectName(QStringLiteral("studioAccentDarkEdit"));
    m_accentDarkEdit->setFont(ui::monoFont(9));
    m_accentDarkEdit->setFixedWidth(92);
    m_addAccentBtn = ui::flatButton(accents.widget, "studioAddAccentBtn", ElaIconType::Plus);
    accRow->addWidget(m_accentNameEdit);
    accRow->addWidget(m_accentLightEdit);
    accRow->addWidget(m_accentDarkEdit);
    accRow->addWidget(m_addAccentBtn);
    accents.body->addLayout(accRow);
    layout->addWidget(accents.widget);

    connect(m_addAccentBtn, &QPushButton::clicked, this, [this] {
        const QString name = m_accentNameEdit->text().trimmed();
        QColor lc, dc;
        if (name.isEmpty()
            || !ThemeStudioAudit::parseStrictHexColor(m_accentLightEdit->text(), &lc)
            || !ThemeStudioAudit::parseStrictHexColor(m_accentDarkEdit->text(), &dc)) {
            setStatus(tr("Enter accent name plus valid Light and Dark #RRGGBB colors."), true);
            return;
        }
        theme::ThemeAccentPreset preset;
        preset.id = ThemeStudioAudit::uniqueAccentSlug(name, m_draft.accents);
        preset.name = name;
        preset.light = lc;
        preset.lightHover = theme::ThemeColorMath::blend(lc, Qt::black, 0.14);
        preset.dark = dc;
        preset.darkHover = theme::ThemeColorMath::blend(dc, Qt::white, 0.14);
        m_draft.accents.append(preset);
        m_accentNameEdit->clear();
        syncAccentListFromDraft();
        updatePreviewsAndAudits();
    });
    connect(m_removeAccentBtn, &QPushButton::clicked, this, [this] {
        const int row = m_accentList->currentRow();
        if (row < 0 || row >= m_draft.accents.size()) return;
        m_draft.accents.removeAt(row);
        syncAccentListFromDraft();
        updatePreviewsAndAudits();
    });

    return page;
}

QWidget* ThemeStudioPage::buildQssPart()
{
    auto* page = new QWidget(m_frame->content());
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(ui::activeDensity().gap);

    auto style = ui::makePane(page);
    m_qssHeading = style.title;
    m_qssHint = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, style.widget);
    m_qssEdit = new QPlainTextEdit(style.widget);
    m_qssEdit->setObjectName(QStringLiteral("studioQssEdit"));
    m_qssEdit->setFont(ui::monoFont(ui::kNoteSize));
    m_qssEdit->setFixedHeight(130);
    m_qssStatus = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, style.widget);
    m_qssStatus->setObjectName(QStringLiteral("studioQssStatus"));
    style.body->addWidget(m_qssHint);
    style.body->addWidget(m_qssEdit);
    style.body->addWidget(m_qssStatus);
    layout->addWidget(style.widget);

    auto json = ui::makePane(page);
    m_jsonHeading = json.title;
    m_jsonPreview = new QPlainTextEdit(json.widget);
    m_jsonPreview->setObjectName(QStringLiteral("studioJsonPreview"));
    m_jsonPreview->setFont(ui::monoFont(ui::kNoteSize));
    m_jsonPreview->setReadOnly(true);
    m_jsonPreview->setFixedHeight(180);
    json.body->addWidget(m_jsonPreview);
    layout->addWidget(json.widget);

    connect(m_qssEdit, &QPlainTextEdit::textChanged, this, [this] {
        if (m_syncing) return;
        m_draft.overrideQss = m_qssEdit->toPlainText();
        scheduleAuditRefresh();
    });

    return page;
}


void ThemeStudioPage::retranslate()
{
    m_frame->setTitle(tr("Theme Studio"), tr("Change a theme's layout and colors, try it on this window and keep it, or export it as a .tbtheme file to share."));
    m_parts->setText(0, tr("Layout"));
    m_parts->setText(1, tr("Colors"));
    m_parts->setText(2, tr("Style sheet"));
    m_templateBtn->setText(tr("Start from"));
    showTryOnState();
    ui::setButtonText(m_exportBtn, tr("Export..."));
    ui::setButtonText(m_saveBtn, tr("Save and use"));
    m_preview.title->setText(tr("Preview"));
    m_fixContrastBtn->setText(tr("Fix contrast"));

    m_idLabel->setText(tr("Theme ID"));
    m_nameEnLabel->setText(tr("Name (English)"));
    m_nameZhCnLabel->setText(tr("Name (Simplified Chinese)"));
    m_nameZhTwLabel->setText(tr("Name (Traditional Chinese)"));
    m_descEnLabel->setText(tr("Description"));
    m_authorLabel->setText(tr("Author"));
    m_versionLabel->setText(tr("Version"));

    m_shellLabel->setText(tr("Shell Layout"));
    m_shellCombo->setItemText(0, tr("Classic"));
    m_shellCombo->setItemText(1, tr("Workbench (IDE + Status Bar)"));
    m_shellCombo->setItemText(2, tr("Top Nav (No Sidebar)"));
    m_shellCombo->setItemText(3, tr("Rail + Drawer"));
    m_shellCombo->setItemText(4, tr("Inset Canvas"));
    m_shellCombo->setItemText(5, tr("Sidebar (Legacy)"));

    m_homeLayoutLabel->setText(tr("Home View"));
    m_homeLayoutCombo->setItemText(0, tr("Cards"));
    m_homeLayoutCombo->setItemText(1, tr("Workbench"));
    m_homeLayoutCombo->setItemText(2, tr("Chapters"));
    m_homeLayoutCombo->setItemText(3, tr("Numbered Matrix"));
    m_homeLayoutCombo->setItemText(4, tr("Bento Hero"));
    m_homeLayoutCombo->setItemText(5, tr("Compact List"));

    m_sidebarWidthLabel->setText(tr("Sidebar Width"));
    m_densityLabel->setText(tr("Density"));
    m_densityCombo->setItemText(0, tr("Compact"));
    m_densityCombo->setItemText(1, tr("Comfortable"));
    m_densityCombo->setItemText(2, tr("Spacious"));

    m_typographyLabel->setText(tr("Typography"));
    m_typographyCombo->setItemText(0, tr("Sans (Default)"));
    m_typographyCombo->setItemText(1, tr("Serif (Editorial)"));
    m_typographyCombo->setItemText(2, tr("Monospace (Technical)"));

    m_buttonStyleLabel->setText(tr("Button Style"));
    m_buttonStyleCombo->setItemText(0, tr("Fluent (Soft Shadow)"));
    m_buttonStyleCombo->setItemText(1, tr("Flat (1px Crisp Border)"));
    m_buttonStyleCombo->setItemText(2, tr("Industrial (Sharp Hard Edge)"));
    m_buttonStyleCombo->setItemText(3, tr("Pill (Rounded Capsule)"));

    m_radiusSmLabel->setText(tr("Small corners"));
    m_radiusMdLabel->setText(tr("Medium corners"));
    m_radiusLgLabel->setText(tr("Large corners"));
    m_borderWidthLabel->setText(tr("Border width"));

    m_generatorHeading->setText(tr("From one color"));
    m_greyTempCombo->setItemText(0, tr("Cool"));
    m_greyTempCombo->setItemText(1, tr("Neutral"));
    m_greyTempCombo->setItemText(2, tr("Warm"));
    m_greyLabel->setText(tr("Grays"));
    m_generateBtn->setText(tr("Make all colors"));
    m_tokensHeading->setText(tr("Single colors"));
    m_tokenSide->setText(0, tr("Light"));
    m_tokenSide->setText(1, tr("Dark"));

    for (auto& row : m_tokenRows) {
        if (row.label && row.labelSource) {
            row.label->setText(tr(row.labelSource));
        }
    }

    m_accentsHeading->setText(tr("Accent colors to choose from"));
    m_accentNameEdit->setPlaceholderText(tr("Accent name (e.g. Emerald)"));
    m_accentLightEdit->setPlaceholderText(QStringLiteral("#0A7B6D"));
    m_accentDarkEdit->setPlaceholderText(QStringLiteral("#14B8A6"));
    m_addAccentBtn->setText(tr("Add"));
    m_removeAccentBtn->setText(tr("Remove"));

    m_qssHeading->setText(tr("Own style rules (optional)"));
    m_qssHint->setText(tr("Available tokens: {{primary}}, {{surface_bg}}, {{canvas_bg}}, {{border}}, {{text_primary}}, {{radius_md}}. External URLs and @import are blocked."));
    m_jsonHeading->setText(tr("Resulting theme.json"));

    fillTemplateMenu();
    updatePreviewsAndAudits();
}

}  // namespace theme_studio
