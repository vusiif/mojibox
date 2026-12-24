#include "TimePage.h"
#include "TimeCalculator.h"

#include <ElaCheckBox.h>
#include <ElaComboBox.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>
#include <QCalendarWidget>
#include <QDateTimeEdit>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimeZone>
#include <QVBoxLayout>

namespace timecalc {

namespace {
constexpr std::array quickAddDays{1, 7, 30, 100, 365};

// A field and the small button that belongs to it.
QHBoxLayout* fieldRow(QWidget* field, QWidget* button)
{
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    row->addWidget(field, 1);
    row->addWidget(button);
    return row;
}
}

TimePage::TimePage(QWidget* parent) : ToolPage(parent) {
    setObjectName("timePage");
    m_frame = new ui::ToolFrame(this);
    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("timeCopy");
    ui::primaryButton(m_copy);
    setupDuration();
    setupZones();
    setupOffset();
    m_frame->addFooterButton(m_copy);
    connect(m_copy, &ElaPushButton::clicked, this, [this] { m_frame->copy(resultText()); });
    m_frame->onModeChanged = [this](int) { m_frame->setStatus({}); };
    retranslate();
}

void TimePage::setupDuration() {
    auto* body = m_frame->addMode("timeDuration");
    m_spanInput = ui::makePane(m_frame->content());
    auto* input = m_spanInput.widget;
    const auto dateTime = [input](const char* name, const QDateTime& value) {
        auto* edit = new QDateTimeEdit(value, input);
        edit->setObjectName(name);
        edit->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
        edit->setCalendarPopup(true);
        edit->setMinimumWidth(180);
        return edit;
    };
    const auto now = QDateTime::currentDateTime();
    m_start = dateTime("timeStartDateTime", now);
    m_end = dateTime("timeEndDateTime", now.addDays(7));
    m_startNow = ui::flatButton(input, "timeStartNow");
    m_endNow = ui::flatButton(input, "timeEndNow");
    m_startLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    m_endLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    auto* form = ui::makeForm();
    form->addRow(m_startLabel, fieldRow(m_start, m_startNow));
    form->addRow(m_endLabel, fieldRow(m_end, m_endNow));
    m_includeEnd = new ElaCheckBox(input);
    m_includeEnd->setObjectName("timeIncludeEnd");
    m_spanInput.body->addLayout(form);
    m_spanInput.body->addWidget(m_includeEnd);
    m_spanInput.body->addStretch();

    m_quickAdd = ui::menuButton(input, "timeQuickAdd");
    for (std::size_t i = 0; i < quickAddDays.size(); ++i)
        m_quickAddActions[i] = m_quickAdd->menu()->addAction({}, this, [this, days = quickAddDays[i]] {
            m_end->setDateTime(m_start->dateTime().addDays(days));
        });
    m_swapDates = ui::flatButton(input, "timeSwapDates", ElaIconType::ArrowDownArrowUp);
    m_spanInput.header->addWidget(m_quickAdd);
    m_spanInput.header->addWidget(m_swapDates);

    m_spanResult = ui::makePane(m_frame->content());
    m_span = ui::valueLabel(m_spanResult.widget, ui::kSectionSize, true);
    m_span->setObjectName("timeDurationSummary");
    m_spanResult.body->addWidget(m_span);
    auto* facts = ui::makeForm();
    for (std::size_t i = 0; i < m_facts.size(); ++i) {
        m_factNames[i] = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_spanResult.widget);
        m_facts[i] = ui::valueLabel(m_spanResult.widget);
        facts->addRow(m_factNames[i], m_facts[i]);
    }
    m_facts[1]->setObjectName("timeBusinessDays");
    m_spanResult.body->addLayout(facts);
    m_spanResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_spanResult.widget, 1}});

    connect(m_startNow, &QPushButton::clicked, this, [this] { m_start->setDateTime(QDateTime::currentDateTime()); });
    connect(m_endNow, &QPushButton::clicked, this, [this] { m_end->setDateTime(QDateTime::currentDateTime()); });
    connect(m_swapDates, &QPushButton::clicked, this, [this] {
        const auto start = m_start->dateTime();
        m_start->setDateTime(m_end->dateTime());
        m_end->setDateTime(start);
    });
    connect(m_start, &QDateTimeEdit::dateTimeChanged, this, &TimePage::calculateDuration);
    connect(m_end, &QDateTimeEdit::dateTimeChanged, this, &TimePage::calculateDuration);
    connect(m_includeEnd, &ElaCheckBox::toggled, this, &TimePage::calculateDuration);
}

