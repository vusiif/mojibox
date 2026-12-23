#pragma once
#include "UiTheme.h"
#include <ElaWidgetToolsDef.h>
#include <QCoreApplication>
#include <QFrame>
#include <QObject>
#include <functional>
class QBoxLayout;
class QButtonGroup;
class QHBoxLayout;
class QMenu;
class QPushButton;
class QToolButton;
namespace ui {
enum class FlatKind { Quiet, Outline };
// A button for everything that is not the page's main action. Quiet ones show no
// border until hovered. Colours come from the app style sheet, so themes apply.
QPushButton* flatButton(QWidget* parent, const char* name, ElaIconType::IconName icon = ElaIconType::None,
                        FlatKind kind = FlatKind::Quiet);
void setFlatIcon(QPushButton* button, ElaIconType::IconName icon);
QMenu* themedMenu(QWidget* parent);

// A row of choices of which one is active.
class Segmented final : public QFrame {
public:
    explicit Segmented(QWidget* parent = nullptr);
    QPushButton* add(const char* name);
    void setText(int index, const QString& text);
    void setCurrent(int index);
    [[nodiscard]] int current() const;
    // Called when another choice becomes active, by the user or by setCurrent().
    std::function<void(int)> onChanged;

private:
    QButtonGroup* m_group;
    QHBoxLayout* m_layout;
};

// Seldom used settings, folded away. setModified() tells the user that a folded
// setting differs from its default.
class MoreOptions final : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(ui::MoreOptions)
public:
    explicit MoreOptions(QWidget* parent = nullptr);
    [[nodiscard]] QWidget* box() const { return m_box; }
    void setModified(bool modified);
    void setExpanded(bool expanded);

protected:
    void changeEvent(QEvent* event) override;

private:
    void refresh();
    QPushButton* m_toggle;
    QWidget* m_box;
    bool m_modified = false;
};

// A titled part of a page: heading on the left, its own actions on the right.
struct Pane {
    QWidget* widget = nullptr;
    QLabel* title = nullptr;
    QHBoxLayout* header = nullptr;
    QVBoxLayout* body = nullptr;
};
Pane makePane(QWidget* parent);

// Lays out a tool page: a title line, a scrolling middle and a bar at the bottom
// that never scrolls and holds the status and the main button. Margins, gaps and
// control heights follow the theme's density. Place widgets only; colours, fonts
// and corners stay with the theme.
class ToolFrame final : public QObject {
public:
    explicit ToolFrame(QWidget* page);
    void setTitle(const QString& title, const QString& help);
    void setMode(QWidget* mode);
    void addAction(QWidget* action);
    [[nodiscard]] QWidget* content() const { return m_content; }
    [[nodiscard]] QVBoxLayout* body() const { return m_body; }
    // Two parts side by side when there is room, otherwise one above the other.
    QBoxLayout* addSplit(QWidget* first, QWidget* second, int firstStretch, int secondStretch);
    [[nodiscard]] QLabel* status() const { return m_status; }
    void setStatus(const QString& text, Tone tone = Tone::Secondary);
    void addFooterButton(QWidget* button);
    void addProgress(QWidget* progress);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyDensity();
    void arrange();
    QWidget* m_page;
    QWidget* m_header;
    QVBoxLayout* m_headerRows;
    QHBoxLayout* m_titleRow;
    QHBoxLayout* m_modeRow;
    QHBoxLayout* m_actions;
    QLabel* m_title;
    QToolButton* m_help;
    QWidget* m_mode = nullptr;
    bool m_modeBelow = false;
    QWidget* m_content;
    QVBoxLayout* m_body;
    QBoxLayout* m_split = nullptr;
    QFrame* m_footer;
    QVBoxLayout* m_footerRows;
    QHBoxLayout* m_footerRow;
    QLabel* m_status;
};
}
