#include "ToolPage.h"
#include <QEvent>

ToolPage::ToolPage(QWidget* parent)
    : QWidget(parent)
{
}

void ToolPage::onDeactivated()
{
}

QList<ToolPage::Unfinished> ToolPage::unfinished() const
{
    return {};
}

void ToolPage::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        onLanguageChanged();
    }
}

void ToolPage::retranslate()
{
}

void ToolPage::onLanguageChanged()
{
    retranslate();
}
