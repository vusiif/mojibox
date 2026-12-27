// Manual: renders every page of the real main window to PNG, at several window
// sizes and in both themes, and lists simple layout problems it can measure.
// Usage: UiGallery [output-dir] [--themes | --pages id,id]   (default: ui-gallery)
//        UiGallery --readme output-dir   (the pictures in the READMEs)
// The app keeps its settings in the registry (QSettings("Toolbox", "Toolbox")),
// and switching themes or closing the window writes there. The tool snapshots
// those settings first and puts them back on exit, so the user's own theme,
// window geometry and last page are unchanged.
#include "Application.h"
#include "MainWindow.h"
#include "HomeToolCard.h"
#include "LazyToolPage.h"
#include "UiTheme.h"
#include "theme/ThemeManager.h"
#include "services/AppSettings.h"
#include <ElaTheme.h>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QBuffer>
#include <QComboBox>
#include "tool/ToolPage.h"
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QMenu>
#include <QPdfWriter>
#include <QPushButton>
#include <QStackedWidget>
#include <QStringConverter>
#include <QScrollBar>
#include <QSettings>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>

namespace {
void settle(const int ms)
{
    QElapsedTimer timer; timer.start();
    while (timer.elapsed() < ms) { QCoreApplication::processEvents(QEventLoop::AllEvents, 20); QThread::msleep(5); }
}
QString describe(const QWidget* widget)
{
    QString name = widget->metaObject()->className();
    if (!widget->objectName().isEmpty()) name += "#" + widget->objectName();
    return name;
}
// Problems visible without judging taste: horizontal scrolling, text wider than
// its widget, viewport right-edge clipping, and chrome/page overflow outside window.
QJsonArray inspect(QWidget* window, QWidget* page)
{
    QJsonArray issues;
    const auto add = [&issues](const QString& kind, const QWidget* widget, const QString& detail) {
        issues.append(QJsonObject{{"kind", kind}, {"widget", describe(widget)}, {"detail", detail}});
    };
    const auto inspectSubtree = [&](QWidget* root, const bool checkViewportChildren) {
        for (auto* area : root->findChildren<QAbstractScrollArea*>()) {
            if (!area->isVisibleTo(window)) continue;
            if (area->horizontalScrollBar()->isVisible())
                add("horizontal-scroll", area, QString("content %1 > view %2")
                    .arg(area->horizontalScrollBar()->maximum() + area->viewport()->width())
                    .arg(area->viewport()->width()));
            if (!checkViewportChildren || qobject_cast<QAbstractItemView*>(area)) continue;
            const QRect vp = area->viewport()->rect();
            for (auto* child : area->viewport()->findChildren<QWidget*>()) {
                if (!child->isVisibleTo(area->viewport()) || child->width() <= 0 || child->height() <= 0) continue;
                const QString obj = child->objectName();
                const bool isCardOrHero = obj.startsWith(QLatin1String("themeCard_"))
                    || obj == QLatin1String("homeBentoHero")
                    || child->property("tbCard").toBool()
                    || child->property("tbThemeCard").toBool();
                const bool isControl = qobject_cast<QAbstractButton*>(child)
                    || qobject_cast<QComboBox*>(child)
                    || qobject_cast<QLineEdit*>(child)
                    || qobject_cast<QPlainTextEdit*>(child);
                if (!isCardOrHero && !isControl) continue;
                const QRect r(child->mapTo(area->viewport(), QPoint(0, 0)), child->size());
                if (r.right() > vp.right() + 1)
                    add("clipped-in-viewport", child, QString("right %1 > view %2").arg(r.right()).arg(vp.right()));
            }
        }
        for (auto* label : root->findChildren<QLabel*>()) {
            if (!label->isVisibleTo(window) || label->wordWrap() || label->text().isEmpty() || label->textFormat() == Qt::RichText) continue;
            const int need = label->fontMetrics().horizontalAdvance(label->text().split('\n').first());
            if (need > label->contentsRect().width() + 1)
                add("clipped-label", label, QString("\"%1\" needs %2 px, has %3").arg(label->text().left(40)).arg(need).arg(label->contentsRect().width()));
        }
        for (auto* button : root->findChildren<QAbstractButton*>()) {
            if (!button->isVisibleTo(window) || button->text().isEmpty()) continue;
            // Avoid false positives on compact icon/digit Ela buttons whose sizeHint() is inflated.
            const bool isElaBtn = button->inherits("ElaPushButton") || button->inherits("ElaIconButton");
            if (isElaBtn) {
                const int textNeed = button->fontMetrics().horizontalAdvance(button->text());
                const int iconPad = button->icon().isNull() ? 0 : (button->iconSize().width() + 6);
                if (textNeed + iconPad + 12 <= button->width() + 1) continue;
            }
            if (button->sizeHint().width() > button->width() + 1)
                add("clipped-button", button, QString("\"%1\" wants %2 px, has %3").arg(button->text().left(40)).arg(button->sizeHint().width()).arg(button->width()));
        }
        const QRect bounds = window->rect();
        for (auto* child : root->findChildren<QWidget*>()) {
            if (!child->isVisibleTo(window) || child->width() <= 0) continue;
            // Inside a scroll area being cut off vertically is expected; viewport clipping is checked above.
            bool scrolled = false;
            for (auto* p = child->parentWidget(); p && p != root; p = p->parentWidget())
                if (qobject_cast<QAbstractScrollArea*>(p) || p->objectName() == "qt_scrollarea_viewport") { scrolled = true; break; }
            if (scrolled) continue;
            const QRect r(child->mapTo(window, QPoint(0, 0)), child->size());
            if (r.right() > bounds.right() + 1 || r.bottom() > bounds.bottom() + 1)
                add("outside-window", child, QString("%1,%2 %3x%4 in %5x%6").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()).arg(bounds.width()).arg(bounds.height()));
        }
    };

