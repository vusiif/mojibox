#pragma once

#include "CurrencyState.h"
#include "ToolFrame.h"
#include "tool/ToolPage.h"
#include <QList>
#include <memory>

class AppSettings;
class ElaLineEdit;
class ElaPushButton;
class QGridLayout;
class QLabel;
class QPushButton;
class QTimer;
namespace notecalc { class ExchangeRateStore; }

namespace currency {

class CurrencyChooser;
class CurrencyButton;

class CurrencyPage : public ToolPage {
    Q_OBJECT

public:
    explicit CurrencyPage(QWidget* parent = nullptr, AppSettings* settings = nullptr);

private:
    struct Favourite {
        QString code;
        QLabel* name;
        QLabel* amount;
        QPushButton* remove;
    };

    void retranslate() override;
    void buildFavourites();
    void changed(); // the currencies: keep them and convert again
    void convert();
    void showRates();
    void showSource();
    void showRefreshing();
    void showForAWhile(const QString& text, ui::Tone tone, int milliseconds);
    [[nodiscard]] QString name(const QString& code) const;

    std::shared_ptr<notecalc::ExchangeRateStore> m_rates;
    CurrencyState m_state;
    QString m_statePath;
    QString m_locale;
    QString m_result;

    ui::ToolFrame* m_frame;
    ElaLineEdit* m_amount;
    CurrencyButton* m_from;
    CurrencyButton* m_to;
    QPushButton* m_swap;
    QLabel* m_converted;
    QLabel* m_unitRates;
    QLabel* m_warning;
    QLabel* m_note;
    ui::Pane m_others;
    QPushButton* m_add;
    QGridLayout* m_grid;
    QList<Favourite> m_favourites;
    QLabel* m_source;
    QPushButton* m_refresh;
    ElaPushButton* m_copy;
    CurrencyChooser* m_chooser;
    QTimer* m_statusTimer;
};

} // namespace currency
