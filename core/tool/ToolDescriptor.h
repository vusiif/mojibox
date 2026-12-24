#pragma once

#include <QString>
#include <ElaWidgetToolsDef.h>
#include <functional>

class QWidget;
class ToolPage;

struct ToolDescriptor
{
    QString id;
    QString name;
    ElaIconType::IconName icon = ElaIconType::None;
    QString description;
    // More words the search boxes accept, such as earlier names. Never shown.
    QString keywords;
    std::function<ToolPage*(QWidget* parent)> factory;
};