    inspectSubtree(page, true);
    // Text colours must belong to the current theme and mode.
    const auto palette = ui::activePalette();
    for (auto* label : page->findChildren<QLabel*>()) {
        const auto tone = label->property("tone");
        if (!tone.isValid() || !label->isVisibleTo(window) || !label->styleSheet().isEmpty()) continue;
        const QColor expected[]{palette.textPrimary, palette.textSecondary, palette.success, palette.danger};
        const auto actual = label->palette().color(QPalette::WindowText);
        if (actual != expected[tone.toInt()])
            add("stale-label-colour", label, QString("%1 instead of %2: %3").arg(actual.name(), expected[tone.toInt()].name(), label->text().left(20)));
    }
    // A widget whose painting stays switched off looks empty.
    for (auto* child : page->findChildren<QWidget*>())
        if (child->isVisibleTo(window) && child->testAttribute(Qt::WA_ForceUpdatesDisabled)) add("not-painted", child, {});
    // Parts laid out for an earlier size cut their content off.
    for (auto* part : page->findChildren<QWidget*>()) {
        if (!part->layout() || !part->isVisibleTo(window)) continue;
        auto need = part->layout()->totalMinimumSize();
        // Wrapped text needs less height the wider it is.
        if (part->layout()->hasHeightForWidth()) need.setHeight(qMin(need.height(), part->layout()->minimumHeightForWidth(part->width())));
        // The thicker border of a selected card takes up to 2 px.
        if (need.height() > part->height() + 2 || need.width() > part->width() + 2)
            add("squeezed", part, QString("needs %1x%2, has %3x%4").arg(need.width()).arg(need.height()).arg(part->width()).arg(part->height()));
    }
    // One main button, in view without scrolling.
    QList<QWidget*> mains;
    for (auto* button : page->findChildren<QAbstractButton*>())
        if (button->property("tbPrimaryBound").toBool() && button->isVisibleTo(window)) mains << button;
    if (mains.size() > 1) add("several-main-buttons", page, QString::number(mains.size()));
    for (auto* button : mains)
        if (!window->rect().contains(QRect(button->mapTo(window, QPoint()), button->size())) || button->visibleRegion().boundingRect() != button->rect())
            add("main-button-off-screen", button, {});