void TimePage::setupZones() {
    auto* body = m_frame->addMode("timeZones");
    m_zoneInput = ui::makePane(m_frame->content());
    auto* input = m_zoneInput.widget;
    const auto zones = TimeCalculator::getMajorTimezones();
    const auto zoneCombo = [input, &zones](const char* name, const char* initial) {
        auto* combo = new ElaComboBox(input);
        combo->setObjectName(name);
        combo->setMinimumContentsLength(14);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        for (const auto& zone : zones) combo->addItem(zone.displayName, zone.id);
        combo->setCurrentIndex(std::max(0, combo->findData(QByteArray(initial))));
        return combo;
    };
    m_sourceZone = zoneCombo("timeSourceZone", "Asia/Shanghai");
    m_targetZone = zoneCombo("timeTargetZone", "America/New_York");
    m_sourceTime = new QDateTimeEdit(input);
    m_sourceTime->setObjectName("timeSourceDateTime");
    // The editor represents the selected source zone's wall-clock fields.
    m_sourceTime->setTimeZone(QTimeZone::UTC);
    m_sourceTime->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
    m_sourceTime->setCalendarPopup(true);
    m_sourceTime->setMinimumWidth(180);
    setSourceClockToNow();
    m_zoneNow = ui::flatButton(input, "timeZoneNow");
    m_sourceZoneLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    m_sourceTimeLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    m_targetZoneLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    auto* form = ui::makeForm();
    form->addRow(m_sourceZoneLabel, m_sourceZone);
    form->addRow(m_sourceTimeLabel, fieldRow(m_sourceTime, m_zoneNow));
    form->addRow(m_targetZoneLabel, m_targetZone);
    m_zoneInput.body->addLayout(form);
    m_zoneInput.body->addStretch();
    m_swapZones = ui::flatButton(input, "timeSwapZones", ElaIconType::ArrowDownArrowUp);
    m_zoneInput.header->addWidget(m_swapZones);

    m_zoneResult = ui::makePane(m_frame->content());
    m_converted = ui::valueLabel(m_zoneResult.widget, ui::kTitleSize, true);
    m_converted->setObjectName("timeConvertedDateTime");
    m_difference = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_zoneResult.widget);
    m_conversion = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_zoneResult.widget);
    m_zoneResult.body->addWidget(m_converted);
    m_zoneResult.body->addWidget(m_difference);
    m_zoneResult.body->addWidget(m_conversion);
    m_zoneResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_zoneResult.widget, 1}}, 0);

    m_worldPane = ui::makePane(m_frame->content());
    m_refreshWorld = ui::flatButton(m_worldPane.widget, "timeRefreshWorld", ElaIconType::ArrowsRotate);
    m_worldPane.header->addWidget(m_refreshWorld);
    m_world = new QTableWidget(m_worldPane.widget);
    m_world->setObjectName("timeWorldClocks");
    ui::styleTableWidget(m_world);
    m_world->setColumnCount(4);
    m_world->horizontalHeader()->setMinimumSectionSize(85);
    for (int column = 0; column < 4; ++column)
        m_world->horizontalHeader()->setSectionResizeMode(column, column == 0 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    m_world->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_world->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_world->setMinimumHeight(180);
    m_worldPane.body->addWidget(m_world, 1);
    body->addWidget(m_worldPane.widget, 1);

    connect(m_zoneNow, &QPushButton::clicked, this, &TimePage::setSourceClockToNow);
    connect(m_swapZones, &QPushButton::clicked, this, [this] {
        const int source = m_sourceZone->currentIndex();
        m_sourceZone->setCurrentIndex(m_targetZone->currentIndex());
        m_targetZone->setCurrentIndex(source);
    });
    connect(m_sourceZone, &ElaComboBox::currentIndexChanged, this, &TimePage::convertZone);
    connect(m_targetZone, &ElaComboBox::currentIndexChanged, this, &TimePage::convertZone);
    connect(m_sourceTime, &QDateTimeEdit::dateTimeChanged, this, &TimePage::convertZone);
    connect(m_refreshWorld, &QPushButton::clicked, this, &TimePage::refreshWorldClock);
}

