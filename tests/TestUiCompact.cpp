#include "TestUi.h"

#include <algorithm>
#include <QTest>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaScrollArea.h>
#include <ElaTheme.h>
#include <QApplication>
#include <QBoxLayout>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTimeEdit>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyleOptionViewItem>
#include <QTabBar>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeView>

#include "LazyToolPage.h"
#include "MainWindow.h"
#include "UiTheme.h"
#include "services/AppSettings.h"
#include "tool/ToolRegistry.h"
#include "navigation/NavigationManager.h"
#include "RegexPage.h"
#include "RenamePage.h"
#include "MatrixPage.h"
#include "NoteCalcPage.h"
#include "TimePage.h"
#include "CurrencyPage.h"
#include "CutoutPage.h"
#include "PhantomTankPage.h"
#include "PrismTankPage.h"
#include "TreePage.h"
#include "UrlPage.h"
#include "HashPage.h"
#include "PdfImageExtractorPage.h"
#include "ExifPage.h"
#include "ImageCarrierPage.h"
#include "PrimePage.h"
#include "PolynomialPage.h"
#include "CircuitPage.h"
#include "KMapPage.h"
#include "DicePage.h"
#include "ProgressGalleryPage.h"
#include "ObfuscationPage.h"
#include "CasePage.h"
#include "DelimiterPage.h"
#include "Base64Page.h"
#include "MojibakePage.h"
#include "TextStylePage.h"
#include "VoiceDesignerPage.h"
#include "CharacterArtPage.h"
#include "ThemeStudioPage.h"
#ifdef Q_OS_WIN
#include "VaultPage.h"
#endif

namespace {
template <typename Page>
ToolPage* createToolPage(QWidget* parent)
{
    return new Page(parent);
}

// The choices in the title line of a page that has several modes.
QList<QPushButton*> modeButtons(const QWidget* page)
{
    const auto* modes = page->findChild<QWidget*>("toolModes");
    return modes ? modes->findChildren<QPushButton*>(QString(), Qt::FindDirectChildrenOnly) : QList<QPushButton*>();
}

constexpr struct {
    const char* id;
    ToolPage* (*factory)(QWidget*);
    int tabs;
    bool imageWorkspace = false;
} compactPages[] = {
    {"regex", createToolPage<regex_tool::RegexPage>, 4},
    {"rename", createToolPage<batch_rename::RenamePage>, 0},
    {"matrix", createToolPage<matrix::MatrixPage>, 3},
    {"note_calc", createToolPage<notecalc::NoteCalcPage>, 0},
    {"time", createToolPage<timecalc::TimePage>, 3},
    {"currency", createToolPage<currency::CurrencyPage>, 0},
    {"cutout", createToolPage<cutout::CutoutPage>, 0, true},
    {"phantom", createToolPage<phantom::PhantomTankPage>, 0, true},
    {"prism", createToolPage<prism::PrismTankPage>, 0, true},
    {"tree", createToolPage<tree_generator::TreePage>, 0},
    {"url", createToolPage<urlcodec::UrlPage>, 0},
    {"hash", createToolPage<security::HashPage>, 2},
    {"pdf", createToolPage<pdfextract::PdfImageExtractorPage>, 0},
    {"exif", createToolPage<exif_tool::ExifPage>, 2},
    {"carrier", createToolPage<carrier::ImageCarrierPage>, 2},
    {"prime", createToolPage<prime::PrimePage>, 0},
    {"polynomial", createToolPage<poly::PolynomialPage>, 0},
    {"circuit", createToolPage<circuit::CircuitPage>, 3},
    {"kmap", createToolPage<kmap::KMapPage>, 0},
    {"dice", createToolPage<dice::DicePage>, 0},
    {"progress_gallery", createToolPage<progress_gallery::ProgressGalleryPage>, 0},
    {"obfuscation", createToolPage<obfuscation::ObfuscationPage>, 0, true},
    {"case", createToolPage<case_converter::CasePage>, 0},
    {"delimiter", createToolPage<delimiter_tool::DelimiterPage>, 0},
    {"base64", createToolPage<Base64Page>, 0},
    {"mojibake", createToolPage<MojibakePage>, 6},
    {"text.style_converter", createToolPage<TextStylePage>, 0},
    {"voice_designer", createToolPage<VoiceDesignerPage>, 0},
    {"character_art", createToolPage<CharacterArtPage>, 0},
    {"theme_studio", createToolPage<theme_studio::ThemeStudioPage>, 0},
#ifdef Q_OS_WIN
    {"vault", createToolPage<vault::VaultPage>, 2},
#endif
};
}  // namespace

