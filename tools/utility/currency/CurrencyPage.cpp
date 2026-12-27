#include "CurrencyPage.h"
#include "CurrencyChooser.h"
#include "CurrencyMath.h"
#include "CurrencyNames.h"
#include "NoteCalcRates.h"
#include "NoteCalcUnits.h"
#include "services/AppSettings.h"

#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <QDir>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <optional>
#include <utility>

using notecalc::ExchangeRateStore;
using notecalc::NoteCalcRates;

namespace currency {

// Shows the chosen currency and shortens a long name instead of widening the page.
class CurrencyButton final : public QPushButton {
public:
    explicit CurrencyButton(QWidget* parent, const char* name) : QPushButton(parent) {
        setObjectName(name);
        setProperty("tbKind", "outline");
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setCurrency(const QString& text) {
        m_text = text;
        setAccessibleName(text);
        shorten();
    }
    [[nodiscard]] QSize sizeHint() const override { return {180, QPushButton::sizeHint().height()}; }
    [[nodiscard]] QSize minimumSizeHint() const override { return {120, QPushButton::minimumSizeHint().height()}; }

protected:
    void resizeEvent(QResizeEvent* event) override { QPushButton::resizeEvent(event); shorten(); }

private:
    void shorten() {
        const QString shown = fontMetrics().elidedText(m_text, Qt::ElideRight, width() - 24);
        setText(shown);
        setToolTip(shown == m_text ? QString() : ui::plainToolTip(m_text));
    }
    QString m_text;
};

CurrencyPage::CurrencyPage(QWidget* parent, AppSettings* settings) : ToolPage(parent) {
    setObjectName("currencyPage");
    QString ratesPath;
    if (settings && !settings->settingsDirectory().isEmpty()) {
        const QDir directory(settings->settingsDirectory());
        m_statePath = directory.filePath("currency_converter.json");
        ratesPath = directory.filePath("note_calc_rates.json");
    }
    m_rates = ExchangeRateStore::forFile(ratesPath);

    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();

    // The amount and its currency above, the result and its currency below.
    auto* form = new QGridLayout;
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(8);
    m_amount = new ElaLineEdit(content);
    m_amount->setObjectName("currencyAmount");
    m_amount->setText("100");
    m_from = new CurrencyButton(content, "currencyFrom");
    m_to = new CurrencyButton(content, "currencyTo");
    m_swap = ui::flatButton(content, "currencySwap", ElaIconType::ArrowDownArrowUp);
    m_converted = ui::valueLabel(content, ui::kTitleSize, true);
    m_converted->setObjectName("currencyResult");
    m_converted->setWordWrap(false);
    m_converted->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    form->addWidget(m_amount, 0, 0);
    form->addWidget(m_from, 0, 1);
    form->addWidget(m_converted, 1, 0);
    form->addWidget(m_to, 1, 1);
    form->addWidget(m_swap, 0, 2, 2, 1, Qt::AlignCenter);
    form->setColumnStretch(0, 3);
    form->setColumnStretch(1, 2);
    m_frame->body()->addLayout(form);

    auto* facts = new QVBoxLayout;
    facts->setSpacing(2);
    m_unitRates = ui::label({}, ui::kBodySize, ui::Tone::Secondary, content);
    m_unitRates->setObjectName("currencyUnitRates");
    m_unitRates->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_warning = ui::label({}, ui::kNoteSize, ui::Tone::Danger, content);
    m_warning->setObjectName("currencyWarning");
    m_note = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, content);
    facts->addWidget(m_unitRates);
    facts->addWidget(m_warning);
    facts->addWidget(m_note);
    m_frame->body()->addLayout(facts);

    m_others = ui::makePane(content);
    m_add = ui::flatButton(m_others.widget, "currencyAdd", ElaIconType::Plus);
    m_others.header->addWidget(m_add);
    m_grid = new QGridLayout;
    m_grid->setHorizontalSpacing(12);
    m_grid->setVerticalSpacing(0);
    m_grid->setColumnStretch(0, 1);
    m_others.body->addLayout(m_grid);
    m_frame->body()->addWidget(m_others.widget);
    m_frame->body()->addStretch(1);

