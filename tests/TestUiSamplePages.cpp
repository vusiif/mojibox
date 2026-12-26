#include "TestUi.h"

#include <ElaCheckBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaSlider.h>
#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPushButton>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include <thread>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

#include <ElaTheme.h>

#include "Base64Page.h"
#include "CurrencyPage.h"
#include "MojibakePage.h"
#include "NoteCalcEditor.h"
#include "NoteCalcPage.h"
#include "NoteCalcRates.h"
#include "PhantomTankPage.h"
#include "RenamePage.h"
#include "TestHttpServer.h"
#include "UiTheme.h"
#include "services/AppSettings.h"
#include "theme/ThemeManager.h"

namespace {
void drop(QWidget* page, const QStringList& paths, const QPointF at = {5, 5})
{
    QMimeData mime;
    QList<QUrl> urls;
    for (const auto& path : paths) urls << QUrl::fromLocalFile(path);
    mime.setUrls(urls);
    // Qt delivers a drop only to the widget that accepted the drag before.
    QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(page, &enter);
    QDropEvent event(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(page, &event);
}
void showHidden(QWidget& page, const QSize size = {760, 640})
{
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(size);
    page.show();
    QCoreApplication::processEvents();
}
QString state(const QWidget& page);
// Copies once the clipboard is free: clipboard managers may hold it after a change.
bool copyDone(const QWidget& page, QAbstractButton* copy, const QString& done)
{
    return QTest::qWaitFor([&] { copy->click(); return state(page) == done; }, 5000);
}
QString state(const QWidget& page) { return page.findChild<QLabel*>("statusLabel")->text(); }
}

void TestUi::base64Page()
{
    Base64Page page;
    showHidden(page);
    auto* input = page.findChild<ElaPlainTextEdit*>("inputText");
    auto* output = page.findChild<ElaPlainTextEdit*>("outputText");
    auto* reuse = page.findChild<QPushButton*>("reuseButton");
    auto* decode = page.findChild<QPushButton*>("decodeButton");
    auto* copy = page.findChild<ElaPushButton*>("copyButton");
    QVERIFY(input && output && reuse && decode && copy);
    QVERIFY(!copy->isEnabled() && reuse->isHidden());
    // Side by side when there is room.
    QCOMPARE(input->mapTo(&page, QPoint()).y(), output->mapTo(&page, QPoint()).y());

    input->setPlainText(QStringLiteral("你好"));
    QCOMPARE(output->toPlainText(), QString("5L2g5aW9"));
    reuse->click();
    QVERIFY(decode->isChecked());
    QCOMPARE(input->toPlainText(), QString("5L2g5aW9"));
    QCOMPARE(output->toPlainText(), QStringLiteral("你好"));
    input->setPlainText("/w==");
    QCOMPARE(output->toPlainText(), QString("FF"));
    QVERIFY(reuse->isHidden());
    input->setPlainText("@@");
    QVERIFY(output->toPlainText().isEmpty() && !copy->isEnabled());

    page.findChild<QPushButton*>("encodeButton")->click();
#ifdef Q_OS_WIN
    {
        // While another program holds the clipboard, a refused copy must not be reported as done.
        QSemaphore held, release;
        bool opened = false;
        std::thread holder([&] {
            for (int i = 0; i < 300 && !opened; ++i) { opened = OpenClipboard(nullptr); if (!opened) Sleep(50); }
            held.release();
            release.acquire();
            if (opened) CloseClipboard();
        });
        // A clipboard manager may be waiting for this process to hand over earlier content.
        while (!held.tryAcquire(1, 20)) QCoreApplication::processEvents();
        input->setPlainText(QString(120'000, 'a'));
        copy->click();
        const auto refused = state(page);
        // The long text was still waiting for its pause: copying does not wait for it.
        const auto converted = output->toPlainText().size();
        release.release();
        holder.join();
        QVERIFY(opened);
        QCOMPARE(converted, 160'000);
        QCOMPARE(refused, QString("Another program is using the clipboard. Try again."));
    }
#endif
    input->setPlainText("Hello");
    QVERIFY(copyDone(page, copy, "Copied to clipboard"));
    QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::clipboard()->text(), QString("SGVsbG8="), 3000);
    page.findChild<QPushButton*>("pasteButton")->click();
    QCOMPARE(input->toPlainText(), QString("SGVsbG8="));
    QVERIFY(testui::saveUiShot(&page, "base64.png"));
}

void TestUi::renamePage()
{
    QTemporaryDir dir;
    QStringList paths;
    for (const auto* name : {"IMG_1.txt", "IMG_2.txt", "note.txt"}) {
        paths << dir.filePath(name);
        QFile file(paths.last());
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    batch_rename::RenamePage page;
    showHidden(page);
    auto* table = page.findChild<QTableWidget*>("renamePreview");
    auto* zone = page.findChild<QWidget*>("renameDropZone");
    auto* execute = page.findChild<ElaPushButton*>("renameExecute");
    auto* undo = page.findChild<QPushButton*>("renameUndo");
    auto* up = page.findChild<QPushButton*>("renameUp");
    auto* find = page.findChild<ElaLineEdit*>("renameFind");
    auto* replace = page.findChild<ElaLineEdit*>("renameReplace");
    QVERIFY(table && zone && execute && undo && up && find && replace);
    QVERIFY(zone->isVisible() && table->isHidden() && !execute->isEnabled());

    drop(&page, paths);
    QCOMPARE(table->rowCount(), 3);
    QVERIFY(zone->isHidden() && table->isVisible() && !execute->isEnabled());
    find->setText("IMG_");
    replace->setText("trip-");
    QVERIFY(execute->isEnabled());
    QCOMPARE(execute->text(), QString("Rename 2 file(s)"));
    QCOMPARE(table->item(0, 1)->text(), QString("trip-1.txt"));

    // Row actions appear with a selection.
    QVERIFY(up->isHidden() && undo->isHidden());
    table->selectRow(1);
    QVERIFY(up->isVisible() && up->isEnabled());
    up->click();
    QCOMPARE(table->item(0, 0)->text(), QString("IMG_2.txt"));

    // Clashing names block the batch.
    find->setText("IMG_\\d");
    replace->setText("same");
    page.findChild<ElaCheckBox*>()->setChecked(false);
    for (auto* check : page.findChildren<ElaCheckBox*>()) if (check->text() == "Regex") check->setChecked(true);
    QVERIFY(!execute->isEnabled());
    QCOMPARE(table->item(0, 2)->text(), QString("Name taken"));
    replace->setText("ok-$0");
    QVERIFY(execute->isEnabled());

    execute->click();
    QTRY_VERIFY(undo->isVisible());
    QCOMPARE(state(page), QString("Renamed 2 file(s)"));
    QVERIFY(!execute->isEnabled() && execute->isVisible());
    QVERIFY(QFile::exists(dir.filePath("ok-IMG_1.txt")) && !QFile::exists(paths[0]));
    QVERIFY(QFile::exists(paths[2]));
    undo->click();
    QVERIFY(QFile::exists(paths[0]) && QFile::exists(paths[1]));
    QVERIFY(undo->isHidden());
    page.findChild<QPushButton*>("renameClear")->click();
    QVERIFY(zone->isVisible());
}

void TestUi::phantomPage()
{
    QTemporaryDir dir;
    QImage light(80, 60, QImage::Format_RGB32), dark(80, 60, QImage::Format_RGB32);
    light.fill(Qt::white);
    dark.fill(QColor(40, 40, 40));
    QVERIFY(light.save(dir.filePath("light.png")) && dark.save(dir.filePath("dark.png")));
    phantom::PhantomTankPage page;
    showHidden(page);
    auto* generate = page.findChild<ElaPushButton*>("phantomGenerate");
    auto* save = page.findChild<ElaPushButton*>("phantomSave");
    auto* copy = page.findChild<QPushButton*>("phantomCopy");
    auto* hidden = page.findChild<QPushButton*>("phantomHidden");
    auto* slider = page.findChild<ElaSlider*>("phantomWhiteMin");
    auto* background = page.findChild<ElaSlider*>("phantomBackground");
    QVERIFY(generate && save && copy && hidden && slider && background);
    QVERIFY(generate->isVisible() && !generate->isEnabled() && save->isHidden() && copy->isHidden());

    // A picture goes to the slot it is dropped on, even when the other is empty too.
    drop(&page, {dir.filePath("dark.png")}, hidden->mapTo(&page, hidden->rect().center()));
    QVERIFY(!generate->isEnabled() && !hidden->toolTip().isEmpty());
    drop(&page, {dir.filePath("light.png")});
    QVERIFY(save->isVisible() && generate->isHidden() && copy->isVisible());

    // The picture follows a changed setting without a button.
    QVERIFY(copyDone(page, copy, "Image copied to clipboard!"));
    QImage before;
    QTRY_VERIFY(!(before = QGuiApplication::clipboard()->image()).isNull());
    QCOMPARE(before.size(), QSize(80, 60));
    page.findChild<ElaSlider*>("phantomBlackMax")->setValue(60);
    page.findChild<ElaSlider*>("phantomHiddenBrightness")->setValue(30);
    QVERIFY(copyDone(page, copy, "Image copied to clipboard!"));
    QImage after;
    QTRY_VERIFY(!(after = QGuiApplication::clipboard()->image()).isNull());
    QVERIFY(after != before);
    QVERIFY(page.findChild<QPushButton*>("moreOptions")->text().contains("changed"));

    page.findChild<QPushButton*>("phantomFade")->click();
    QVERIFY(background->isVisible());
    const int start = background->value();
    QTRY_VERIFY(background->value() != start);
    page.onDeactivated();
    const int stopped = background->value();
    QTest::qWait(80);
    QCOMPARE(background->value(), stopped);
    page.findChild<QPushButton*>("phantomWhite")->click();
    QVERIFY(!background->isVisible());
}

void TestUi::densityChangesToolPages()
{
    QObject lifetime;
    theme::ThemeManager manager;
    ui::initializeTheme(&lifetime, &manager);
    const auto restore = qScopeGuard([] { ui::initializeTheme(qApp); });
    Base64Page page;
    showHidden(page);
    auto* copy = page.findChild<ElaPushButton*>("copyButton");
    int previous = 0;
    for (const auto* id : {"obsidian-workbench", "classic", "editorial-paper"}) {
        manager.setActiveTheme(id, {});
        QCoreApplication::processEvents();
        QVERIFY2(copy->height() > previous, id);
        previous = copy->height();
    }
}

void TestUi::labelsFollowThemeMode()
{
    const auto initial = eTheme->getThemeMode();
    const auto restore = qScopeGuard([initial] { eTheme->setThemeMode(initial); });
    eTheme->setThemeMode(ElaThemeType::Dark);
    MojibakePage mojibake;
    Base64Page base64;
    showHidden(mojibake, {1000, 700});
    showHidden(base64, {1000, 700});
    for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark, ElaThemeType::Light}) {
        eTheme->setThemeMode(mode);
        QTest::qWait(50);
        const auto palette = ui::activePalette();
        for (const QWidget* page : std::initializer_list<QWidget*>{&mojibake, &base64})
            for (const auto* label : page->findChildren<QLabel*>()) {
                const auto tone = label->property("tone");
                if (!tone.isValid() || tone.toInt() > static_cast<int>(ui::Tone::Secondary)) continue;
                const auto expected = tone.toInt() == static_cast<int>(ui::Tone::Primary) ? palette.textPrimary : palette.textSecondary;
                QVERIFY2(label->palette().color(QPalette::WindowText) == expected,
                         qPrintable(QString("%1: %2 instead of %3").arg(label->text(), label->palette().color(QPalette::WindowText).name(), expected.name())));
            }
    }
}

void TestUi::notesThatCannotBeSaved()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("notes.ini"));
    QVERIFY(settings.setLocale("zh_CN"));
    const auto path = dir.filePath("note_calc_pads.json");
    QVERIFY(QDir().mkpath(path));  // a folder in its place: writing fails
    notecalc::NoteCalcPage page(nullptr, &settings);
    showHidden(page, {900, 600});
    auto* status = page.findChild<QLabel*>("noteCalcStatus");
    auto* editor = page.findChild<notecalc::NoteCalcEditor*>();
    QVERIFY(status && editor && page.unfinished().isEmpty());
    editor->findChild<QPlainTextEdit*>()->setPlainText(QStringLiteral("12345 + 1"));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("没能保存")), 3000);
    QCOMPARE(page.unfinished().size(), 1);
    QVERIFY(testui::saveUiShot(&page, "notes-not-saved.png"));
    // Saved by itself once it is possible.
    QVERIFY(QDir().rmdir(path));
    QTRY_VERIFY_WITH_TIMEOUT(page.unfinished().isEmpty(), 8000);
    QVERIFY(!status->text().contains(QStringLiteral("没能保存")));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly)); QVERIFY(file.readAll().contains("12345 + 1"));
}
void TestUi::currencyWorkflow()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("app.ini"));
    QVERIFY(settings.setLocale("zh_CN"));
    const auto rates = notecalc::ExchangeRateStore::forFile(dir.filePath("note_calc_rates.json"));
    TestHttpServer server;
    server.response = R"({"result":"success","time_last_update_unix":1798156951,"base_code":"USD",
        "rates":{"USD":1,"CNY":6.6887,"EUR":0.934272,"JPY":161.95,"GBP":0.782334,"HKD":7.84,"ISK":126.9}})";
    rates->setEndpoints(QUrl(server.url()), {});

    currency::CurrencyPage page(nullptr, &settings);
    notecalc::NoteCalcPage notes(nullptr, &settings);
    showHidden(page, {640, 480});
    auto* amount = page.findChild<ElaLineEdit*>("currencyAmount");
    auto* from = page.findChild<QPushButton*>("currencyFrom");
    auto* to = page.findChild<QPushButton*>("currencyTo");
    auto* result = page.findChild<QLabel*>("currencyResult");
    auto* unitRates = page.findChild<QLabel*>("currencyUnitRates");
    auto* warning = page.findChild<QLabel*>("currencyWarning");
    auto* refresh = page.findChild<QPushButton*>("currencyRefresh");
    auto* copy = page.findChild<ElaPushButton*>("currencyCopy");
    auto* chooser = page.findChild<QWidget*>("currencyChooser");
    auto* search = page.findChild<ElaLineEdit*>("currencySearch");
    auto* list = page.findChild<QListWidget*>("currencyList");
    QVERIFY(amount && from && to && result && unitRates && warning && refresh && copy && chooser && search && list);

    // Without a download: the built-in rates, and nothing was requested.
    QCOMPARE(result->text(), QString("720.00"));
    QVERIFY(state(page).contains(QStringLiteral("内置汇率")));
    QVERIFY(warning->isHidden());
    QCOMPARE(server.requests, 0);

    // One refresh serves both pages.
    refresh->click();
    QVERIFY(!refresh->isEnabled());
    QTRY_COMPARE_WITH_TIMEOUT(result->text(), QString("668.87"), 5000);
    QVERIFY(refresh->isEnabled());
    QCOMPARE(unitRates->text(), QStringLiteral("1 USD = 6.6887 CNY  ·  1 CNY = 0.149506 USD"));
    QTRY_VERIFY_WITH_TIMEOUT(state(page).contains("2026-12-25"), 6000);
    auto* notesStatus = notes.findChild<QLabel*>("noteCalcStatus");
    QVERIFY(notesStatus);
    QTRY_VERIFY_WITH_TIMEOUT(notesStatus->text().contains("2026-12-25"), 6000);
    QVERIFY2(notesStatus->text().contains("TWD"), qPrintable(notesStatus->text()));
    QCOMPARE(server.requests, 1);

    amount->setText("1,000");
    QCOMPARE(result->text(), QString("6,688.70"));
    auto* yen = page.findChild<QLabel*>("currencyOther_JPY");
    QVERIFY(yen);
    QCOMPARE(yen->text(), QString("161,950"));
    page.findChild<QPushButton*>("currencySwap")->click();
    QVERIFY(from->text().startsWith("CNY") && to->text().startsWith("USD"));
    QCOMPARE(result->text(), QString("149.51"));

    // Search by name, by alias and by code; the keyboard is enough.
    from->click();
    QVERIFY(!chooser->isHidden());
    QVERIFY(page.rect().contains(chooser->geometry()));
    QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), QString("CNY"));
    QVERIFY(testui::saveUiShot(&page, "currency-chooser.png"));
    search->setText(QStringLiteral("冰岛"));
    QCOMPARE(list->count(), 1);
    QTest::keyClick(search, Qt::Key_Return);
    QVERIFY(chooser->isHidden() && from->text().startsWith("ISK"));
    QCOMPARE(result->text(), QString("7.88"));
    // Choosing the currency of the other side swaps them.
    to->click();
    search->setText("ISK");
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(list->item(0)).center());
    QVERIFY(from->text().startsWith("USD") && to->text().startsWith("ISK"));
    // Esc, a click elsewhere and the same button close the list and change nothing.
    from->click();
    QTest::keyClick(search, Qt::Key_Escape);
    QVERIFY(chooser->isHidden());
    from->click();
    QTest::mouseClick(amount, Qt::LeftButton);
    QVERIFY(chooser->isHidden());
    from->click();
    QTest::mouseClick(from, Qt::LeftButton);
    QVERIFY(chooser->isHidden() && from->text().startsWith("USD"));

    // A rate that did not come with the download is called what it is.
    QVERIFY(warning->isHidden());
    page.findChild<QPushButton*>("currencyAdd")->click();
    search->setText(QStringLiteral("台币"));
    QTest::keyClick(search, Qt::Key_Return);
    QVERIFY(page.findChild<QLabel*>("currencyOther_TWD"));
    QVERIFY(warning->isVisible() && warning->text().contains("TWD"));

    amount->setText("1,5");
    QCOMPARE(result->text(), QStringLiteral("—"));
    QVERIFY(!copy->isEnabled() && warning->text().contains("1,234.5"));
    amount->setText("2");
    QVERIFY(copy->isEnabled());
    QVERIFY(copyDone(page, copy, QStringLiteral("已复制到剪贴板")));
    QCOMPARE(QApplication::clipboard()->text(), QString("254 ISK"));

    // A failed refresh says so and keeps the rates.
    server.status = 500;
    refresh->click();
    QTRY_VERIFY_WITH_TIMEOUT(state(page).contains(QStringLiteral("刷新失败")), 5000);
    QCOMPARE(result->text(), QString("254"));

    currency::CurrencyPage again(nullptr, &settings);
    QVERIFY(again.findChild<QPushButton*>("currencyFrom")->text().startsWith("USD"));
    QVERIFY(again.findChild<QPushButton*>("currencyTo")->text().startsWith("ISK"));
    QVERIFY(again.findChild<QLabel*>("currencyOther_TWD"));
    QCOMPARE(again.findChild<QLabel*>("currencyResult")->text(), QString("12,690"));

    const auto previousTheme = eTheme->getThemeMode();
    const auto restoreTheme = qScopeGuard([previousTheme] { eTheme->setThemeMode(previousTheme); });
    from->click();
    // With rates of the usual service, both pages link to it, as its terms ask.
    QVERIFY(QDir(dir.path()).mkdir("usual"));
    QFile cached(dir.filePath("usual/note_calc_rates.json"));
    QVERIFY(cached.open(QIODevice::WriteOnly));
    cached.write(R"({"schemaVersion":2,"source":"open.er-api.com","ratesDate":"2026-12-25","updatedAtIso":"2026-12-25T09:00:00Z",
        "rates":{"USD":1,"CNY":6.6887,"EUR":0.934272,"JPY":161.95,"GBP":0.782334,"HKD":7.84}})");
    cached.close();
    AppSettings usual(dir.filePath("usual/app.ini"));
    QVERIFY(usual.setLocale("zh_CN"));
    currency::CurrencyPage linked(nullptr, &usual);
    notecalc::NoteCalcPage linkedNotes(nullptr, &usual);
    showHidden(linked, {580, 440});
    showHidden(linkedNotes, {580, 440});
    QCOMPARE(state(linked), QStringLiteral("2026-12-25 的每日汇率"));
    for (const auto* source : {linked.findChild<QLabel*>("currencySource"), linkedNotes.findChild<QLabel*>("noteCalcRatesSource")}) {
        QVERIFY(source && source->isVisible() && source->openExternalLinks());
        QCOMPARE(source->textFormat(), Qt::RichText);
        QVERIFY(source->text().contains("href=\"https://www.exchangerate-api.com\""));
    }
    for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark}) {
        eTheme->setThemeMode(mode);
        QCoreApplication::processEvents();
        QVERIFY(testui::saveUiShot(&page, mode == ElaThemeType::Light ? "currency-light.png" : "currency-dark.png"));
        QVERIFY(testui::saveUiShot(&linkedNotes, mode == ElaThemeType::Light ? "notes-light.png" : "notes-dark.png"));
        QVERIFY(testui::saveUiShot(&linked, mode == ElaThemeType::Light ? "linked-light.png" : "linked-dark.png"));
    }
}