    // Also inspect visible outer shell chrome widgets.
    for (const char* chromeName : {"shellTopNavBar", "shellRailDrawer", "shellWorkbenchSidebar", "shellTopBar", "shellStatusBar"}) {
        auto* chrome = window->findChild<QWidget*>(QString::fromLatin1(chromeName));
        if (!chrome || !chrome->isVisibleTo(window) || page->isAncestorOf(chrome)) continue;
        const QRect bounds = window->rect();
        const QRect cr(chrome->mapTo(window, QPoint(0, 0)), chrome->size());
        if (cr.right() > bounds.right() + 1 || cr.bottom() > bounds.bottom() + 1)
            add("outside-window", chrome, QString("%1,%2 %3x%4 in %5x%6").arg(cr.x()).arg(cr.y()).arg(cr.width()).arg(cr.height()).arg(bounds.width()).arg(bounds.height()));
        inspectSubtree(chrome, false);
    }
    return issues;
}

// How many tools the home page offers without scrolling.
int toolsInView(const QWidget* page)
{
    QSet<QString> ids;
    for (const auto* card : page->findChildren<HomeToolCard*>())
        if (card->isVisible() && card->visibleRegion().boundingRect() == card->rect()) ids << card->toolId();
    return static_cast<int>(ids.size());
}