    m_source = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, this);
    m_source->setObjectName("currencySource");
    m_source->setTextFormat(Qt::RichText);
    m_source->setOpenExternalLinks(true);
    m_frame->addStatusLine(m_source);
    m_refresh = ui::flatButton(this, "currencyRefresh", ElaIconType::ArrowsRotate);
    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("currencyCopy");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_refresh);
    m_frame->addFooterButton(m_copy);

    m_chooser = new CurrencyChooser(this);
    m_statusTimer = new QTimer(this);
    m_statusTimer->setSingleShot(true);
    connect(m_statusTimer, &QTimer::timeout, this, &CurrencyPage::showRates);

    connect(m_amount, &ElaLineEdit::textChanged, this, &CurrencyPage::convert);
    connect(m_from, &QPushButton::clicked, this, [this] {
        m_chooser->open(m_from, m_rates->rates().unitsPerUsd.keys(), m_state.from, [this](const QString& code) {
            // Choosing the other currency swaps the two.
            if (code == m_state.to) m_state.to = m_state.from;
            m_state.from = code;
            changed();
        });
    });
    connect(m_to, &QPushButton::clicked, this, [this] {
        m_chooser->open(m_to, m_rates->rates().unitsPerUsd.keys(), m_state.to, [this](const QString& code) {
            if (code == m_state.from) m_state.from = m_state.to;
            m_state.to = code;
            changed();
        });
    });
    connect(m_swap, &QPushButton::clicked, this, [this] {
        std::swap(m_state.from, m_state.to);
        changed();
    });
    connect(m_add, &QPushButton::clicked, this, [this] {
        QStringList codes = m_rates->rates().unitsPerUsd.keys();
        for (const auto& code : m_state.favourites) codes.removeAll(code);
        m_chooser->open(m_add, codes, {}, [this](const QString& code) {
            m_state.favourites << code;
            buildFavourites();
            changed();
        });
    });
    connect(m_copy, &ElaPushButton::clicked, this, [this] {
        m_frame->copy(m_result);
        m_statusTimer->start(2600);
    });
    connect(m_refresh, &QPushButton::clicked, m_rates.get(), &ExchangeRateStore::refresh);
    connect(m_rates.get(), &ExchangeRateStore::refreshStarted, this, &CurrencyPage::showRefreshing);
    connect(m_rates.get(), &ExchangeRateStore::refreshFinished, this, [this](const bool ok, const QString& error) {
        showRefreshing();
        showSource();
        convert();
        const auto& rates = m_rates->rates();
        if (ok) showForAWhile(tr("Downloaded rates for %1 currencies").arg(rates.unitsPerUsd.size() - rates.builtInCodes.size()), ui::Tone::Success, 2600);
        else showForAWhile(tr("Could not refresh the rates (%1). The earlier ones stay in use.").arg(error), ui::Tone::Danger, 8000);
    });
    // The link has a colour of the theme.
    ui::onThemeChanged(this, [this] { showSource(); });

    m_locale = tr("en", "Language of the currency names: en, zh_CN or zh_TW");
    m_state = CurrencyState::load(m_statePath, m_locale);
    buildFavourites();
    retranslate();
}

QString CurrencyPage::name(const QString& code) const {
    return QStringLiteral("%1  %2").arg(code, CurrencyNames::name(code, m_locale)).trimmed();
}

void CurrencyPage::buildFavourites() {
    for (const auto& row : m_favourites) {
        // One of these buttons may be the one that was just clicked.
        for (QWidget* part : {static_cast<QWidget*>(row.name), static_cast<QWidget*>(row.amount), static_cast<QWidget*>(row.remove)}) {
            m_grid->removeWidget(part);
            part->hide();
            part->deleteLater();
        }
    }
    m_favourites.clear();
    for (const auto& code : m_state.favourites) {
        const int row = static_cast<int>(m_favourites.size());
        Favourite favourite{code, ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_others.widget),
                            ui::valueLabel(m_others.widget), ui::flatButton(m_others.widget, "currencyRemove", ElaIconType::Xmark)};
        favourite.name->setWordWrap(false);
        favourite.name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        favourite.amount->setObjectName("currencyOther_" + code);
        favourite.amount->setWordWrap(false);
        favourite.remove->setFixedHeight(ui::activeDensity().control);
        connect(favourite.remove, &QPushButton::clicked, this, [this, code] {
            m_state.favourites.removeAll(code);
            buildFavourites();
            changed();
        });
        m_grid->addWidget(favourite.name, row, 0);
        m_grid->addWidget(favourite.amount, row, 1, Qt::AlignRight | Qt::AlignVCenter);
        m_grid->addWidget(favourite.remove, row, 2);
        m_favourites << favourite;
    }
    m_add->setEnabled(m_state.favourites.size() < CurrencyState::MaxFavourites);
}

void CurrencyPage::changed() {
    m_state.save(m_statePath);
    convert();
}

