#include <QTest>
#include <QTemporaryDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <ElaTheme.h>
#include "Application.h"
#include "CommandPalette.h"
#include "HomePage.h"
#include "ShellChrome.h"
#include "tool/ToolPage.h"
#include "MainWindow.h"
#include "LazyToolPage.h"
#include "services/AppSettings.h"
#include "tool/ToolRegistry.h"
#include <algorithm>
#include <memory>

namespace {
class TestApplication : public QObject {
    Q_OBJECT
public:
    explicit TestApplication(Application& app) : m_app(app) {}
private slots:
    void newNameKeepsEarlierData();
    void registersAllToolsAndOpensPages();
    void namesAreShortAndTheSameEverywhere();
private:
    Application& m_app;
};

void TestApplication::newNameKeepsEarlierData() {
    // Themes, navigation and repair history live in a folder with this name since 0.1.
    QCOMPARE(QCoreApplication::applicationName(), QStringLiteral("Toolbox"));
    QVERIFY(QCoreApplication::organizationName().isEmpty());
    const auto original = m_app.settings()->localePreference();
    const std::pair<QString, QString> titles[] = {
        {"en", "Mojibox"}, {"zh_CN", QStringLiteral("拾遗匣 Mojibox")}, {"zh_TW", QStringLiteral("拾遺匣 Mojibox")}};
    for (const auto& [locale, title] : titles) {
        QVERIFY(m_app.settings()->setLocale(locale));
        QTRY_COMPARE(m_app.window()->windowTitle(), title);
    }
    QVERIFY(m_app.settings()->setLocale(original));
}

void TestApplication::registersAllToolsAndOpensPages() {
    auto* window = m_app.window();
    auto* tools = m_app.tools();
    auto* settings = m_app.settings();
    QVERIFY(window && tools && settings);
    QVERIFY(settings->followsSystemTheme());
    QCOMPARE(settings->themePreference(), QStringLiteral("system"));
    QCOMPARE(eTheme->getThemeMode(), settings->themeMode());
    const auto homeKey = window->pageKey(QStringLiteral("home"));
    QVERIFY(!homeKey.isEmpty());
    QCOMPARE(window->getCurrentNavigationPageKey(), homeKey);

    const auto all = tools->allTools();
#ifdef Q_OS_WIN
    QCOMPARE(all.size(), 31);
#else
    QCOMPARE(all.size(), 30);
#endif

    QSet<QString> ids;
    for (const auto& descriptor : all) {
        QVERIFY(!descriptor.id.isEmpty());
        QVERIFY(!descriptor.description.isEmpty());
        QVERIFY(!ids.contains(descriptor.id));
        ids.insert(descriptor.id);
        QVERIFY(static_cast<bool>(descriptor.factory));
        QVERIFY(!window->pageKey(descriptor.id).isEmpty());
    }

    const auto lazyPages = window->findChildren<LazyToolPage*>();
    QCOMPARE(lazyPages.size(), all.size());

    for (const auto& id : {QStringLiteral("encoding.mojibake"),
                           QStringLiteral("text.style_converter"),
                           QStringLiteral("speech.voice_designer"),
                           QStringLiteral("casual.progress_gallery"),
                           QStringLiteral("math.note_calc"),
                           QStringLiteral("utility.currency"),
                           QStringLiteral("utility.theme_studio"),
                           QStringLiteral("settings")}) {
        const auto key = window->pageKey(id);
        QVERIFY(!key.isEmpty());
        window->navigation(key);
        QTRY_COMPARE(window->getCurrentNavigationPageKey(), key);
    }

    QVERIFY(window->close());
}

void TestApplication::namesAreShortAndTheSameEverywhere() {
    const auto all = m_app.tools()->allTools();
    for (const QString locale : {"zh_CN", "zh_TW"}) {
        QVERIFY(m_app.settings()->setLocale(locale));
        for (const auto& descriptor : all) {
            const QString name = QCoreApplication::translate("Tools", descriptor.name.toUtf8().constData());
            const auto han = std::ranges::count_if(name, [](const QChar c) { return c.script() == QChar::Script_Han; });
            QVERIFY2(han > 0 && han <= 8, qPrintable(name));
            const std::unique_ptr<QWidget> page(descriptor.factory(nullptr));
            const auto labels = page->findChildren<QLabel*>();
            QVERIFY2(std::ranges::any_of(labels, [&name](const QLabel* label) { return label->text() == name; }),
                     qPrintable(locale + " page title differs from " + name));
        }
    }

    // Every earlier name still finds its tool on the home page, in the sidebar filter and in the command palette.
    auto* home = m_app.window()->findChild<HomePage*>();
    auto* search = home->findChild<QLineEdit*>("homeSearchEdit");
    auto* sidebar = m_app.window()->findChild<WorkbenchSidebar*>();
    auto* filter = sidebar->findChild<QLineEdit*>("workbenchFilterEdit");
    auto* palette = m_app.window()->findChild<CommandPalette*>();
    QVERIFY(palette);
    palette->openWithRecent({});
    auto* jump = palette->findChild<QLineEdit*>("commandPaletteInput");
    auto* found = palette->findChild<QListWidget*>("commandPaletteList");
    QVERIFY(search && filter && jump && found);
    int renamed = 0;
    for (const auto& descriptor : all) {
        for (const QString& name : descriptor.keywords.split(" / ", Qt::SkipEmptyParts)) {
            ++renamed;
            search->setText(name);
            filter->setText(name);
            jump->setText(name);
            QCoreApplication::processEvents();
            const auto* card = home->findChild<QWidget*>("homeCard_" + descriptor.id);
            const auto* button = sidebar->findChild<QPushButton*>("workbenchBtn_" + descriptor.id);
            QVERIFY2(card && !card->isHidden(), qPrintable("home: " + name));
            bool listed = false;
            for (int i = 0; i < found->count(); ++i) listed |= found->item(i)->data(Qt::UserRole).toString() == descriptor.id;
            QVERIFY2(listed, qPrintable("palette: " + name));
            QVERIFY2(button && !button->isHidden(), qPrintable("sidebar: " + name));
        }
    }
    QVERIFY(renamed >= 22);
}
}  // namespace

int main(int argc, char* argv[]) {
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    Application app(argc, argv, dir.filePath("app.ini"), true);
    TestApplication test(app);
    return QTest::qExec(&test, argc, argv);
}
#include "TestApplication.moc"