void TimePage::setupOffset() {
    auto* body = m_frame->addMode("timeOffset");
    m_offsetInput = ui::makePane(m_frame->content());
    auto* input = m_offsetInput.widget;
    m_base = new QDateEdit(QDate::currentDate(), input);
    m_base->setObjectName("timeOffsetDate");
    m_base->setDisplayFormat("yyyy-MM-dd");
    m_base->setCalendarPopup(true);
    m_base->setMinimumWidth(140);
    m_today = ui::flatButton(input, "timeToday");
    m_offset = new ElaSpinBox(input);
    m_offset->setObjectName("timeOffsetAmount");
    m_offset->setRange(-99999, 99999);
    m_offset->setValue(30);
    m_unit = new ElaComboBox(input);
    m_unit->setObjectName("timeOffsetUnit");
    for (const auto unit : {DateOffsetUnit::Days, DateOffsetUnit::BusinessDays, DateOffsetUnit::Weeks, DateOffsetUnit::Months, DateOffsetUnit::Years})
        m_unit->addItem({}, static_cast<int>(unit));
    m_unit->setMinimumContentsLength(8);
    m_unit->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_baseLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    m_offsetLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    auto* amount = new QHBoxLayout;
    amount->setSpacing(8);
    amount->addWidget(m_offset);
    amount->addWidget(m_unit, 1);
    auto* form = ui::makeForm();
    form->addRow(m_baseLabel, fieldRow(m_base, m_today));
    form->addRow(m_offsetLabel, amount);
    m_offsetInput.body->addLayout(form);
    m_offsetInput.body->addStretch();

    m_offsetResult = ui::makePane(m_frame->content());
    m_offsetDate = ui::valueLabel(m_offsetResult.widget, ui::kTitleSize, true);
    m_offsetDate->setObjectName("timeOffsetResult");
    m_offsetDay = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_offsetResult.widget);
    m_offsetDetails = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_offsetResult.widget);
    m_offsetResult.body->addWidget(m_offsetDate);
    m_offsetResult.body->addWidget(m_offsetDay);
    m_offsetResult.body->addWidget(m_offsetDetails);
    m_offsetResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_offsetResult.widget, 1}});

    connect(m_today, &QPushButton::clicked, this, [this] { m_base->setDate(QDate::currentDate()); });
    connect(m_base, &QDateEdit::dateChanged, this, &TimePage::calculateOffset);
    connect(m_offset, &ElaSpinBox::valueChanged, this, &TimePage::calculateOffset);
    connect(m_unit, &ElaComboBox::currentIndexChanged, this, &TimePage::calculateOffset);
}

void TimePage::retranslate() {
    m_frame->setTitle(tr("Time & Date Calculator"), tr("Measures the time between two dates with workdays, converts a time between time zones, and adds or subtracts days, weeks, months or years. Workdays are Monday to Friday; public holidays are not considered."));
    m_frame->setModeText(Duration, tr("Duration"));
    m_frame->setModeText(Zones, tr("Time zones"));
    m_frame->setModeText(Offset, tr("Date offset"));
    ui::setButtonText(m_copy, tr("Copy Result"));

    const QLocale calendarLocale(tr("en_US", "Locale for the date picker"));
    for (auto* edit : {m_start, m_end, m_sourceTime, static_cast<QDateTimeEdit*>(m_base)}) {
        edit->setLocale(calendarLocale);
        edit->calendarWidget()->setLocale(calendarLocale);
    }

    m_spanInput.title->setText(tr("From and to"));
    m_startLabel->setText(tr("Start"));
    m_endLabel->setText(tr("End"));
    for (auto* button : {m_startNow, m_endNow, m_zoneNow}) button->setText(tr("Now"));
    m_quickAdd->setText(tr("Set end"));
    m_quickAddActions.front()->setText(tr("+1 Day"));
    for (std::size_t i = 1; i < quickAddDays.size() - 1; ++i) m_quickAddActions[i]->setText(tr("+%1 Days").arg(quickAddDays[i]));
    m_quickAddActions.back()->setText(tr("+1 Year"));
    m_swapDates->setText(tr("Swap"));
    m_includeEnd->setText(tr("Count the last day too"));
    m_spanResult.title->setText(tr("Result"));
    m_factNames[0]->setText(tr("Days"));
    m_factNames[1]->setText(tr("Workdays (Mon–Fri)"));
    m_factNames[2]->setText(tr("Weekend days"));
    m_factNames[3]->setText(tr("Total hours"));
    m_factNames[4]->setText(tr("Total minutes"));
    m_factNames[5]->setText(tr("Total seconds"));

    m_zoneInput.title->setText(tr("Convert"));
    m_sourceZoneLabel->setText(tr("From"));
    m_sourceTimeLabel->setText(tr("Time"));
    const auto zones = TimeCalculator::getMajorTimezones();
    for (auto* combo : {m_sourceZone, m_targetZone})
        for (int i = 0; i < combo->count(); ++i) combo->setItemText(i, zones[i].displayName);
    m_targetZoneLabel->setText(tr("To"));
    m_swapZones->setText(tr("Swap"));
    m_zoneResult.title->setText(tr("Result"));
    m_worldPane.title->setText(tr("World clock"));
    m_refreshWorld->setText(tr("Refresh"));
    m_world->setHorizontalHeaderLabels({tr("City / Region"), tr("Local Time"), tr("UTC Offset"), tr("Daylight Saving (DST)")});

    m_offsetInput.title->setText(tr("Date and change"));
    m_baseLabel->setText(tr("Date"));
    m_today->setText(tr("Today"));
    m_offsetLabel->setText(tr("Add"));
    m_offset->setToolTip(tr("Use a negative number to go back in time."));
    m_unit->setItemText(0, tr("Days"));
    m_unit->setItemText(1, tr("Workdays (skip weekends)"));
    m_unit->setItemText(2, tr("Weeks"));
    m_unit->setItemText(3, tr("Months"));
    m_unit->setItemText(4, tr("Years"));
    m_offsetResult.title->setText(tr("Result"));

    calculateDuration();
    convertZone();
    calculateOffset();
    refreshWorldClock();
}