// Puts example content into the pages that --pages can fill.
void fillExample(QWidget* page, const QString& id, const QDir& out)
{
    const auto dropOn = [page](const QStringList& paths) {
        QMimeData mime;
        QList<QUrl> urls;
        for (const auto& path : paths) urls << QUrl::fromLocalFile(path);
        mime.setUrls(urls);
        QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &enter);
        QDropEvent event(QPointF(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page, &event);
    };
    out.mkpath("example");
    const QDir files(out.absoluteFilePath("example"));
    if (id == "encoding.mojibake") {
        const auto lost = [](const QString& text) {
            QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
            return QString(utf8(gbk(text)));
        };
        const auto write = [&files](const QString& name, const QByteArray& bytes) {
            files.mkpath(QFileInfo(name).path());
            if (QFile file(files.filePath(name)); file.open(QIODevice::WriteOnly)) file.write(bytes);
        };
        const auto damaged = lost(QStringLiteral("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯，老板娘正在收拾柜台。"));
        if (auto* input = page->findChild<QPlainTextEdit*>("mojibakeInput")) input->setPlainText(damaged);
        if (auto* analyze = page->findChild<QPushButton*>("mojibakeAnalyze")) analyze->click();
        write("damaged.txt", damaged.toUtf8());
        write("mixed/浣犲ソ/浣犲ソ.txt", QByteArray("body"));
        write("mixed/notes.txt", QStringLiteral("浣犲ソ锛屼笘鐣�").toUtf8());
        const auto dropInto = [page](const char* child, const QString& path) {
            auto* tree = page->findChild<QWidget*>(child);
            auto* sources = page->findChild<QStackedWidget*>("mojibakeSources");
            if (!tree || !sources) return;
            QMimeData mime; mime.setUrls({QUrl::fromLocalFile(path)});
            for (int i = 0; i < sources->count(); ++i) {
                if (!sources->widget(i)->isAncestorOf(tree)) continue;
                QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(sources->widget(i), &enter);
                QDropEvent event(QPointF(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(sources->widget(i), &event);
            }
        };
        dropInto("fileRecoveryPreview", files.filePath("damaged.txt"));
        dropInto("batchTree", files.filePath("mixed"));
        dropInto("filenameTree", files.filePath("mixed"));
        settle(2500);
    } else if (id == "text.case_converter") {
        if (auto* input = page->findChild<QPlainTextEdit*>("caseInputText")) input->setPlainText("Hello World example");
    } else if (id == "utility.currency") {
        if (auto* amount = page->findChild<QLineEdit*>("currencyAmount")) amount->setText("1234.5");
    } else if (id == "encoding.base64") {
        if (auto* input = page->findChild<QPlainTextEdit*>("inputText")) input->setPlainText(QStringLiteral("你好，Toolbox！"));
    } else if (id == "dev.tree") {
        for (const auto* name : {"src/main.cpp", "src/ui/Page.cpp", "docs/readme.md", "notes.txt"}) {
            files.mkpath("project/" + QFileInfo(name).path());
            QFile file(files.filePath(QString("project/") + name));
            if (!file.open(QIODevice::WriteOnly)) return;
            file.write(QByteArray(1500, 'x'));
        }
        dropOn({files.filePath("project")});
        settle(500);
    } else if (id == "image.pdf_extractor" || id == "image.carrier" || id == "security.vault") {
        QImage image(400, 280, QImage::Format_RGB32);
        image.fill(QColor(75, 120, 165));
        const auto picture = files.filePath("cover.png");
        image.save(picture);
        const auto note = files.filePath("attachment.zip");
        if (QFile file(note); file.open(QIODevice::WriteOnly)) file.write("PK\x03\x04 example");
        if (id == "image.pdf_extractor") {
            const auto path = files.filePath("pictures.pdf");
            {
                QPdfWriter pdf(path);
                pdf.setResolution(72);
                QPainter painter(&pdf);
                for (int i = 0; i < 6; ++i) {
                    image.fill(QColor::fromHsv(i * 55, 120, 200));
                    painter.drawImage(QRect(16 + 130 * (i % 3), 16 + 130 * (i / 3), 120, 84), image);
                }
            }
            dropOn({path});
            settle(1500);
        } else if (id == "image.carrier") {
            dropOn({picture, note});
        } else {
            dropOn({picture});
            if (auto* random = page->findChild<QPushButton*>("vaultRandomPassword")) random->click();
        }
    } else if (id == "text.delimiter_checker") {
        if (auto* examples = page->findChild<QPushButton*>("delimiterExamples")) examples->menu()->actions().at(1)->trigger();
    } else if (id == "text.style_converter") {
        if (auto* input = page->findChild<QPlainTextEdit*>("textStyleInput")) input->setPlainText(QStringLiteral("今天天气很好，我们一起去公园散步吧。"));
        if (auto* more = page->findChild<QPushButton*>("moreOptions")) more->setChecked(true);
        if (auto* rules = page->findChild<QAbstractButton*>("textStyleUseCustomRules")) rules->setChecked(true);
        if (auto* convert = page->findChild<QPushButton*>("textStyleConvert")) convert->click();
        settle(600);
    } else if (id == "speech.voice_designer") {
        if (auto* description = page->findChild<QPlainTextEdit*>("voiceDescription")) description->setPlainText(QStringLiteral("温暖、低沉的成年声音，语速舒缓。"));
        if (auto* preview = page->findChild<QPlainTextEdit*>("voicePreviewText")) preview->setPlainText(QStringLiteral("欢迎使用 Toolbox。"));
    } else if (id == "utility.theme_studio") {
        if (auto* colors = page->findChild<QPushButton*>("studioTabColors")) colors->click();
    } else if (id == "dev.regex") {
        if (auto* add = page->findChild<QPushButton*>("regexAddBlock")) { add->click(); add->click(); }
        if (auto* left = page->findChild<QLineEdit*>("regexLeft")) left->setText("[");
        if (auto* right = page->findChild<QLineEdit*>("regexRight")) right->setText("]");
    } else if (id == "utility.batch_rename") {
        QStringList paths;
        for (const auto* name : {"IMG_0412.jpg", "IMG_0413.jpg", "IMG_0414.jpg", "截图 2026-12-20.png", "notes.txt"}) {
            paths << files.filePath(QString::fromUtf8(name));
            QFile file(paths.last());
            if (!file.open(QIODevice::WriteOnly)) return;
        }
        dropOn(paths);
        if (auto* find = page->findChild<QLineEdit*>("renameFind")) find->setText("IMG_");
        if (auto* replace = page->findChild<QLineEdit*>("renameReplace")) replace->setText(QStringLiteral("旅行-"));
    } else if (id == "image.exif") {
        // A small JPEG with a made-up camera, date and place.
        static const auto metadata = QByteArray::fromHex(
            "ffe101a245786966000049492a000800000006000f0102000600000056000000100102000d0000005c000000310102000f0000006a00000032010200"
            "140000007a00000069870400010000008e0000002588040001000000200100000000000043616e6f6e0043616e6f6e20454f532052360000546f6f6c"
            "626f782073616d706c650000323032363a31323a32342031303a32303a33300006009a82050001000000dc0000009d82050001000000e40000002788"
            "030001000000c80000000390020014000000ec0000000a920500010000000001000034a4020017000000080100000000000001000000fa0000001c00"
            "00000a000000323032363a31323a32302031363a30353a3030003200000001000000524632342d3130356d6d204634204c2049532055534d00000500"
            "01000200020000004e00000002000500030000006201000003000200020000004500000004000500030000007a010000060005000100000092010000"
            "00000000270000000100000036000000010000000f00000001000000740000000100000018000000010000001a000000010000002c00000001000000");
        QImage image(400, 280, QImage::Format_RGB32);
        image.fill(QColor(75, 120, 165));
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "JPG");
        jpeg.insert(2, metadata);
        QStringList paths;
        for (const auto* name : {"IMG_0412.jpg", "IMG_0413.jpg"}) {
            paths << files.filePath(name);
            if (QFile file(paths.last()); file.open(QIODevice::WriteOnly)) file.write(jpeg);
        }
        dropOn(paths);
        if (auto* single = page->findChild<QPushButton*>("exifSingleMode")) single->click();
        dropOn({paths.first()});
    } else if (id == "image.obfuscation" || id == "image.cutout" || id == "image.character_art") {
        QImage image(480, 320, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(67, 142, 219));
        painter.drawEllipse(QPoint(200, 160), 110, 110);
        painter.setBrush(QColor(217, 120, 40));
        painter.drawRect(260, 150, 150, 120);
        painter.end();
        const auto path = files.filePath("shapes.png");
        image.save(path);
        dropOn({path});
        settle(400);
        for (const auto* name : {"obfuscationRun", "artGenerate"})
            if (auto* run = page->findChild<QPushButton*>(name)) run->click();
        settle(600);
    } else if (id == "image.phantom_tank" || id == "image.prism_tank") {
        QStringList paths;
        for (const bool dark : {false, true}) {
            QImage image(400, 280, QImage::Format_RGB32);
            image.fill(dark ? QColor(16, 16, 16) : QColor(207, 216, 226));
            QPainter painter(&image);
            painter.setPen(Qt::NoPen);
            painter.setBrush(dark ? QColor(238, 238, 238) : QColor(75, 90, 105));
            if (dark) painter.drawEllipse(QPoint(200, 140), 90, 90);
            else painter.drawPolygon(QPolygon({{40, 280}, {200, 60}, {360, 280}}));
            painter.end();
            paths << files.filePath(dark ? "dark.png" : "light.png");
            image.save(paths.last());
        }
        dropOn(paths);
        // Unfolded, the settings are the tallest part of this page.
        if (auto* more = page->findChild<QPushButton*>("moreOptions")) more->setChecked(true);
    }
}
}

