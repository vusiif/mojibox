#pragma once
#include "UiTheme.h"
#include <ElaWidgetToolsDef.h>
#include <QCoreApplication>
#include <QFrame>
#include <QObject>
#include <QPointer>
#include <functional>
#include <initializer_list>
#include <utility>
class QBoxLayout;
class QButtonGroup;
class QFormLayout;
class QHBoxLayout;
class QMenu;
class QPushButton;
class QToolButton;
class QVariantAnimation;
class QVBoxLayout;
namespace ui {
enum class FlatKind { Quiet, Outline };
// A button for everything that is not the page's main action. Quiet ones show no
// border until hovered. Colours come from the app style sheet, so themes apply.
QPushButton* flatButton(QWidget* parent, const char* name, ElaIconType::IconName icon = ElaIconType::None,
                        FlatKind kind = FlatKind::Quiet);
// A quiet button that opens a menu, such as the examples of a page.
QPushButton* menuButton(QWidget* parent, const char* name, ElaIconType::IconName icon = ElaIconType::ChevronDown);
void setFlatIcon(QPushButton* button, ElaIconType::IconName icon);
QMenu* themedMenu(QWidget* parent);

// A column for a part of a page that holds wrapped text next to anything with a minimum
// height, such as a text box. A plain QVBoxLayout can get too little room there, and its
// rows then lie on top of each other.
QVBoxLayout* makeRows(QWidget* part);

// A row of choices of which one is active.
class Segmented final : public QFrame {
public:
    explicit Segmented(QWidget* parent = nullptr);
    QPushButton* add(const char* name);
    [[nodiscard]] QPushButton* button(int index) const;
    void setText(int index, const QString& text);
    void setCurrent(int index);
    [[nodiscard]] int current() const;
    // Called when another choice becomes active, by the user or by setCurrent().
    std::function<void(int)> onChanged;

private:
    QButtonGroup* m_group;
    QHBoxLayout* m_layout;
};

// Makes a change to what an area shows and fades the old picture out over the new one.
void crossFade(QWidget* area, const std::function<void()>& change);

// Seldom used settings, folded away. setModified() tells the user that a folded
// setting differs from its default. They slide out below their button, which must
// stay where it was clicked: put them above whatever takes the free height of the
// page, never below it, or that part shrinks and the button moves up.
class MoreOptions final : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(ui::MoreOptions)
public:
    explicit MoreOptions(QWidget* parent = nullptr);
    [[nodiscard]] QWidget* box() const { return m_box; }
    void setModified(bool modified);
    void setExpanded(bool expanded);
    // Says what is folded away; "More options" without one.
    void setTitle(const QString& title);
    // Moves the button into a row of the page, before the item at index. The rest belongs right
    // below that row and takes no room while closed. The button is there while this is visible.
    void placeButton(QHBoxLayout* row, int index);
    void setVisible(bool visible) override;
    // Shows the options in a panel over the page instead, so that nothing on the page moves.
    // For settings that are set and left; what must stay in view belongs in the page. Needs
    // placeButton(). A click elsewhere, Esc or the button closes the panel.
    void setFloating();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    class Clip;
    class Panel;
    void refresh();
    void slide(bool open);
    void setPart(double part);
    void syncPlaced();
    void openPanel();
    void closePanel();
    void placePanel();
    bool watchPanel(QObject* watched, QEvent* event);
    QPushButton* m_toggle;
    Clip* m_clip;
    QWidget* m_box;
    QPointer<Panel> m_panel;  // if the options float; it belongs to the page while open
    QWidget* m_row = nullptr;  // that holds the button, if placeButton() moved it
    QVariantAnimation* m_slide;
    double m_part = 0;  // of the box that is out
    bool m_offered = true;
    QString m_title;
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
// Names on the left, fields or values on the right; long names go above their field.
QFormLayout* makeForm();
// A value the user may select, such as a computed number.
QLabel* valueLabel(QWidget* parent, int pointSize = kBodySize, bool bold = false);

// Lays out a tool page: a title line, a scrolling middle and a bar at the bottom
// that never scrolls and holds the status and the main button. Margins, gaps and
// control heights follow the theme's density. Place widgets only; colours, fonts
// and corners stay with the theme.
class ToolFrame final : public QObject {
    Q_DECLARE_TR_FUNCTIONS(ui::ToolFrame)
public:
    // With pages, the frame is only the title line above them: each of these pages
    // has a frame of its own, without a title line, for its middle and its bar.
    explicit ToolFrame(QWidget* page, QWidget* pages = nullptr);
    void setTitle(const QString& title, const QString& help);
    void hideTitle() { m_header->hide(); }
    void setMode(QWidget* mode);
    // Adds a choice to the switch in the title line and returns the part of the page it shows.
    QVBoxLayout* addMode(const char* name);
    void setModeText(int mode, const QString& text) { m_modes->setText(mode, text); }
    void setCurrentMode(int mode) { m_modes->setCurrent(mode); }
    [[nodiscard]] int currentMode() const { return m_modes->current(); }
    std::function<void(int)> onModeChanged;
    void addAction(QWidget* action);
    [[nodiscard]] QWidget* content() const { return m_content; }
    [[nodiscard]] QVBoxLayout* body() const { return m_body; }
    // Two parts side by side when there is room, otherwise one above the other.
    QBoxLayout* addSplit(QWidget* first, QWidget* second, int firstStretch, int secondStretch);
    // The same for any number of parts with their widths, inside one mode of the page.
    QBoxLayout* addSplit(QVBoxLayout* into, std::initializer_list<std::pair<QWidget*, int>> parts, int stretch = 1);
    [[nodiscard]] QLabel* status() const { return m_status; }
    void setStatus(const QString& text, Tone tone = Tone::Secondary);
    // Puts text on the clipboard and says so in the status line.
    void copy(const QString& text);
    // A second text beside the buttons, below the status.
    void addStatusLine(QLabel* line);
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
    QWidget* m_content = nullptr;
    QVBoxLayout* m_body = nullptr;
    QList<QBoxLayout*> m_splits;
    Segmented* m_modes = nullptr;
    QList<QWidget*> m_modeParts;
    bool m_hasFooterButton = false;
    QFrame* m_footer;
    QVBoxLayout* m_footerRows;
    QHBoxLayout* m_footerRow;
    QVBoxLayout* m_statusLines;
    QLabel* m_status;
};
}
