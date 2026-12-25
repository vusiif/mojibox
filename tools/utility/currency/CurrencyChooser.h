#pragma once

#include <QFrame>
#include <QPointer>
#include <QStringList>
#include <functional>

class ElaLineEdit;
class QListWidget;

namespace currency {

// A list of currencies with a search box, floating over the page below the button that opened
// it. It is a part of the page and not a popup window, where Chinese input methods do not work.
class CurrencyChooser final : public QFrame {
    Q_OBJECT

public:
    explicit CurrencyChooser(QWidget* page);
    void open(QWidget* button, const QStringList& codes, const QString& current, std::function<void(const QString&)> chosen);
    void setLanguage(const QString& locale) { m_locale = locale; }
    // Shown when nothing fits the search.
    void setEmptyText(const QString& text) { m_emptyText = text; }
    void setPlaceholderText(const QString& text);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void applyTheme();
    void place();
    void fill();
    void choose();
    void close(bool restoreFocus);

    ElaLineEdit* m_search;
    QListWidget* m_list;
    QPointer<QWidget> m_button;
    QStringList m_codes;
    QString m_current;
    QString m_locale;
    QString m_emptyText;
    std::function<void(const QString&)> m_chosen;
};

} // namespace currency