void TestUi::compactToolPages_data()
{
    QTest::addColumn<int>("pageIndex");
    QTest::addColumn<QString>("locale");
    for (int index = 0; index < static_cast<int>(std::size(compactPages)); ++index) {
        for (const auto* locale : {"en", "zh_CN", "zh_TW"})
            QTest::addRow("%s-%s", compactPages[index].id, locale) << index << QString::fromLatin1(locale);
    }
}

void TestUi::compactToolPages()
{
    QFETCH(int, pageIndex);
    QFETCH(QString, locale);
    const auto& spec = compactPages[pageIndex];
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("compact-layout.ini"));
    QVERIFY(settings.setLocale(locale));
    settings.setLastPage(spec.id);
    ToolRegistry tools;
    QVERIFY(tools.registerTool({.id = spec.id, .name = spec.id, .factory = spec.factory}));
    NavigationManager config;
    QVERIFY(config.addGroup({.id = "tools", .name = "Tools"}));
    QVERIFY(config.addItem({.toolId = spec.id, .groupId = "tools"}));

    MainWindow window(settings, tools, config);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(640, 480);
    window.show();
    auto* wrapper = window.findChild<LazyToolPage*>(spec.id);
    QVERIFY(wrapper && wrapper->page());
    auto* page = wrapper->page();
    auto* scroll = page->findChild<ElaScrollArea*>(QString(), Qt::FindDirectChildrenOnly);
    if (!scroll && QByteArrayView(spec.id) == "mojibake") {
        auto* sources = page->findChild<QStackedWidget*>("mojibakeSources");
        scroll = sources ? sources->currentWidget()->findChild<ElaScrollArea*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
    }
    QVERIFY(scroll);
    QCOMPARE(scroll->verticalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
    QCOMPARE(window.size(), QSize(640, 480));
    const QByteArrayView id(spec.id);
    if (id == "prism" || id == "phantom" || id == "obfuscation") {
        const char* canvasName = id == "prism" ? "prismCanvas"
            : id == "phantom" ? "phantomCanvas" : "obfuscationResultCanvas";
        const char* source = id == "prism" ? "Generated Prism Tank preview will appear here"
            : id == "phantom" ? "Generated Phantom Tank preview will appear here"
            : "Obfuscated or restored image will be previewed here";
        auto* canvas = page->findChild<QWidget*>(canvasName);
        QVERIFY(canvas);
        QVERIFY(!canvas->accessibleDescription().isEmpty());
        if (locale == "en") QCOMPARE(canvas->accessibleDescription(), QString::fromLatin1(source));
        else QVERIFY(canvas->accessibleDescription() != QString::fromLatin1(source));
    }
    if (id == "kmap") {
        auto* variables = page->findChild<ElaComboBox*>("kmapVariables");
        auto* board = page->findChild<QWidget*>("kmapBoard");
        QVERIFY(variables && board);
        const int smallBoard = board->minimumHeight();
        variables->setCurrentIndex(4);
        QTRY_VERIFY(board->minimumHeight() > smallBoard * 2);
    } else if (id == "dice" && locale == "en") {
        auto* formula = page->findChild<ElaLineEdit*>("diceFormula");
        auto* roll = page->findChild<ElaPushButton*>("diceRoll");
        auto* canvas = page->findChild<QWidget*>("diceCanvas");
        auto* history = page->findChild<QTableWidget*>("diceHistory");
        QVERIFY(formula && roll && canvas && history);
        const int previousRolls = history->rowCount();
        QTRY_VERIFY_WITH_TIMEOUT(roll->isEnabled(), 2500);
        formula->setText("100d6");
        roll->click();
        QCOMPARE(history->rowCount(), previousRolls + 1);
        QTRY_VERIFY(canvas->minimumHeight() > 750);
    } else if (id == "delimiter") {
        auto* input = page->findChild<ElaPlainTextEdit*>("delimiterEditor");
        auto* issues = page->findChild<QTableWidget*>("delimiterIssues");
        QVERIFY(input && issues);
        input->setPlainText("call(" + QString(300, 'a') + "]");
        QVERIFY(issues->rowCount() > 0);
    } else if (id == "obfuscation" && locale == "en") {
        const auto fixture = dir.filePath("source.png");
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(fixture));
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(fixture)});
        QDragEnterEvent drag(QPoint(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &drag);
        QVERIFY(drag.isAccepted());
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &drop);
        auto* run = page->findChild<ElaPushButton*>("obfuscationRun");
        auto* save = page->findChild<QPushButton*>("obfuscationSave");
        QVERIFY(run && save && run->isEnabled());
        run->click();
        QVERIFY(save->isEnabled());
    } else if (id == "carrier" && locale == "en") {
        const auto modes = modeButtons(page);
        auto* inspect = page->findChild<ElaLineEdit*>("carrierInspect");
        auto* preview = page->findChild<QLabel*>("carrierInspectPreview");
        auto* summary = page->findChild<QLabel*>("carrierAnalysisSummary");
        auto* extract = page->findChild<ElaPushButton*>("carrierExtractPayload");
        QCOMPARE(modes.size(), 2);
        QVERIFY(inspect && preview && summary && extract);
        modes[1]->click();
        window.resize(1180, 720);
        QTRY_COMPARE(scroll->verticalScrollBar()->maximum(), 0);
        QVERIFY(!summary->isVisibleTo(page));
        QVERIFY(preview->isHidden());
        QVERIFY(!extract->isEnabled());

        window.resize(640, 480);
        const auto fixture = dir.filePath("carrier.png");
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(fixture));
        QFile file(fixture);
        QVERIFY(file.open(QIODevice::Append));
        QCOMPARE(file.write("preview attachment"), qint64(18));
        file.close();
        inspect->setText(fixture);
        QVERIFY(QMetaObject::invokeMethod(inspect, "editingFinished"));
        QTRY_VERIFY(extract->isEnabled());
        QVERIFY(summary->isVisibleTo(page));
        QVERIFY(extract->isVisibleTo(page));
        QVERIFY(!preview->pixmap().isNull());
        inspect->setText(dir.filePath("missing.png"));
        QVERIFY(!extract->isEnabled());
        QVERIFY(!summary->isVisibleTo(page));
        QVERIFY(preview->isHidden());
    } else if (id == "exif" && locale == "en") {
        auto* table = page->findChild<QTableWidget*>("exifBatchTable");
        QVERIFY(table);
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::green);
        const auto first = dir.filePath("first.png");
        const auto second = dir.filePath("second.png");
        QVERIFY(image.save(first));
        QVERIFY(image.save(second));
        QMimeData dropped;
        dropped.setUrls({QUrl::fromLocalFile(first), QUrl::fromLocalFile(second)});
        QDragEnterEvent drag(QPoint(10, 10), Qt::CopyAction, &dropped, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &drag);
        QVERIFY(drag.isAccepted());
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &dropped, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &drop);
        QTRY_COMPARE(table->rowCount(), 2);
    }
    if (spec.tabs == 0) {
        if (id == "url") {
            auto* input = page->findChild<ElaPlainTextEdit*>("urlInput");
            auto* decode = page->findChild<QPushButton*>("urlDeepDecode");
            auto* candidate = page->findChild<QLineEdit*>("urlUtf8Candidate");
            auto* samples = page->findChild<QPushButton*>("urlSamples");
            QVERIFY(input && decode && candidate && samples && samples->menu());
            QCOMPARE(samples->menu()->actions().size(), 3);
            samples->menu()->actions()[1]->trigger();
            QCOMPARE(input->toPlainText(), QString("%C4%E3%BA%C3%CA%C0%BD%E7"));
            const QString sample(350, 'a');
            input->setPlainText(sample);
            decode->click();
            QCOMPARE(candidate->text(), sample);
        } else if (id == "case") {
            auto* input = page->findChild<ElaPlainTextEdit*>("caseInputText");
            auto* uppercase = page->findChild<ElaPlainTextEdit*>("casePreview0");
            auto* grid = page->findChild<QGridLayout*>("casePreviewGrid");
            QVERIFY(input && uppercase && grid);
            QCOMPARE(grid->count(), 11);
            input->setPlainText("Hello World\nSecond Line");
            QCOMPARE(uppercase->toPlainText(), QString("HELLO WORLD\nSECOND LINE"));
            QVERIFY(grid->itemAtPosition(1, 0));
            QVERIFY(!grid->itemAtPosition(0, 1));
            QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
            window.resize(1180, 720);
            QTRY_VERIFY(grid->itemAtPosition(0, 2));
            QCOMPARE(uppercase->toPlainText(), QString("HELLO WORLD\nSECOND LINE"));
        } else if (id == "tree") {
            auto* generate = page->findChild<ElaPushButton*>("treeGenerate");
            QVERIFY(generate && generate->isVisibleTo(page));
            QVERIFY(!scroll->isAncestorOf(generate));
        } else if (id == "rename") {
            // Every rule fits the narrow window, also with its further options open.
            auto* more = page->findChild<QPushButton*>("moreOptions");
            auto* execute = page->findChild<ElaPushButton*>("renameExecute");
            QVERIFY(more && execute && execute->isVisibleTo(page) && !scroll->isAncestorOf(execute));
            more->setChecked(true);
            for (const auto* rule : {"renameRuleInsert", "renameRuleNumber", "renameRuleCase", "renameRuleReplace"}) {
                auto* button = page->findChild<QPushButton*>(rule);
                QVERIFY(button);
                button->click();
                QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
                QVERIFY(button->mapTo(page, QPoint(button->width(), 0)).x() <= page->width());
            }
        } else if (id == "prime") {
            auto* input = page->findChild<ElaLineEdit*>("primeInput");
            auto* factors = page->findChild<QPlainTextEdit*>("primeFactors");
            auto* divisors = page->findChild<QPlainTextEdit*>("primeDivisors");
            QVERIFY(input && factors && divisors);
            // Results follow the input without a button, and none outlives its number.
            input->setText("13835058055282163712");
            QVERIFY(divisors->toPlainText().contains("13835058055282163712"));
            input->clear();
            QVERIFY(factors->toPlainText().isEmpty() && divisors->toPlainText().isEmpty());
            input->setText("12x");
            QVERIFY(!factors->toPlainText().isEmpty() && divisors->toPlainText().isEmpty());
            input->clear();
            QTest::keyClicks(input, "1,2");
            QCOMPARE(factors->toPlainText(), QStringLiteral("12 = 2^2 × 3"));
            QVERIFY(testui::saveUiShot(page, "prime.png"));
        } else if (id == "polynomial") {
            auto* degree = page->findChild<ElaComboBox*>("polynomialDegree");
            QVERIFY(degree && degree->findData(4) >= 0);
            degree->setCurrentIndex(degree->findData(4));
            auto* first = page->findChild<QWidget*>("polynomialTerm0");
            auto* last = page->findChild<QWidget*>("polynomialTerm4");
            QVERIFY(first && last);
            QTRY_VERIFY(last->isVisibleTo(page));
            QTRY_VERIFY(last->mapTo(page, QPoint()).y() > first->mapTo(page, QPoint()).y());
        } else if (id == "pdf" && locale == "en") {
            const auto fixture = dir.filePath("gallery.pdf");
            {
                QPdfWriter pdf(fixture);
                pdf.setResolution(72);
                QPainter painter(&pdf);
                for (int column = 0; column < 3; ++column) {
                    QImage image(128, 128, QImage::Format_RGB32);
                    image.fill(QColor::fromHsv(column * 75, 255, 255));
                    painter.drawImage(QPoint(16 + 130 * column, 16), image);
                }
            }
            auto* path = page->findChild<ElaLineEdit*>("pdfPathEdit");
            auto* scan = page->findChild<ElaPushButton*>("pdfScanBtn");
            auto* gallery = page->findChild<QGridLayout*>("pdfGalleryLayout");
            QVERIFY(path && scan && gallery);
            path->setText(fixture);
            scan->click();
            QTRY_COMPARE_WITH_TIMEOUT(gallery->count(), 3, 5000);
            QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
            auto* firstCard = gallery->itemAtPosition(0, 0)->widget();
            auto* selected = firstCard->findChild<QCheckBox*>();
            QVERIFY(selected);
            selected->setChecked(false);
            window.resize(1180, 720);
            QTRY_VERIFY(gallery->itemAtPosition(0, 2));
            QCOMPARE(gallery->itemAtPosition(0, 0)->widget(), firstCard);
            QVERIFY(!selected->isChecked());
        }
        QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
        if (!spec.imageWorkspace) return;
        auto* workspace = page->findChild<QBoxLayout*>(QString::fromLatin1(spec.id) + "Workspace");
        QVERIFY(workspace);
        QCOMPARE(workspace->direction(), QBoxLayout::TopToBottom);
        window.resize(1180, 720);
        QTRY_COMPARE(workspace->direction(), QBoxLayout::LeftToRight);
        QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
        return;
    }

    if (id == "vault") {
        // A generated password must be readable: nobody could open the file otherwise.
        auto* password = page->findChild<QLineEdit*>("vaultPassword");
        auto* random = page->findChild<QPushButton*>("vaultRandomPassword");
        auto* show = page->findChild<QPushButton*>("vaultShowPassword");
        QVERIFY(password && random && show);
        QCOMPARE(password->echoMode(), QLineEdit::Password);
        random->click();
        QCOMPARE(password->echoMode(), QLineEdit::Normal);
        QVERIFY(password->displayText().size() >= 16);
        show->click();
        QCOMPARE(password->echoMode(), QLineEdit::Password);
    }
    if (const auto modes = modeButtons(page); !modes.isEmpty()) {
        QCOMPARE(modes.size(), spec.tabs);
        for (auto* mode : modes) {
            mode->click();
            QVERIFY(mode->isChecked());
            QVERIFY(!mode->text().isEmpty());
            QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(), 0, 800);
            for (auto* button : modes) {
                QVERIFY2(page->rect().contains(QRect(button->mapTo(page, QPoint()), button->size())), qPrintable(button->text()));
                QVERIFY2(button->width() >= button->fontMetrics().horizontalAdvance(button->text()), qPrintable(button->text()));
            }
            if (id == "vault") {
                auto* action = page->findChild<ElaPushButton*>(mode == modes[0] ? "vaultEncrypt" : "vaultDecrypt");
                QVERIFY(action && action->isVisibleTo(page));
                QVERIFY(!scroll->isAncestorOf(action));
                QVERIFY(action->width() >= action->fontMetrics().horizontalAdvance(action->text()));
            }
        }
        return;
    }
    QVERIFY2(false, "a page with modes needs its mode switcher in the title line");
}

