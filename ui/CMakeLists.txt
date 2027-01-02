add_library(ToolboxUI STATIC
    UiTheme.h UiTheme.cpp
    ToolFrame.h ToolFrame.cpp
    AiReport.h AiReport.cpp
    CommandPalette.h CommandPalette.cpp
    ShellChrome.h ShellChrome.cpp
    ThemePreviewWidget.h ThemePreviewWidget.cpp
    ThemeChoiceCard.h ThemeChoiceCard.cpp
    LazyToolPage.h LazyToolPage.cpp
    HomeToolCard.h HomeToolCard.cpp
    HomeHeaderChrome.h HomeHeaderChrome.cpp
    HomePage.h HomePage.cpp
    SettingsApiTab.h SettingsApiTab.cpp
    SettingsNavigationTab.h SettingsNavigationTab.cpp
    SettingsPage.h SettingsPage.cpp
    fun_progress/FunProgressTypes.h
    fun_progress/FunProgressHelpers.h
    fun_progress/FunProgressCatalog.h fun_progress/FunProgressCatalog.cpp
    fun_progress/FunProgressBar.h fun_progress/FunProgressBar.cpp
    fun_progress/FunRenderersBase.cpp
    fun_progress/FunRenderersPhysics.cpp
    fun_progress/FunRenderersFourthWall.cpp
    fun_progress/FunRenderersMeta.cpp
)
target_include_directories(ToolboxUI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
file(GLOB app_icons CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/resources/icons/app/*.png")
qt_add_resources(ToolboxUI ui_icons PREFIX "/icons" BASE "${PROJECT_SOURCE_DIR}/resources/icons" FILES
    "${PROJECT_SOURCE_DIR}/resources/icons/chevron-down.png"
    "${PROJECT_SOURCE_DIR}/resources/icons/chevron-down@2x.png"
    "${PROJECT_SOURCE_DIR}/resources/icons/chevron-down@3x.png"
    ${app_icons})
target_link_libraries(ToolboxUI PUBLIC ToolboxCore)
