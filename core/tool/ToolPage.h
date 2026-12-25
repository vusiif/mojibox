#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class ToolPage : public QWidget
{
    Q_OBJECT

public:
    explicit ToolPage(QWidget* parent = nullptr);
    ~ToolPage() override = default;

    virtual void onDeactivated();

    // What closing the program now would lose, said in one sentence each.
    struct Unfinished {
        QString text;
        bool running = false;  // still at work, rather than done but not copied or saved
    };
    virtual QList<Unfinished> unfinished() const;

protected:
    void changeEvent(QEvent* event) override;
    virtual void retranslate();
    virtual void onLanguageChanged();
};