// The pictures in the READMEs, in both languages and themes. They use fresh settings,
// so nothing of the user's own (theme, pinned and recent tools) is read, shown or changed.
int readmePictures(int argc, char* argv[], const QString& outPath)
{
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    Application app(argc, argv, dir.filePath("readme.ini"), true);
    auto* window = app.window();
    window->resize(1000, 600);
    window->show();
    QDir out(outPath);
    out.mkpath(".");
    for (const QString locale : {"en", "zh_CN"}) {
        if (!app.settings()->setLocale(locale)) return 1;
        window->navigation(window->pageKey("encoding.mojibake"));
        settle(600);
        auto* page = window->findChild<LazyToolPage*>("encoding.mojibake");
        auto* input = page ? page->findChild<QPlainTextEdit*>("mojibakeInput") : nullptr;
        auto* analyze = page ? page->findChild<QPushButton*>("mojibakeAnalyze") : nullptr;
        if (!input || !analyze) { qCritical("UiGallery: the mojibake page has changed"); return 1; }
        // UTF-8 text that was read as Windows-1252, and as GBK.
        input->setPlainText(locale == "en" ? QStringLiteral("The cafÃ© in ZÃ¼rich serves crÃ¨me brÃ»lÃ©e.")
                                           : QStringLiteral("鎷鹃仐锛氭崱鍥為仐澶辩殑鏂囧瓧"));
        analyze->click();
        settle(2500);
        for (const QString id : {"encoding.mojibake", "home"}) {
            window->navigation(window->pageKey(id));
            for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark}) {
                eTheme->setThemeMode(mode);
                settle(900);
                const auto file = QString("%1-%2-%3.png").arg(id == "home" ? "home" : "repair", locale == "en" ? "en" : "zh",
                                                               mode == ElaThemeType::Light ? "light" : "dark");
                if (!window->grab().save(out.filePath(file))) return 1;
            }
        }
    }
    window->close();
    return 0;
}

