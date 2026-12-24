#pragma once

#include "tool/ToolPage.h"
#include "ToolFrame.h"
#include <array>

class ElaCheckBox;
class ElaComboBox;
class ElaPushButton;
class ElaSpinBox;
class QAction;
class QDateEdit;
class QDateTimeEdit;
class QLabel;
class QPushButton;
class QTableWidget;

namespace timecalc {

class TimePage : public ToolPage {
    Q_OBJECT
public:
    explicit TimePage(QWidget* parent = nullptr);

private:
    enum Mode { Duration, Zones, Offset };

    void retranslate() override;
    void setupDuration();
    void setupZones();
    void setupOffset();
    void calculateDuration();
    void convertZone();
    void setSourceClockToNow();
    void calculateOffset();
    void refreshWorldClock();
    [[nodiscard]] QString resultText() const;

    ui::ToolFrame* m_frame;
    ElaPushButton* m_copy;

    ui::Pane m_spanInput;
    ui::Pane m_spanResult;
    QLabel* m_startLabel;
    QLabel* m_endLabel;
    QDateTimeEdit* m_start;
    QDateTimeEdit* m_end;
    QPushButton* m_startNow;
    QPushButton* m_endNow;
    QPushButton* m_swapDates;
    QPushButton* m_quickAdd;
    std::array<QAction*, 5> m_quickAddActions{};
    ElaCheckBox* m_includeEnd;
    QLabel* m_span;
    // Days, workdays, weekend days, hours, minutes, seconds.
    std::array<QLabel*, 6> m_factNames{};
    std::array<QLabel*, 6> m_facts{};

    ui::Pane m_zoneInput;
    ui::Pane m_zoneResult;
    ui::Pane m_worldPane;
    QLabel* m_sourceZoneLabel;
    QLabel* m_sourceTimeLabel;
    QLabel* m_targetZoneLabel;
    ElaComboBox* m_sourceZone;
    ElaComboBox* m_targetZone;
    QDateTimeEdit* m_sourceTime;
    QPushButton* m_zoneNow;
    QPushButton* m_swapZones;
    QLabel* m_converted;
    QLabel* m_difference;
    QLabel* m_conversion;
    QPushButton* m_refreshWorld;
    QTableWidget* m_world;

    ui::Pane m_offsetInput;
    ui::Pane m_offsetResult;
    QLabel* m_baseLabel;
    QLabel* m_offsetLabel;
    QDateEdit* m_base;
    QPushButton* m_today;
    ElaSpinBox* m_offset;
    ElaComboBox* m_unit;
    QLabel* m_offsetDate;
    QLabel* m_offsetDay;
    QLabel* m_offsetDetails;
};

} // namespace timecalc
