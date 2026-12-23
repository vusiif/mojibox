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
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include <thread>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <ElaTheme.h>

#include "Base64Page.h"
#include "MojibakePage.h"
#include "PhantomTankPage.h"
#include "RenamePage.h"
#include "UiTheme.h"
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