int main(int argc, char* argv[])
{
    if (argc == 3 && qstrcmp(argv[1], "--readme") == 0) return readmePictures(argc, argv, QString::fromLocal8Bit(argv[2]));
    // The copy stays in the registry until the end, so the next run can undo a crash of this one.
    const auto copyAll = [](const QString& from, const QString& to) {
        const QSettings source("Toolbox", from);
        QSettings target("Toolbox", to);
        target.clear();
        for (const auto& key : source.allKeys()) target.setValue(key, source.value(key));
        target.sync();
        return target.status() == QSettings::NoError;
    };
    const QString live = "Toolbox", backup = "UiGalleryBackup";
    const auto finished = [&backup] { return QSettings("Toolbox", backup).allKeys().isEmpty(); };
    if (!finished()) { qWarning("UiGallery: restoring the settings from before a crash"); copyAll(backup, live); }
    else if (!copyAll(live, backup)) { qCritical("UiGallery: cannot save the settings"); return 1; }
    const auto restore = qScopeGuard([&] { if (!finished() && copyAll(backup, live)) QSettings("Toolbox", backup).clear(); });
    Application app(argc, argv);
    const auto args = QCoreApplication::arguments();
    const bool themesMode = args.contains(QStringLiteral("--themes"));
    QString outPath = QStringLiteral("ui-gallery");
    for (int i = 1; i < args.size(); ++i) {
        if (!args.at(i).startsWith(QLatin1String("--"))) {
            outPath = args.at(i);
            break;
        }
    }
    QDir out(outPath);
    out.mkpath(".");
    MainWindow* window = nullptr;
    for (auto* widget : QApplication::topLevelWidgets()) if ((window = qobject_cast<MainWindow*>(widget))) break;
    if (!window) { qCritical("UiGallery: main window not found"); return 1; }
    window->hide();
    window->setAttribute(Qt::WA_DontShowOnScreen);
    window->show();

    if (themesMode) {
        auto* mgr = ui::themeManager();
        if (!mgr) { qCritical("UiGallery: ThemeManager not found"); return 1; }
        const QStringList themeIds{
            QStringLiteral("classic"),
            QStringLiteral("obsidian-workbench"),
            QStringLiteral("editorial-paper"),
            QStringLiteral("braun-instrument"),
            QStringLiteral("zenith-inset")
        };
        const QStringList pages{QStringLiteral("home"), QStringLiteral("settings")};
        const QList<QSize> sizes{{1000, 700}, {640, 480}, {1400, 900}};
        QJsonArray report;
        for (const QString& tid : themeIds) {
            mgr->setActiveTheme(tid, {});
            settle(200);
            for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark}) {
                eTheme->setThemeMode(mode);
                settle(320);
                const QString modeStr = mode == ElaThemeType::Light ? QStringLiteral("light") : QStringLiteral("dark");
                for (const auto& size : sizes) {
                    window->resize(size);
                    settle(160);
                    for (const QString& pid : pages) {
                        window->navigation(window->pageKey(pid));
                        settle(550);  // Ela's selection marker moves for up to half a second
                        const QString file = QStringLiteral("%1-%2-%3x%4-%5.png")
                            .arg(tid, modeStr).arg(size.width()).arg(size.height()).arg(pid);
                        window->grab().save(out.filePath(file));
                        QWidget* page = nullptr;
                        for (auto* candidate : window->findChildren<QWidget*>()) {
                            if (candidate->property("ElaPageKey").toString() == window->pageKey(pid)) {
                                page = candidate;
                                break;
                            }
                        }
                        report.append(QJsonObject{
                            {"themeId", tid},
                            {"mode", modeStr},
                            {"size", QStringLiteral("%1x%2").arg(size.width()).arg(size.height())},
                            {"page", pid},
                            {"file", file},
                            {"toolsInView", page ? toolsInView(page) : 0},
                            {"issues", page ? inspect(window, page) : QJsonArray{}}
                        });
                    }
                }
            }
        }
        QFile json(out.filePath("themes-report.json"));
        if (!json.open(QIODevice::WriteOnly)) return 1;
        json.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
        window->close();
        return 0;
    }
    // --pages a,b renders only those pages, empty and with example content, in every theme.
    if (const auto at = args.indexOf(QStringLiteral("--pages")); at > 0 && at + 1 < args.size()) {
        auto* mgr = ui::themeManager();
        if (!mgr) return 1;
        QJsonArray report;
        for (const bool filled : {false, true}) for (const QString& tid : {QStringLiteral("classic"), QStringLiteral("obsidian-workbench"), QStringLiteral("editorial-paper"), QStringLiteral("braun-instrument"), QStringLiteral("zenith-inset")}) {
            if (!filled && tid != "classic") continue;
            mgr->setActiveTheme(tid, {});
            for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark}) {
                eTheme->setThemeMode(mode);
                settle(300);
                for (const auto& size : {QSize(1000, 700), QSize(640, 480), QSize(1400, 900)}) {
                    window->resize(size);
                    for (const auto& id : args.at(at + 1).split(',')) {
                        window->navigation(window->pageKey(id));
                        settle(180);
                        auto* page = window->findChild<LazyToolPage*>(id);
                        if (!page || !page->page()) { qCritical("UiGallery: no such page"); return 1; }
                        if (filled && !page->property("filled").toBool()) { fillExample(page->page(), id, out); page->setProperty("filled", true); settle(150); }
                        // One picture for every mode of the page.
                        const auto* switcher = page->findChild<QWidget*>("toolModes");
                        const auto modes = switcher ? switcher->findChildren<QPushButton*>() : QList<QPushButton*>();
                        for (qsizetype part = 0; part < qMax(qsizetype(1), modes.size()); ++part) {
                            if (!modes.isEmpty()) { modes[part]->setChecked(true); settle(300);  /* the old mode fades out */ }
                            const auto file = QString("%1-%2-%3x%4-%5-%6%7.png").arg(filled ? "filled" : "empty", tid).arg(size.width()).arg(size.height())
                                .arg(mode == ElaThemeType::Light ? "light" : "dark", id, part > 0 ? QString("-%1").arg(part + 1) : QString());
                            window->grab().save(out.filePath(file));
                            report.append(QJsonObject{{"file", file}, {"issues", inspect(window, page)}});
                        }
                    }
                }
            }
        }
        QFile json(out.filePath("report.json"));
        if (!json.open(QIODevice::WriteOnly)) return 1;
        json.write(QJsonDocument(report).toJson());
        window->close();
        return 0;
    }
    QStringList ids{"home"};
    for (const auto* page : window->findChildren<LazyToolPage*>()) ids << page->objectName();
    ids << "settings";
    const QList<QSize> sizes{{1000, 700}, {640, 480}, {1400, 900}};
    QJsonArray report;
    for (const auto mode : {ElaThemeType::Light, ElaThemeType::Dark}) {
        eTheme->setThemeMode(mode);
        settle(400);
        const QString theme = mode == ElaThemeType::Light ? "light" : "dark";
        for (const auto& size : sizes) {
            window->resize(size);
            settle(200);
            for (const auto& id : ids) {
                window->navigation(window->pageKey(id));
                settle(250);
                const auto file = QString("%1-%2x%3-%4.png").arg(theme).arg(size.width()).arg(size.height()).arg(id);
                window->grab().save(out.filePath(file));
                QWidget* page = nullptr;
                for (auto* candidate : window->findChildren<QWidget*>(id)) if (candidate->isVisibleTo(window)) { page = candidate; break; }
                if (!page) for (auto* candidate : window->findChildren<QWidget*>()) if (candidate->property("ElaPageKey").toString() == window->pageKey(id)) { page = candidate; break; }
                report.append(QJsonObject{{"theme", theme}, {"size", QString("%1x%2").arg(size.width()).arg(size.height())},
                                          {"page", id}, {"file", file}, {"issues", page ? inspect(window, page) : QJsonArray{}}});
            }
        }
    }
    QFile json(out.filePath("report.json"));
    if (!json.open(QIODevice::WriteOnly)) return 1;
    json.write(QJsonDocument(report).toJson());
    window->close();
    return 0;
}
