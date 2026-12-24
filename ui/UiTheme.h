#pragma once
#include "theme/ThemeManifest.h"
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QMargins>
#include <QString>
#include <functional>
class QObject;
class QWidget;
class QLabel;
class QFrame;
class QTabWidget;
class QScrollArea;
class QTableWidget;
class QVBoxLayout;
class ElaPushButton;
class ElaScrollArea;
namespace theme {
class ThemeManager;
}
namespace ui {
enum class Tone { Primary, Secondary, Success, Danger };
struct ScrollPage {
    ElaScrollArea* scroll = nullptr;
    QWidget* content = nullptr;
    QVBoxLayout* layout = nullptr;
};
// The only text sizes for new pages, in points.
inline constexpr int kTitleSize = 16, kSectionSize = 11, kBodySize = 10, kNoteSize = 9;
// Page margin, gap between parts and control height, in pixels.
struct Density {
    int margin = 16, gap = 12, control = 32;
};
Density activeDensity();
QString menuStyleSheet();
void initializeTheme(const QObject* lifetime, theme::ThemeManager* manager = nullptr);
theme::ThemeManager* themeManager();
theme::ThemePalette activePalette();
theme::ThemeMetrics activeMetrics();
QFont headingFont(int pointSize, bool bold = false);
QFont monoFont(int pointSize, bool bold = false);
QIcon appIcon(const QColor& accent = {});
void refreshTheme();
void onThemeChanged(QObject* receiver, std::function<void()> callback);
QString progressBarStyle();
void setProgressBarStyle(const QString& styleId);
void onProgressBarStyleChanged(QObject* receiver, std::function<void()> callback);
QLabel* label(const QString& text, int pointSize, Tone tone = Tone::Primary, QWidget* parent = nullptr);
void setTone(QLabel* label, Tone tone);
// setTone() that also follows later theme changes; label() does this already.
void keepTone(QLabel* label, Tone tone);
void styleCard(QFrame* card);
QFrame* makeCard(QWidget* parent = nullptr);
void styleToolScrollArea(QScrollArea* area);
ScrollPage makeToolPageScroll(QWidget* page, const QMargins& margins = {32, 28, 32, 28}, int spacing = 12);
void styleTabWidget(QTabWidget* tabWidget);
void styleTableWidget(QTableWidget* tableWidget);
void primaryButton(ElaPushButton* button);
void styleSegmentedButton(ElaPushButton* button, bool selected);
// Tab bars read '&' as a shortcut marker and hide it; this returns the label to
// pass to setTabText so "A & B" shows as written.
QString tabText(const QString& text);
// ElaPushButton paints its text as written, but its size comes from QPushButton,
// which drops '&' as a shortcut marker, so a label with '&' is cut off. Sets the
// text and a minimum width that fits it.
void setButtonText(ElaPushButton* button, const QString& text);
// Shows or hides a box inside a makeToolPageScroll() page. The page takes its
// new height before anything is painted; otherwise the box is first squeezed
// into the old height and everything above it jumps for a moment.
void setVisibleInPage(QWidget* box, bool visible);
}