void CurrencyPage::convert() {
    const auto& rates = m_rates->rates();
    const auto amount = CurrencyMath::parseAmount(m_amount->text());
    const auto converted = [&](const double value, const QString& from, const QString& to) -> std::optional<double> {
        double result = 0;
        if (!rates.unitsPerUsd.contains(from) || !rates.unitsPerUsd.contains(to)) return std::nullopt;
        if (!notecalc::UnitRegistry::convertCurrency(value, from, to, rates.unitsPerUsd, &result)) return std::nullopt;
        return result;
    };
    const QString dash = QStringLiteral("—");
    m_from->setCurrency(name(m_state.from));
    m_to->setCurrency(name(m_state.to));

    const auto result = amount ? converted(*amount, m_state.from, m_state.to) : std::nullopt;
    m_result = result ? CurrencyMath::formatAmount(*result, m_state.to) + QLatin1Char(' ') + m_state.to : QString();
    m_converted->setText(result ? CurrencyMath::formatAmount(*result, m_state.to) : dash);
    m_copy->setEnabled(result.has_value());

    QStringList unit;
    if (const auto there = converted(1, m_state.from, m_state.to), back = converted(1, m_state.to, m_state.from); there && back)
        unit = {QStringLiteral("1 %1 = %2 %3").arg(m_state.from, CurrencyMath::formatRate(*there), m_state.to),
                QStringLiteral("1 %1 = %2 %3").arg(m_state.to, CurrencyMath::formatRate(*back), m_state.from)};
    m_unitRates->setText(unit.join(QStringLiteral("  ·  ")));

    QStringList missing, builtIn;
    const auto check = [&](const QString& code) {
        if (!rates.unitsPerUsd.contains(code)) { if (!missing.contains(code)) missing << code; }
        else if (rates.isLive && rates.builtInCodes.contains(code) && !builtIn.contains(code)) builtIn << code;
    };
    check(m_state.from);
    check(m_state.to);
    for (const auto& favourite : m_favourites) {
        const auto other = amount ? converted(*amount, m_state.from, favourite.code) : std::nullopt;
        favourite.name->setText(name(favourite.code));
        favourite.remove->setToolTip(tr("Remove %1").arg(favourite.code));
        favourite.remove->setAccessibleName(favourite.remove->toolTip());
        favourite.amount->setText(other ? CurrencyMath::formatAmount(*other, favourite.code) : dash);
        check(favourite.code);
    }
    QStringList warnings;
    if (!amount && !m_amount->text().trimmed().isEmpty()) warnings << tr("Enter a number up to one trillion, such as 1,234.5.");
    if (!missing.isEmpty()) warnings << tr("The present rates do not include %1.").arg(missing.join(QStringLiteral(", ")));
    if (!builtIn.isEmpty()) warnings << tr("The download has no rate for %1; the built-in one may be out of date.").arg(builtIn.join(QStringLiteral(", ")));
    m_warning->setText(warnings.join(QLatin1Char('\n')));
    m_warning->setVisible(!warnings.isEmpty());
}

void CurrencyPage::showRates() {
    if (m_rates->isRefreshing()) return;
    m_statusTimer->stop();
    const auto& rates = m_rates->rates();
    if (!rates.isLive) {
        m_frame->setStatus(tr("Built-in rates, may be out of date. Refresh to download those of today."));
        return;
    }
    m_frame->setStatus(rates.ratesDate.isValid() ? tr("Daily rates of %1").arg(rates.ratesDate.toString(Qt::ISODate))
                                                 : tr("Rates downloaded on %1").arg(NoteCalcRates::downloadDay(rates)));
}

void CurrencyPage::showSource() {
    m_source->setText(NoteCalcRates::sourceLink(m_rates->rates(), ui::activePalette().primary.name()));
    m_source->setVisible(m_rates->rates().isLive);
}

void CurrencyPage::showRefreshing() {
    const bool busy = m_rates->isRefreshing();
    m_refresh->setEnabled(!busy);
    m_refresh->setText(busy ? tr("Refreshing...") : tr("Refresh rates"));
}

void CurrencyPage::showForAWhile(const QString& text, const ui::Tone tone, const int milliseconds) {
    m_frame->setStatus(text, tone);
    m_statusTimer->start(milliseconds);
}

void CurrencyPage::retranslate() {
    m_locale = tr("en", "Language of the currency names: en, zh_CN or zh_TW");
    m_frame->setTitle(tr("Currency Converter"), tr("Converts an amount between currencies while you type. The rates are daily reference rates, shared with the Note Calculator. They are downloaded only when you refresh them."));
    m_amount->setPlaceholderText(tr("Amount"));
    m_amount->setAccessibleName(tr("Amount"));
    m_swap->setToolTip(tr("Swap the currencies"));
    m_swap->setAccessibleName(tr("Swap the currencies"));
    m_note->setText(tr("For reference only: banks and cards use their own rates and may charge fees."));
    m_others.title->setText(tr("Other currencies"));
    m_add->setText(tr("Add"));
    m_refresh->setToolTip(tr("Downloads the exchange rates of the day. Nothing is downloaded unless you click."));
    ui::setButtonText(m_copy, tr("Copy Result"));
    m_chooser->setLanguage(m_locale);
    m_chooser->setPlaceholderText(tr("Code or name"));
    m_chooser->setEmptyText(tr("No such currency in the present rates"));
    showRefreshing();
    convert();
    showRates();
    showSource();
}

} // namespace currency
