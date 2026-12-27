#pragma once
#include "UiTheme.h"
#include <QFontMetrics>
#include <QLabel>
#include <QResizeEvent>
// One line that shortens its text to the room there is. The tooltip has all of it.
class ElidedLabel final : public QLabel {
public:
    explicit ElidedLabel(QWidget* parent, const Qt::TextElideMode mode = Qt::ElideMiddle) : QLabel(parent), m_mode(mode) {
        auto f = font(); f.setPointSize(ui::kBodySize); setFont(f);
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(60);
        ui::keepTone(this, ui::Tone::Secondary);
    }
    void setFullText(const QString& text) {
        m_text = text.left(2000).simplified();
        setToolTip(ui::plainToolTip(m_text.left(600)));
        shorten();
    }
protected:
    void resizeEvent(QResizeEvent* event) override { QLabel::resizeEvent(event); shorten(); }
private:
    void shorten() { setText(fontMetrics().elidedText(m_text, m_mode, contentsRect().width())); }
    QString m_text;
    Qt::TextElideMode m_mode;
};