void TestUi::timeCalendarDisplay_data()
{
    QTest::addColumn<QString>("locale");
    QTest::addColumn<bool>("dark");
    for (const auto* locale : {"en", "zh_CN", "zh_TW"}) {
        QTest::addRow("%s-light", locale) << QString::fromLatin1(locale) << false;
        QTest::addRow("%s-dark", locale) << QString::fromLatin1(locale) << true;
    }
}

void TestUi::timeCalendarDisplay()
{
    QFETCH(QString, locale);
    QFETCH(bool, dark);
    const auto previousTheme = eTheme->getThemeMode();
    const auto restoreTheme = qScopeGuard([previousTheme] { eTheme->setThemeMode(previousTheme); });
    eTheme->setThemeMode(dark ? ElaThemeType::Dark : ElaThemeType::Light);

    QTemporaryDir dir;
    AppSettings settings(dir.filePath("time-calendar.ini"));
    QVERIFY(settings.setLocale(locale));
    timecalc::TimePage page;
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(640, 480);
    page.show();
    const auto modes = modeButtons(&page);
    QCOMPARE(modes.size(), 3);
    auto* scroll = page.findChild<ElaScrollArea*>();
    auto* start = page.findChild<QDateTimeEdit*>("timeStartDateTime");
    auto* end = page.findChild<QDateTimeEdit*>("timeEndDateTime");
    auto* summary = page.findChild<QLabel*>("timeDurationSummary");
    auto* workdays = page.findChild<QLabel*>("timeBusinessDays");
    QVERIFY(scroll && start && end && summary && workdays);
    start->setDateTime(QDateTime(QDate(2026, 11, 26), QTime(12, 0)));
    end->setDateTime(start->dateTime().addDays(7));
    const QString expected = locale == "en" ? QStringLiteral("1 week")
        : locale == "zh_CN" ? QStringLiteral("1 周") : QStringLiteral("1 週");
    QCOMPARE(summary->text(), expected);
    QVERIFY(workdays->text().startsWith(locale == "en" ? QStringLiteral("5 days") : QStringLiteral("5 天")));
    auto* quickAddMenu = page.findChild<QPushButton*>("timeQuickAdd");
    QVERIFY(quickAddMenu && quickAddMenu->menu());
    const auto quickAdd = quickAddMenu->menu()->actions();
    QCOMPARE(quickAdd.size(), 5);
    QCOMPARE(quickAdd.first()->text(), locale == "en" ? QStringLiteral("+1 Day") : QStringLiteral("+1 天"));

    const struct { int tab; const char* name; } editors[] = {
        {0, "timeStartDateTime"}, {0, "timeEndDateTime"},
        {1, "timeSourceDateTime"}, {2, "timeOffsetDate"}
    };
    for (const auto& [tab, name] : editors) {
        modes[tab]->click();
        auto* edit = page.findChild<QDateTimeEdit*>(name);
        QVERIFY2(edit && edit->calendarPopup(), name);
        scroll->ensureWidgetVisible(edit);
        auto* calendar = edit->calendarWidget();
        QVERIFY(calendar);

        const auto input = edit->grab().toImage();
        const auto background = input.pixelColor(input.width() * 3 / 4, input.height() / 2);
        QVERIFY2(dark ? background.lightness() < 120 : background.lightness() > 160, name);

        QTest::mouseClick(edit, Qt::LeftButton, Qt::NoModifier, QPoint(edit->width() - 9, edit->height() / 2));
        QTRY_VERIFY_WITH_TIMEOUT(calendar->isVisible(), 800);
        auto* grid = calendar->findChild<QTableView*>();
        QVERIFY(grid);
        QVERIFY(grid->model()->rowCount() >= 7);
        const bool showsWeekNumbers = calendar->verticalHeaderFormat() == QCalendarWidget::ISOWeekNumbers;
        QCOMPARE(grid->model()->columnCount(), showsWeekNumbers ? 8 : 7);
        for (int row = 0; row < grid->model()->rowCount(); ++row) {
            for (int column = 0; column < grid->model()->columnCount(); ++column) {
                const auto index = grid->model()->index(row, column);
                QStyleOptionViewItem option;
                option.initFrom(grid);
                option.index = index;
                option.rect = grid->visualRect(index);
                option.features = QStyleOptionViewItem::HasDisplay;
                option.text = index.data().toString();
                QVERIFY(grid->viewport()->rect().contains(option.rect));
                const auto textRect = grid->style()->subElementRect(QStyle::SE_ItemViewItemText, &option, grid);
                QVERIFY2(textRect.width() >= option.fontMetrics.horizontalAdvance(option.text), qPrintable(option.text));
            }
        }

        const auto dayCell = grid->visualRect(grid->model()->index(3, 3));
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, dayCell.center());
        QCOMPARE(edit->date(), calendar->selectedDate());
        QTRY_VERIFY_WITH_TIMEOUT(!calendar->isVisible(), 800);
    }
}

