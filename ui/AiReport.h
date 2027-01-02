#pragma once

#include <QString>

class QPushButton;
class QUrl;
class QWidget;

// The way to report what an AI wrote, which Microsoft Store policy 11.16 asks for. It opens a web page and sends
// nothing by itself: what the user reports, and where, is explained there.
namespace ui {
QString aiReportText();
QUrl aiReportUrl();
void openAiReport();
QPushButton* aiReportButton(QWidget* parent, const char* name);
void retranslateAiReport(QPushButton* button);
}
