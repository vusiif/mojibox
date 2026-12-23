#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class AppSettings;
class ElaComboBox;
class ElaFlowLayout;
class ElaScrollArea;
class NavigationManager;
class QAction;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class SettingsApiTab;
class SettingsNavigationTab;
class ToolRegistry;

namespace theme {
class ThemeManager;
}
namespace ui {
class FunProgressBar;
class Segmented;
enum class Tone;
}

class SettingsPage : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPage(AppSettings& settings, QWidget* parent = nullptr,
                          const ToolRegistry* tools = nullptr,
                          NavigationManager* navigation = nullptr,
                          theme::ThemeManager* themeManager = nullptr);
    void refreshNavigationView();
    void refreshThemeList();

signals:
    void navigationResetRequested();
    void openThemeStudioRequested();
    void openProgressGalleryRequested();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* buildAppearanceTab();
    void refreshRules();
    void showThemeStatus(const QString& text, ui::Tone tone);
    void retranslate();
    void synchronize();
    void synchronizeThemeUi();
    void populateProgressStyleCombo();
    void updateThemeCardSizing();
    bool confirmDestructive(const QString& title, const QString& text) const;

    AppSettings& m_settings;
    theme::ThemeManager* m_themeManager = nullptr;

    ElaScrollArea* m_scroll = nullptr;
    QLabel* m_title = nullptr;
    ui::Segmented* m_tabBar = nullptr;
    QStackedWidget* m_tabs = nullptr;

    // Appearance & Theme tab
    QLabel* m_languageLabel = nullptr;
    QLabel* m_themeLabel = nullptr;
    QLabel* m_error = nullptr;
    ElaComboBox* m_language = nullptr;
    ElaComboBox* m_theme = nullptr;
    QList<QFrame*> m_rules;
    QWidget* m_themeCardHost = nullptr;
    ElaFlowLayout* m_themeCardLayout = nullptr;
    QList<QWidget*> m_themeCards;
    QString m_lastThemeListLocale;
    bool m_themeCardsBuilt = false;
    QLabel* m_uiThemeLabel = nullptr;
    QLabel* m_uiAccentLabel = nullptr;
    QLabel* m_uiThemeDesc = nullptr;
    QLabel* m_uiThemeStatus = nullptr;
    ElaComboBox* m_uiAccentCombo = nullptr;
    QWidget* m_accentRow = nullptr;
    QFrame* m_accentRule = nullptr;
    QPushButton* m_manageThemesBtn = nullptr;
    QAction* m_openStudio = nullptr;
    QAction* m_importTheme = nullptr;
    QAction* m_exportTheme = nullptr;
    QAction* m_cloneTheme = nullptr;
    QAction* m_deleteTheme = nullptr;

    QLabel* m_progressStyleLabel = nullptr;
    ElaComboBox* m_progressStyleCombo = nullptr;
    QPushButton* m_openProgressGalleryBtn = nullptr;
    ui::FunProgressBar* m_progressPreview = nullptr;

    SettingsApiTab* m_apiTab = nullptr;
    SettingsNavigationTab* m_navTab = nullptr;
};