void TestUi::openedDetailsAreNotSqueezed_data()
{
    QTest::addColumn<int>("pageIndex");
    for (int index = 0; index < static_cast<int>(std::size(compactPages)); ++index)
        QTest::addRow("%s", compactPages[index].id) << index;
}

void TestUi::openedDetailsAreNotSqueezed()
{
    // Folded parts are easily missed: open each one, in each mode of the page, and look again.
    QFETCH(int, pageIndex);
    const auto& spec = compactPages[pageIndex];
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("details.ini"));
    QVERIFY(settings.setLocale("zh_CN"));
    settings.setLastPage(spec.id);
    ToolRegistry tools;
    QVERIFY(tools.registerTool({.id = spec.id, .name = spec.id, .factory = spec.factory}));
    NavigationManager config;
    QVERIFY(config.addGroup({.id = "tools", .name = "Tools"}));
    QVERIFY(config.addItem({.toolId = spec.id, .groupId = "tools"}));
    MainWindow window(settings, tools, config);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    auto* wrapper = window.findChild<LazyToolPage*>(spec.id);
    QVERIFY(wrapper && wrapper->page());
    auto* page = wrapper->page();
    QList<QPushButton*> modes{nullptr}, folds;
    for (auto* button : page->findChildren<QPushButton*>()) {
        if (button->property("tbKind") == "segment") modes << button;
        if (button->objectName() == "moreOptions" || button->objectName().endsWith("DetailsToggle")) folds << button;
    }
    for (const QSize size : {QSize(1400, 820), QSize(640, 480)}) {
        window.resize(size);
        for (auto* mode : modes) {
            if (mode && !mode->isVisible()) continue;
            if (mode) mode->click();
            // The page has settled once its folds rest; on a busy PC that takes a while.
            const auto places = [&folds, page] { QList<QPoint> at; for (const auto* fold : folds) at << fold->mapTo(page, QPoint()); return at; };
            for (int still = 0, tries = 0; still < 4 && tries < 60; ++tries) { const auto at = places(); QTest::qWait(50); still = places() == at ? still + 1 : 0; }
            for (auto* fold : folds) {
                if (!fold->isVisible() || fold->isChecked()) continue;
                // What was clicked stays under the pointer.
                const auto before = fold->mapTo(page, QPoint());
                fold->click();
                QTest::qWait(250);
                const bool scrolls = std::ranges::any_of(page->findChildren<QScrollArea*>(), [fold](const auto* area) { return area->isAncestorOf(fold) && area->verticalScrollBar()->value() > 0; });
                if (!scrolls) QVERIFY2(fold->mapTo(page, QPoint()) == before, qPrintable(QStringLiteral("%1 moved from %2 to %3").arg(fold->text()).arg(before.y()).arg(fold->mapTo(page, QPoint()).y())));
            }
            [[maybe_unused]] const bool settled = QTest::qWaitFor([page] { return testui::squeezedParts(page).isEmpty(); }, 2000);
            const auto squeezed = testui::squeezedParts(page);
            QVERIFY2(squeezed.isEmpty(), qPrintable(QStringLiteral("%1 px, mode %2:\n%3").arg(size.width()).arg(mode ? mode->text() : QString(), squeezed.join('\n'))));
        }
    }
}
