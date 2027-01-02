#include "AiReport.h"
#include "ToolFrame.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QPushButton>
#include <QUrl>

QString ui::aiReportText() { return QCoreApplication::translate("AiReport", "Report AI content…"); }
QUrl ui::aiReportUrl()
{
    // Translated like any text, so each language gets its own page.
    return QUrl(QCoreApplication::translate("AiReport", "https://icelolly.org/en/mojibox/privacy/#ai-report"));
}
void ui::openAiReport() { QDesktopServices::openUrl(aiReportUrl()); }
QPushButton* ui::aiReportButton(QWidget* parent, const char* name)
{
    auto* button = flatButton(parent, name);
    QObject::connect(button, &QPushButton::clicked, button, &ui::openAiReport);
    retranslateAiReport(button);
    return button;
}
void ui::retranslateAiReport(QPushButton* button)
{
    button->setText(aiReportText());
    // The address also helps when no browser opens.
    button->setToolTip(QCoreApplication::translate("AiReport", "Opens %1 in the browser. Nothing is sent by this app.").arg(aiReportUrl().toString()));
}