void TimePage::calculateDuration() {
    m_frame->setStatus({});
    const auto result = TimeCalculator::calculateDuration(m_start->dateTime(), m_end->dateTime(), m_includeEnd->isChecked());
    m_span->setText(result.detailedSummary);
    const qint64 span = result.businessDays + result.weekendDays;
    const double share = span > 0 ? result.businessDays * 100.0 / span : 0.0;
    m_facts[0]->setText(QString::number(result.totalDays));
    m_facts[1]->setText(tr("%1 days (%2%)").arg(result.businessDays).arg(QString::number(share, 'f', 1)));
    m_facts[2]->setText(QString::number(result.weekendDays));
    m_facts[3]->setText(QString::number(result.totalHours));
    m_facts[4]->setText(QString::number(result.totalMinutes));
    m_facts[5]->setText(QString::number(result.totalSeconds));
}

void TimePage::setSourceClockToNow() {
    const auto now = QDateTime::currentDateTime(QTimeZone(m_sourceZone->currentData().toByteArray()));
    if (now.isValid()) m_sourceTime->setDateTime(QDateTime(now.date(), now.time(), QTimeZone::UTC));
}

void TimePage::convertZone() {
    m_frame->setStatus({});
    const auto result = TimeCalculator::convertTimezone(m_sourceTime->dateTime(), m_sourceZone->currentData().toByteArray(),
                                                        m_targetZone->currentData().toByteArray());
    m_converted->setText(result.targetDateTime.toString("yyyy-MM-dd HH:mm:ss"));
    m_difference->setText(tr("%1 h difference").arg((result.timeDifferenceHours >= 0 ? "+" : "") + QString::number(result.timeDifferenceHours, 'f', 1)));
    m_conversion->setText(result.summary);
}

void TimePage::calculateOffset() {
    m_frame->setStatus({});
    const auto result = TimeCalculator::calculateDateOffset(m_base->date(), m_offset->value(),
                                                            static_cast<DateOffsetUnit>(m_unit->currentData().toInt()));
    m_offsetDate->setText(result.targetDate.toString("yyyy-MM-dd"));
    m_offsetDay->setText(result.dayOfWeekName);
    m_offsetDetails->setText(result.summary);
}

QString TimePage::resultText() const {
    if (m_frame->currentMode() == Zones) return m_converted->text();
    if (m_frame->currentMode() == Offset) return m_offsetDate->text();
    QStringList lines{m_span->text()};
    for (std::size_t i = 0; i < m_facts.size(); ++i) lines << m_factNames[i]->text() + ": " + m_facts[i]->text();
    return lines.join('\n');
}

void TimePage::refreshWorldClock() {
    const auto clocks = TimeCalculator::getMajorTimezones();
    m_world->setRowCount(static_cast<int>(clocks.size()));
    for (int i = 0; i < clocks.size(); ++i) {
        const auto& clock = clocks[i];
        auto* city = new QTableWidgetItem(clock.displayName);
        city->setToolTip(clock.displayName);
        const int minutes = std::abs(clock.offsetFromUtcSeconds) / 60;
        m_world->setItem(i, 0, city);
        m_world->setItem(i, 1, new QTableWidgetItem(clock.localTime.toString("yyyy-MM-dd HH:mm:ss")));
        m_world->setItem(i, 2, new QTableWidgetItem(QString("UTC%1%2:%3").arg(clock.offsetFromUtcSeconds >= 0 ? "+" : "-")
                                                        .arg(minutes / 60, 2, 10, QChar('0')).arg(minutes % 60, 2, 10, QChar('0'))));
        m_world->setItem(i, 3, new QTableWidgetItem(clock.isDaylightTime ? tr("Yes (DST)") : tr("Standard")));
    }
}

} // namespace timecalc
