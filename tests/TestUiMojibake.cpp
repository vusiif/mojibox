#include "TestUi.h"

#include <QScrollBar>
#include <QAbstractItemView>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QPushButton>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>
#include <QTest>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaTheme.h>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QCheckBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QSet>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScopeGuard>
#include <QStackedWidget>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>

#include "TestHttpServer.h"
#include "MainWindow.h"
#include "RepairHistory.h"
#include <functional>
#include "LazyToolPage.h"
#include <memory>
#include "SettingsPage.h"
#include "ToolFrame.h"
#include "MojibakePage.h"
#include "RecoveryWorkspace.h"
#include "TextFileRecoveryPage.h"
#include "WrapLayout.h"
#include "BatchFileRecoveryPage.h"
#include "ByteEncodingAnalyzer.h"
#include "MojibakeAi.h"
#include <QComboBox>
#include <QDesktopServices>
#include <QLineEdit>
#include <QUrl>
#include "FoundSourceDialog.h"
#include "FilenameRecoveryPage.h"
#include "ZipArchiveRecoveryPage.h"
#include "ClipboardSourcePage.h"
#include "DiagnosticReportWidget.h"
#include "services/AppSettings.h"
#include "tool/ToolRegistry.h"
#include "navigation/NavigationManager.h"

namespace {
// The AI settings are folded away until they are asked for.
void openAiOptions(const QWidget& page, const QString& prefix)
{
    auto* options = page.findChild<QWidget*>(prefix + "AiOptions");
    QVERIFY(options);
    auto* box = static_cast<ui::MoreOptions*>(options)->box();
    static_cast<ui::MoreOptions*>(options)->setExpanded(true);
    QTRY_VERIFY(box->isVisible());  // it is there only while open
    QTest::qWait(250);
}
// The main buttons on show: there must never be more than one.
QStringList mainButtons(const QWidget& page)
{
    QStringList names;
    for (const auto* button : page.findChildren<ElaPushButton*>())
        if (button->isVisible() && button->property("tbPrimaryBound").toBool()) names << button->objectName();
    return names;
}
}

void TestUi::mojibakeWorkflow()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("mojibake.ini"));
    QVERIFY(settings.setLocale("en"));
    settings.setLastPage("encoding.mojibake");
    ToolRegistry tools;
    ToolDescriptor descriptor;
    descriptor.id = "encoding.mojibake"; descriptor.name = "Mojibake Repair";
    descriptor.factory = [](QWidget* parent) { return new MojibakePage(parent); };
    QVERIFY(tools.registerTool(descriptor));
    NavigationManager config;
    QVERIFY(config.addGroup({.id = "encoding", .name = "Text and Encoding", .order = 10}));
    QVERIFY(config.addItem({.toolId = descriptor.id, .groupId = "encoding", .order = 20}));
    MainWindow window(settings, tools, config);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show(); QTest::qWait(50);
    auto* input = window.findChild<ElaPlainTextEdit*>("mojibakeInput");
    auto* output = window.findChild<ElaPlainTextEdit*>("mojibakeOutput");
    auto* process = window.findChild<ElaPlainTextEdit*>("mojibakeProcess");
    auto* analyze = window.findChild<QPushButton*>("mojibakeAnalyze");
    QVERIFY(input && output && process && analyze);
    auto* textPage = window.findChild<MojibakePage*>();
    auto* sourceLine = window.findChild<QWidget*>("mojibakeSourceLine");
    QVERIFY(input->isVisible() && !output->isVisible() && !sourceLine->isVisible());
    QCOMPARE(mainButtons(*textPage), QStringList("mojibakeAnalyze"));
    input->setPlainText(QString::fromUtf8("ä½ å¥½"));
    analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(output->toPlainText(), QString::fromUtf8("你好"));
    // The result takes the room of the input, which shrinks to one line.
    QVERIFY(!input->isVisible() && output->isVisible() && sourceLine->isVisible());
    QCOMPARE(mainButtons(*textPage), QStringList("mojibakeCopy"));
    // Looking at the input again loses nothing.
    window.findChild<QPushButton*>("mojibakeEdit")->click();
    QVERIFY(input->isVisible() && !output->isVisible());
    QCOMPARE(mainButtons(*textPage), QStringList("mojibakeBack"));
    window.findChild<QPushButton*>("mojibakeBack")->click();
    QVERIFY(!input->isVisible() && output->isVisible());
    QVERIFY(process->toPlainText().contains("UTF-8"));
    QVERIFY(process->toPlainText().contains("Yes"));
    auto* first = window.findChild<QPushButton*>("mojibakeCandidate1");
    auto* second = window.findChild<QPushButton*>("mojibakeCandidate2");
    QVERIFY(first && second && first->isChecked() && second->isEnabled());
    second->click();
    QVERIFY(second->isChecked() && !first->isChecked());
    QVERIFY(output->toPlainText() != QString::fromUtf8("你好"));
    // Capture copies instead of using the system clipboard, which clipboard
    // managers and IMEs can hold open (CLIPBRD_E_CANT_OPEN).
    QString copied;
    window.findChild<MojibakePage*>()->setClipboardWriter([&copied](const QString& text) { copied = text; return true; });
    window.findChild<QPushButton*>("mojibakeCopy")->click();
    const auto alternative = copied;
    first->click();
    QVERIFY(first->isChecked() && !second->isChecked());
    QCOMPARE(output->toPlainText(), QString::fromUtf8("你好"));
    window.findChild<QPushButton*>("mojibakeCopy")->click();
    QCOMPARE(copied, QString::fromUtf8("你好"));
    QVERIFY(alternative != copied);
    QVERIFY(settings.setLocale("zh_CN"));
    QCoreApplication::processEvents();
    QCOMPARE(window.getNavigationNodeTitle(window.pageKey(descriptor.id)), QString::fromUtf8("乱码恢复"));
    QCOMPARE(analyze->text(), QString::fromUtf8("智能分析"));
    QCOMPARE(output->toPlainText(), QString::fromUtf8("你好"));
    input->setPlainText("normal text");
    QCOMPARE(mainButtons(*textPage), QStringList("mojibakeAnalyze"));
    QVERIFY(output->toPlainText().isEmpty());
    for (int i = 1; i <= 5; ++i) {
        auto* b = window.findChild<QPushButton*>(QString("mojibakeCandidate%1").arg(i));
        QVERIFY(b && !b->isEnabled() && !b->isChecked());
    }
    analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(output->toPlainText(), QString("normal text"));
    QVERIFY(testui::saveUiShot(&window, "mojibake-normal.png"));
    input->setPlainText(QString::fromUtf8("浣犲ソ"));
    analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(output->toPlainText(), QString::fromUtf8("你好"));
    window.findChild<QPushButton*>("mojibakeDetails")->click();
    QCoreApplication::processEvents();
    QVERIFY(testui::saveUiShot(&window, "mojibake-repair.png"));
    input->setPlainText(QString::fromUtf8("璇峰皬缁勮礋璐ｄ汉鍦ㄧ兢鍐呮眹鎶ュ綋鍓嶉」鐩繘搴︿互鍙婇亣鍒扮殑闂锛屾柟渚挎寚瀵艰�佸笀鎺屾彙椤圭洰鎯呭喌銆佸強鏃剁粰鍑烘寚瀵煎缓璁�傜鍚勪綅椤圭洰鎺ㄨ繘椤哄埄"));
    analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(output->toPlainText(), QString::fromUtf8("请小组负责人在群内汇报当前项目进度以及遇到的问题，方便指导老师掌握项目情况、及时给出指导建议。祝各位项目推进顺利"));
    QVERIFY(process->toPlainText().contains("丢失的字节区域以 � 标记"));
    QVERIFY(testui::saveUiShot(&window, "mojibake-partial-repair.png"));
    input->setPlainText(QString::fromUtf8("ä½ å¥½ ").repeated(16000));
    analyze->click();
    input->setPlainText("changed during analysis");
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QVERIFY(output->toPlainText().isEmpty());
    window.close();
    // Destruction while a worker is running must not capture a dangling page.
    auto* page = new MojibakePage;
    page->findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(QString::fromUtf8("ä½ å¥½ ").repeated(16000));
    page->findChild<QPushButton*>("mojibakeAnalyze")->click();
    delete page;
    QTest::qWait(100);
}
void TestUi::aiWorkflow()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("ai-ui.ini"));
    QVERIFY(settings.setLocale("en"));
    TestHttpServer server; server.response = TestHttpServer::success(QString::fromUtf8("你好！"));
    SettingsPage config(settings);
    config.findChild<ElaLineEdit*>("aiApiUrl")->setText(server.url());
    config.findChild<ElaComboBox*>("aiApiModel")->setEditText("test-model");
    auto* key = config.findChild<ElaLineEdit*>("aiApiKey");
    QCOMPARE(key->echoMode(), QLineEdit::Password); key->setText("test-only-key");
    config.findChild<ElaPushButton*>("aiSaveSettings")->click();
    QCOMPARE(settings.aiConfiguration().model, QString("test-model"));
    QCOMPARE(server.requests, 0);
    config.resize(850, 750); config.setAttribute(Qt::WA_DontShowOnScreen); config.show();
    QVERIFY(testui::saveUiShot(&config, "ai-settings.png"));
    MojibakePage page(nullptr, &settings);
    page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(900, 1100); page.show();
    auto* input = page.findChild<ElaPlainTextEdit*>("mojibakeInput");
    auto* output = page.findChild<ElaPlainTextEdit*>("mojibakeOutput");
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    auto* aiAnalyze = page.findChild<QAction*>("mojibakeAiAnalyze");
    auto* aiCard = page.findChild<QPushButton*>("mojibakeAiCandidate");
    auto* localCard = page.findChild<QPushButton*>("mojibakeCandidate1");
    QVERIFY(aiCard && localCard);
    input->setPlainText(QString::fromUtf8("浣犲ソ"));
    QVERIFY(!aiAnalyze->isEnabled());
    analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QVERIFY(aiAnalyze->isEnabled()); QCOMPARE(server.requests, 0); QVERIFY(!aiCard->isEnabled());
    // The AI reply becomes its own card, shown at once; local candidates stay available.
    aiAnalyze->trigger(); QTRY_VERIFY_WITH_TIMEOUT(aiCard->isEnabled(), 3000);
    QVERIFY(aiCard->isChecked()); QCOMPARE(output->toPlainText(), QString::fromUtf8("你好！"));
    QString copied; page.setClipboardWriter([&copied](const QString& text) { copied = text; return true; });
    page.findChild<QPushButton*>("mojibakeCopy")->click();
    QCOMPARE(copied, QString::fromUtf8("你好！"));
    QVERIFY(testui::saveUiShot(&page, "mojibake-ai.png"));
    auto* received = page.findChild<QAction*>("mojibakeAiReceived");
    QVERIFY(received && received->isVisible());
    auto* report = page.findChild<QAction*>("mojibakeAiReport");
    QVERIFY(report && report->isVisible());
    bool inspected = false;
    QTimer::singleShot(0, &page, [&] {
        for (auto* dialog : page.findChildren<QDialog*>()) {
            auto* text = dialog->findChild<QPlainTextEdit*>("aiReceivedText");
            if (!text) continue;
            inspected = text->isReadOnly() && text->toPlainText().contains(QString::fromUtf8("你好！"));
            dialog->reject();
        }
    });
    received->trigger(); QVERIFY(inspected);
    // Saving the settings again does not throw the finished result away.
    QVERIFY(settings.setAiConfiguration(settings.aiConfiguration()));
    QVERIFY(aiCard->isEnabled()); QCOMPARE(output->toPlainText(), QString::fromUtf8("你好！"));
    localCard->click(); QCOMPARE(output->toPlainText(), QString::fromUtf8("你好"));
    aiCard->click(); QCOMPARE(output->toPlainText(), QString::fromUtf8("你好！"));
    QVERIFY(settings.setLocale("zh_CN"));
    QCoreApplication::processEvents(); QCOMPARE(aiAnalyze->text(), QString::fromUtf8("AI 深度分析"));
    QCOMPARE(output->toPlainText(), QString::fromUtf8("你好！"));
    server.hold = true;
    aiAnalyze->trigger(); QTRY_COMPARE_WITH_TIMEOUT(server.requests, 2, 3000);
    QVERIFY(page.findChild<QLabel*>("mojibakeAiStatus")->text().contains(QString::fromUtf8("已等待")));
    QVERIFY(!aiCard->isEnabled()); // A new request replaces the previous suggestion.
    input->setPlainText("changed input");
    QTRY_VERIFY_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), 3000);
    QVERIFY(output->toPlainText().isEmpty()); QVERIFY(!aiAnalyze->isEnabled()); QVERIFY(!aiCard->isEnabled());
}
void TestUi::lossyVoteColours()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("vote-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    const QString truth = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯。");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    const auto local = mojibake::LossyGbkRecovery::recover(damaged);
    QCOMPARE(local.text.size(), truth.size());
    // The third reply disagrees on every other lost character and is alone in filling the last one.
    const auto last = local.evidence.lastIndexOf(static_cast<char>(mojibake::CharEvidence::Unknown));
    QString expected = truth; expected[last] = QChar(0x25a1);
    server.onRequest = [&](const QByteArray&) {
        QString text = server.requests == 3 ? truth : expected;
        if (server.requests == 3)
            for (qsizetype i = 0, lost = 0; i < last; ++i)
                if (static_cast<mojibake::CharEvidence>(local.evidence[i]) == mojibake::CharEvidence::Unknown && lost++ % 2) text[i] = u'人';
        server.response = TestHttpServer::success(text);
    };
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    page.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged); analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 10000);
    // The next step is the main button; what it sends, where and that it costs money is in view.
    QCOMPARE(mainButtons(page), QStringList("mojibakeAiMain"));
    QCOMPARE(page.findChild<QPushButton*>("mojibakeAiMain")->text(), page.findChild<QAction*>("mojibakeAiAnalyze")->text());
    const auto* notice = page.findChild<QLabel*>("mojibakeAiNotice");
    QVERIFY(notice->isVisible() && notice->text().contains("127.0.0.1") && notice->text().contains(QString::fromUtf8("费用")) && notice->text().contains(QString::fromUtf8("约 1 次")));
    page.findChild<ElaComboBox*>("mojibakeAiAttempts")->setCurrentIndex(1);
    QVERIFY(notice->text().contains(QString::fromUtf8("约 3 次")));
    page.findChild<QPushButton*>("mojibakeAiMain")->click();
    QTRY_COMPARE_WITH_TIMEOUT(page.findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), expected, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), 10000);
    QCOMPARE(server.requests, 3);
    // The vote left a □ on purpose: no single reply is offered to fill it. Review brings new context and stays.
    QVERIFY(!page.findChild<QAction*>("mojibakeAiPolish")->isVisible());
    QVERIFY(page.findChild<QAction*>("mojibakeAiReview")->isVisible());
    // Both kinds are in the legend, each with its own colour; the count holds them together.
    QString legend;
    for (const auto* label : page.findChildren<QLabel*>()) if (auto text = label->text().replace("&nbsp;", " "); text.contains(QString::fromUtf8("AI（几乎全部一致）"))) legend = text;
    QVERIFY(legend.contains(QString::fromUtf8("AI（半数以上一致）")));
    const auto colour = [](const mojibake::CharEvidence e, const bool dark) { return EvidenceView::color(static_cast<char>(e), dark); };
    // The more replies agree, the stronger the green against the page.
    for (const bool dark : {false, true}) {
        using enum mojibake::CharEvidence;
        const auto strength = [&](const mojibake::CharEvidence e) { const auto c = colour(e, dark); QVERIFY2(c.green() > c.red() && c.green() > c.blue(), qPrintable(c.name())); };
        for (const auto e : {Agreed, Majority, Minority}) { strength(e); QVERIFY(colour(e, dark) != colour(Guided, dark)); }
        const auto distance = [&](const mojibake::CharEvidence e) { const int v = qGray(colour(e, dark).rgb()); return dark ? v : 255 - v; };
        QVERIFY(distance(Agreed) > distance(Majority) && distance(Majority) > distance(Minority));
    }
    const auto* stats = page.findChild<QLabel*>("mojibakeEvidenceStats");
    QVERIFY(stats->text().contains(QString::fromUtf8("AI 补全 %1 字，丢失 1 字").arg(local.unknown - 1)));
    QTRY_VERIFY(stats->height() < 2 * stats->fontMetrics().height());  // one line, not squeezed beside the legend
    const auto mode = eTheme->getThemeMode();
    const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
    eTheme->setThemeMode(ElaThemeType::Light); QCoreApplication::processEvents();
    QVERIFY(testui::saveUiShot(&page, "mojibake-vote-colours-light.png"));
    eTheme->setThemeMode(ElaThemeType::Dark); QCoreApplication::processEvents();
    QVERIFY(testui::saveUiShot(&page, "mojibake-vote-colours-dark.png"));
    // Asked once, the same gap can still be polished.
    server.onRequest = [&](const QByteArray&) { server.response = TestHttpServer::success(expected); };
    page.findChild<ElaComboBox*>("mojibakeAiAttempts")->setCurrentIndex(0);
    page.findChild<QAction*>("mojibakeAiAnalyze")->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QAction*>("mojibakeAiPolish")->isVisible(), 10000);
    QCOMPARE(server.requests, 4);
}
void TestUi::aiDraftPreview()
{
    for (const bool dark : {false, true}) {
        const auto draft = EvidenceView::color(EvidenceView::DraftMark, dark);
        QVERIFY(draft.isValid());
        for (const char other : {'P', 'G', 'A', 'U', EvidenceView::FoundMark}) QVERIFY(EvidenceView::color(other, dark) != draft);
    }
    // In-place changes keep the selection and the reading position.
    {
        EvidenceView view; view.setAttribute(Qt::WA_DontShowOnScreen); view.resize(300, 120); view.setVisible(true);
        QString text; for (int i = 0; i < 60; ++i) text += QString::fromUtf8("第几行的字□□\n");
        view.show(text, QByteArray(text.size(), 'U'), 100000);
        view.verticalScrollBar()->setValue(20);
        auto cursor = view.textCursor(); cursor.setPosition(200); cursor.setPosition(204, QTextCursor::KeepAnchor); view.setTextCursor(cursor);
        const int at = view.verticalScrollBar()->value();
        QString filled = text; filled[5] = u'甲'; filled[6] = u'乙'; filled[300] = u'丙';
        QByteArray marks(text.size(), 'U'); marks[5] = marks[6] = marks[10] = EvidenceView::DraftMark;
        view.show(filled, marks, 100000);
        QCOMPARE(view.toPlainText(), filled);
        QCOMPARE(view.verticalScrollBar()->value(), at);
        QCOMPARE(view.textCursor().selectionStart(), 200); QCOMPARE(view.textCursor().selectionEnd(), 204);
        const auto formats = view.document()->findBlock(10).layout()->formats();
        QVERIFY(std::ranges::any_of(formats, [](const auto& f) { return f.format.background().color() == EvidenceView::color(EvidenceView::DraftMark, eTheme->getThemeMode() == ElaThemeType::Dark); }));
    }
    QTemporaryDir dir; AppSettings settings(dir.filePath("draft-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    const QString truth = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯。");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    const auto content = [](const QString& text) {
        return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"delta", QJsonObject{{"content", text}}}, {"finish_reason", QJsonValue()}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
    };
    server.contentType = "text/event-stream"; server.omitContentLength = true; server.keepOpen = true;
    server.chunks = {content(QStringLiteral("{\"recovered_text\":\"") + truth.left(20)), ": wait\n\n"};
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    auto* output = page.findChild<ElaPlainTextEdit*>("mojibakeOutput");
    auto* copy = page.findChild<QPushButton*>("mojibakeCopy");
    page.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged); analyze->click();
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 10000);
    const auto local = output->toPlainText();
    page.findChild<QAction*>("mojibakeAiAnalyze")->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(output->toPlainText().startsWith(truth.left(19)), 8000);
    QVERIFY(output->toPlainText() != truth);
    QVERIFY(!copy->isEnabled());
    QCOMPARE(mainButtons(page), QStringList());  // only cancelling makes sense now
    QVERIFY(page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible());
    QVERIFY(page.findChild<QLabel*>("mojibakeAiLive")->text().contains(QString::fromUtf8("暂定")));
    QVERIFY(page.findChild<QLabel*>("mojibakeEvidenceStats")->text().contains(QString::fromUtf8("暂定")));
    const auto mode = eTheme->getThemeMode();
    const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
    for (const auto theme : {ElaThemeType::Light, ElaThemeType::Dark}) {
        eTheme->setThemeMode(theme); QCoreApplication::processEvents();
        QVERIFY(testui::saveUiShot(&page, theme == ElaThemeType::Light ? "mojibake-draft-light.png" : "mojibake-draft-dark.png"));
    }
    // What was on show stays, and can be copied from then on.
    const auto shown = output->toPlainText(); QVERIFY(shown != local);
    page.findChild<QPushButton*>("mojibakeAiCancel")->click();
    QCOMPARE(output->toPlainText(), shown); QVERIFY(copy->isEnabled() || page.findChild<QPushButton*>("mojibakeCopySmall")->isEnabled());
    QVERIFY(!page.findChild<QLabel*>("mojibakeAiLive")->isVisible());
}
void TestUi::aiDeepGuess()
{
    for (const bool dark : {false, true}) {
        const auto guess = EvidenceView::color(EvidenceView::GuessMark, dark);
        QVERIFY(guess.isValid());
        for (const char other : {'P', 'G', 'A', 'U', EvidenceView::FoundMark, EvidenceView::DraftMark}) QVERIFY(EvidenceView::color(other, dark) != guess);
    }
    QCOMPARE(EvidenceView::GuessMark, MojibakeAi::GuessMark);
    QTemporaryDir dir; AppSettings settings(dir.filePath("guess-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    const QString truth = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯，老板娘正在收拾柜台。");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    const auto local = mojibake::LossyGbkRecovery::recover(damaged);
    QCOMPARE(local.text.size(), truth.size());
    server.onRequest = [&](const QByteArray& body) {
        const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
        const auto request = QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
        if (request.value("task").toString() != "lossy_gbk_guess") { server.response = TestHttpServer::success(local.text); return; }
        QJsonObject fills;
        const auto gaps = MojibakeAi::guessGaps(local, 0, local.text.size());
        for (int i = 0; i < gaps.size(); ++i) fills.insert(QString::number(i + 1), QJsonArray{truth.mid(gaps[i].textBegin, gaps[i].maxLength)});
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"fills", fills}}).toJson(QJsonDocument::Compact)));
    };
    const auto mode = eTheme->getThemeMode();
    const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
    const auto check = [&](QWidget& page, const QString& prefix, const QString& preview, const QString& cards) {
        auto* output = page.findChild<ElaPlainTextEdit*>(preview);
        auto* guess = page.findChild<QAction*>(prefix + "AiGuess");
        auto* hint = page.findChild<QLabel*>(prefix + "AiGuessHint");
        auto* card = page.findChild<QPushButton*>(cards + "GuessCandidate");
        QVERIFY(output && guess && hint && card);
        QVERIFY(!guess->isVisible());
        page.findChild<QAction*>(prefix + "AiAnalyze")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(guess->isVisible(), 10000);
        const auto refined = output->toPlainText();
        QVERIFY(refined.contains(QChar(mojibake::LossyGbkRecovery::UnknownMark)));
        QVERIFY(guess->text().contains(QString::number(refined.count(QChar(mojibake::LossyGbkRecovery::UnknownMark)))));
        // Filling the rest is the next step offered, and says without unfolding anything that it is made up.
        QCOMPARE(mainButtons(page), QStringList(prefix + "AiMain"));
        QCOMPARE(page.findChild<QPushButton*>(prefix + "AiMain")->text(), guess->text());
        const auto* notice = page.findChild<QLabel*>(prefix + "AiNotice");
        QVERIFY(notice->isVisible() && notice->text().contains(QString::fromUtf8("不是原文")) && notice->text().contains(QString::fromUtf8("费用")));
        openAiOptions(page, prefix);
        QVERIFY(hint->isVisible() && hint->text().contains(QString::fromUtf8("不是原文")));
        QVERIFY(!card->isVisible());
        page.findChild<QPushButton*>(prefix + "AiMain")->click();
        QTRY_VERIFY_WITH_TIMEOUT(card->isVisible() && guess->isVisible(), 10000);
        // The guess is put in front, and the refined text is still there as it was.
        QVERIFY(card->isChecked());
        QCOMPARE(mainButtons(page), QStringList(prefix == "mojibake" ? "mojibakeCopy" : "fileRecoverySave"));
        QVERIFY(!output->toPlainText().contains(QChar(mojibake::LossyGbkRecovery::UnknownMark)));
        QVERIFY(page.findChild<QLabel*>(cards + "EvidenceStats")->text().contains(QString::fromUtf8("AI 编写")));
        for (const auto theme : {ElaThemeType::Light, ElaThemeType::Dark}) {
            eTheme->setThemeMode(theme); QCoreApplication::processEvents();
            QVERIFY(testui::saveUiShot(&page, qPrintable(prefix + (theme == ElaThemeType::Light ? "-guess-light.png" : "-guess-dark.png"))));
        }
        page.findChild<QPushButton*>(cards + "AiCandidate")->click();
        QCOMPARE(output->toPlainText(), refined);
        card->click();
    };
    {
        MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
        QString copied; page.setClipboardWriter([&](const QString& text) { copied = text; return true; });
        page.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged);
        auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze"); analyze->click();
        QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 10000);
        check(page, "mojibake", "mojibakeOutput", "mojibake");
        if (QTest::currentTestFailed()) return;
        page.findChild<QPushButton*>("mojibakeCopy")->click();
        QCOMPARE(copied, page.findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText());
        QVERIFY(page.findChild<ElaPlainTextEdit*>("mojibakeInput")->toPlainText() == damaged);
    }
    {
        const auto path = dir.filePath("damaged.txt"), saved = dir.filePath("saved.txt");
        { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(damaged.toUtf8()); }
        TextFileRecoveryPage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
        page.openFile(path);
        QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QAction*>("fileRecoveryAiAnalyze")->isEnabled(), 10000);
        check(page, "fileRecovery", "fileRecoveryPreview", "fileRecovery");
        if (QTest::currentTestFailed()) return;
        page.exportCopy(saved);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(saved), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoverySave")->isEnabled(), 10000);
        QFile file(saved); QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()), page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview")->toPlainText());
    }
}
void TestUi::detailsOpenInOneStep()
{
    // The page used to take its new height only after a first, squeezed frame had been painted.
    TextFileRecoveryPage page; page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1200, 820); page.show();
    auto* toggle = page.findChild<QPushButton*>("fileRecoveryDetailsToggle");
    auto* preview = page.findChild<QWidget*>("fileRecoveryPreview");
    QVERIFY(toggle && preview);
    for (auto* w = toggle->parentWidget(); w && w != &page; w = w->parentWidget()) w->show();
    QTest::qWait(50);
    for (int i = 0; i < 2; ++i) {
        toggle->click();
        const auto geometry = [&] { QList<QRect> all; for (const auto* w : page.findChildren<QWidget*>()) if (w->isVisible() && w->objectName() != "fadingPicture") all << w->geometry(); return all; };
        const auto now = geometry();
        QTest::qWait(100);
        QCOMPARE(geometry(), now);
        QVERIFY2(testui::squeezedParts(&page).isEmpty(), qPrintable(testui::squeezedParts(&page).join('\n')));
    }
}
void TestUi::optionsSlideOutBelowTheirButton()
{
    // Options in the page push down what is below them; the button that was clicked stays.
    QWidget page; page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(500, 400);
    auto* rows = new QVBoxLayout(&page);
    auto* line = new QWidget(&page); auto* row = new QHBoxLayout(line); row->addStretch(1);
    auto* options = new ui::MoreOptions(&page);
    (new QVBoxLayout(options->box()))->addWidget(new QCheckBox("Option", options->box()));
    auto* view = new QPlainTextEdit(&page);
    options->placeButton(row, 0);
    rows->addWidget(line); rows->addWidget(options); rows->addWidget(view, 1);
    page.show(); QTest::qWait(50);
    auto* button = page.findChild<QPushButton*>("moreOptions");
    const auto at = button->mapTo(&page, QPoint());
    for (const bool open : {true, false}) {
        const int before = view->height();
        button->click();
        const int first = view->height();
        for (int i = 0; i < 30; ++i) { QTest::qWait(10); QCOMPARE(button->mapTo(&page, QPoint()), at); }
        QVERIFY(open ? view->height() < before : view->height() > before);
        if (ui::animationsOn()) QVERIFY(first != view->height());  // the click only starts it
    }
}
void TestUi::optionsFloatOverThePage()
{
    // Opening the options must not move anything on the page.
    QTemporaryDir dir; AppSettings settings(dir.filePath("slide.ini")); QVERIFY(settings.setLocale("zh_CN"));
    QVERIFY(settings.setAiConfiguration({.baseUrl = "http://127.0.0.1:9/v1", .model = "test-model"}));
    const auto mode = eTheme->getThemeMode();
    const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
    eTheme->setThemeMode(ElaThemeType::Dark);
    QFile truth(QStringLiteral(TEST_DATA_DIR "/lossy_gbk_essay.txt")); QVERIFY(truth.open(QIODevice::ReadOnly));
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(QString::fromUtf8(truth.readAll()));
    QFile file(dir.filePath("damaged.md")); QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(mojibake::LossyGbkRecovery::lossyUtf8(bytes).toUtf8()); file.close();
    // Inside a window, as in the app: clicks that nothing handles are passed on to the parents.
    QWidget window; window.setAttribute(Qt::WA_DontShowOnScreen); window.resize(1080, 700);
    auto* inWindow = new QVBoxLayout(&window); inWindow->setContentsMargins(0, 0, 0, 0);
    auto& page = *new TextFileRecoveryPage(&window, &settings); inWindow->addWidget(&page);
    window.show();
    page.openFile(file.fileName());
    auto* view = page.findChild<QWidget*>("fileRecoveryPreview");
    QTRY_VERIFY_WITH_TIMEOUT(view->isVisible(), 20000);
    QTest::qWait(100);
    QVERIFY(testui::saveUiShot(&page, "options-closed.png"));
    const auto buttons = page.findChildren<QPushButton*>("moreOptions");
    QCOMPARE(buttons.size(), 2);
    const auto places = [&] { return QList<QRect>{QRect(view->mapTo(&page, QPoint()), view->size()), QRect(buttons[0]->mapTo(&page, QPoint()), buttons[0]->size()), QRect(buttons[1]->mapTo(&page, QPoint()), buttons[1]->size())}; };
    const auto before = places();
    const auto panels = [&page] { QList<QWidget*> list; for (auto* panel : page.findChildren<QWidget*>("moreOptionsPanel")) if (panel->isVisible()) list << panel; return list; };
    for (const auto mode : {ElaThemeType::Dark, ElaThemeType::Light}) for (int i = 0; i < 2; ++i) {
        eTheme->setThemeMode(mode); QTest::qWait(100);
        QVERIFY(panels().isEmpty());
        QTest::mouseClick(buttons[i], Qt::LeftButton);
        QCOMPARE(panels().size(), 1);
        QTest::qWait(300);
        auto* panel = panels().first();
        QCOMPARE(places(), before);
        QVERIFY(page.rect().contains(panel->geometry()));
        QVERIFY(panel->y() >= buttons[i]->mapTo(&page, QPoint()).y() + buttons[i]->height() - 8);
        QVERIFY2(testui::squeezedParts(&page).isEmpty(), qPrintable(testui::squeezedParts(&page).join('\n')));
        QVERIFY(testui::saveUiShot(&page, QStringLiteral("options-float-%1-%2.png").arg(mode == ElaThemeType::Dark ? "dark" : "light").arg(i).toUtf8().constData()));
        // Using it keeps it open; its button, Esc, the page and another panel close it.
        QTest::mouseClick(panel, Qt::LeftButton, {}, {12, 12});
        QCOMPARE(panels().size(), 1);
        if (mode == ElaThemeType::Dark) QTest::mouseClick(i ? view : static_cast<QWidget*>(buttons[i]), Qt::LeftButton);
        else QTest::keyClick(panel, Qt::Key_Escape);
        QVERIFY(panels().isEmpty()); QVERIFY(!buttons[i]->isChecked());
    }
    buttons[0]->click(); buttons[1]->click();
    QCOMPARE(panels().size(), 1); QVERIFY(!buttons[0]->isChecked());
    // Choices made with the mouse, one after the other: the list closes, the panel stays.
    for (const auto& [name, row] : {std::pair{"fileRecoveryAiAttempts", 1}, std::pair{"fileRecoveryAiMode", 1}, std::pair{"fileRecoveryAiMode", 0}}) {
        auto* combo = page.findChild<QComboBox*>(name);
        QVERIFY(combo->isVisible());
        // The list is a real window: one of another program can take the focus and close it.
        for (int i = 0; i < 10; ++i) {
            combo->showPopup(); QTest::qWait(700);
            if (combo->view()->isVisible()) break;
        }
        QVERIFY(combo->view()->isVisible());
        const auto item = combo->view()->visualRect(combo->model()->index(row, 0)).center();
        QTest::mouseMove(combo->view()->viewport(), item);
        QTest::mouseClick(combo->view()->viewport(), Qt::LeftButton, {}, item);
        QTRY_VERIFY(!combo->view()->isVisible());
        QTest::qWait(300);
        QCOMPARE(combo->currentIndex(), row);
        QCOMPARE(panels().size(), 1); QVERIFY(buttons[1]->isChecked());
    }
    // In a small window it stays inside and scrolls.
    window.resize(640, 330); QTest::qWait(200);
    QCOMPARE(panels().size(), 1); QVERIFY(page.rect().contains(panels().first()->geometry()));
    QVERIFY(testui::saveUiShot(&page, "options-float-small.png"));
    // It goes with its page.
    page.hide(); page.show(); QTest::qWait(50);
    QVERIFY(panels().isEmpty()); QVERIFY(!buttons[1]->isChecked());
}
void TestUi::closingAsksBeforeWorkIsLost()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("close.ini")); QVERIFY(settings.setLocale("zh_CN"));
    settings.setLastPage("encoding.mojibake");
    settings.setKeepsRepairHistory(false);  // see repairsAreKeptAndContinued()
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    const QString truth = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯，老板娘正在收拾柜台。");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    server.response = TestHttpServer::success(truth);
    const auto mode = eTheme->getThemeMode();
    const bool quits = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    const auto restore = qScopeGuard([mode, quits] { eTheme->setThemeMode(mode); QApplication::setQuitOnLastWindowClosed(quits); });

    ToolRegistry tools; NavigationManager navigation;
    QVERIFY(navigation.addGroup({.id = "text", .name = "Text", .order = 1}));
    ToolDescriptor tool; tool.id = "encoding.mojibake"; tool.name = "Mojibake Repair"; tool.description = "Text";
    tool.factory = [&settings](QWidget* parent) { return new MojibakePage(parent, &settings); };
    QVERIFY(tools.registerTool(tool));
    QVERIFY(navigation.addItem({.toolId = tool.id, .groupId = "text", .order = 1}));
    auto window = std::make_unique<MainWindow>(settings, tools, navigation);
    window->setAttribute(Qt::WA_DontShowOnScreen); window->resize(1100, 800); window->show();
    MojibakePage* page = nullptr;
    QTRY_VERIFY((page = window->findChild<MojibakePage*>()));

    // Closes the window, answers every question that comes up and returns what they said.
    QStringList asked;
    const auto close = [&](const char* answer, const char* shot, const bool byButton = false) {
        asked.clear();
        QTimer watch; watch.setInterval(20);
        connect(&watch, &QTimer::timeout, &watch, [&] {
            auto* dialog = window->findChild<QDialog*>("closeDialog");
            if (!dialog || !dialog->isVisible()) return;
            asked << dialog->findChild<QLabel*>("closeDialogLosses")->text();
            if (shot) testui::saveUiShot(dialog, shot);
            if (answer) dialog->findChild<QPushButton*>(answer)->click(); else dialog->reject();
        });
        watch.start();
        if (byButton) window->findChild<QPushButton*>("closeWindowButton")->click(); else window->close();
        return !window->isVisible();
    };
    // Nothing to lose: no question.
    QVERIFY(close(nullptr, nullptr)); QVERIFY(asked.isEmpty());
    window->show();

    QString copied; page->setClipboardWriter([&](const QString& text) { copied = text; return true; });
    page->findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged);
    page->findChild<QPushButton*>("mojibakeAnalyze")->click();
    auto* ask = page->findChild<QAction*>("mojibakeAiAnalyze");
    QTRY_VERIFY_WITH_TIMEOUT(ask->isVisible() && ask->isEnabled() && page->findChild<QWidget*>("mojibakeOutput")->isVisible(), 20000);
    QVERIFY(close(nullptr, nullptr)); QVERIFY(asked.isEmpty());  // a local result is quickly made again
    window->show();

    server.hold = true;
    ask->trigger();
    auto* ai = page->findChild<MojibakeAi*>();
    QTRY_VERIFY_WITH_TIMEOUT(server.requests > 0, 10000);
    for (const auto theme : {ElaThemeType::Light, ElaThemeType::Dark}) {
        eTheme->setThemeMode(theme); QCoreApplication::processEvents();
        QVERIFY(!close("closeDialogStay", theme == ElaThemeType::Light ? "close-running-light.png" : "close-running-dark.png", true));
        QCOMPARE(asked.size(), 1);
        QVERIFY(asked.first().contains(QString::fromUtf8("AI 还在修复")));
        QVERIFY(ai->busy());
    }
    QVERIFY(!close(nullptr, nullptr)); QCOMPARE(asked.size(), 1);  // Escape stays

    ai->cancel(); server.hold = false; server.requests = 0;
    QTRY_VERIFY_WITH_TIMEOUT(!ai->busy(), 10000);
    ask->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(server.requests > 0 && !ai->busy(), 20000);
    QVERIFY(ai->hasUnkeptResult());
    // From another page the answer leads to the result.
    window->navigation(window->pageKey("home"));
    QTRY_VERIFY(!page->isVisible());
    QVERIFY(!close("closeDialogStay", "close-unsaved.png")); QCOMPARE(asked.size(), 1);
    QVERIFY(asked.first().contains(QString::fromUtf8("还没复制")));
    QTRY_VERIFY(page->isVisible());

    page->findChild<QPushButton*>("mojibakeAiCandidate")->click();
    auto* copy = page->findChild<QPushButton*>("mojibakeCopy");
    (copy->isVisible() ? copy : page->findChild<QPushButton*>("mojibakeCopySmall"))->click();
    QCOMPARE(copied, ai->text());
    QVERIFY(!ai->hasUnkeptResult());
    QVERIFY(close(nullptr, nullptr)); QVERIFY(asked.isEmpty());
    window->show();

    // Leaving while a request hangs ends promptly, and asks once.
    page->findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged + damaged);
    page->findChild<QPushButton*>("mojibakeAnalyze")->click();
    QTRY_VERIFY_WITH_TIMEOUT(ask->isVisible() && ask->isEnabled() && page->findChild<QWidget*>("mojibakeOutput")->isVisible(), 20000);
    server.hold = true; server.requests = 0;
    ask->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(server.requests > 0, 10000);
    QVERIFY(close("closeDialogLeave", nullptr, true)); QCOMPARE(asked.size(), 1);
    QElapsedTimer timer; timer.start();
    window.reset();
    QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
}
void TestUi::repairsAreKeptAndContinued()
{
    if (!RepairHistory(".").usable()) QSKIP("Encryption for the user account is only available on Windows");
    QTemporaryDir dir; AppSettings settings(dir.filePath("keep.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    const auto mode = eTheme->getThemeMode();
    const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
    QString truth;
    const QString passage = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯，老板娘正在收拾柜台。\n");
    while (truth.size() < 5 * MojibakeAi::SectionCharacters) truth += passage;
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QByteArray damagedBytes = QString(utf8(gbk(truth))).toUtf8();
    const QString damaged = QString::fromUtf8(damagedBytes);
    // Answers each section with as many original paragraphs as it has.
    int answers = 1000;
    server.onRequest = [&](const QByteArray& body) {
        const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
        const auto request = QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
        server.hold = answers-- <= 0;
        server.response = TestHttpServer::success(passage.repeated(request.value("paragraphs").toInt()));
    };
    const auto historyDir = QDir(settings.settingsDirectory()).filePath("repair-history");
    const auto files = [&] { return QDir(historyDir).entryList({"*.repair"}, QDir::Files); };
    // Opens the history, does something with it and returns once it is closed.
    const auto history = [](MojibakePage& page, const std::function<void(QDialog*)>& use) {
        bool done = false;
        QTimer watch; watch.setInterval(20);
        connect(&watch, &QTimer::timeout, &watch, [&] {
            auto* dialog = page.findChild<QDialog*>("repairHistory");
            if (done || !dialog || !dialog->isVisible()) return;
            done = true; use(dialog);
            if (dialog->isVisible() && dialog->result() != QDialog::Accepted) dialog->reject();
        });
        watch.start();
        page.findChild<QPushButton*>("mojibakeHistory")->click();
        return done;
    };
    const auto openFirst = [](QDialog* dialog) { dialog->findChild<QPushButton*>("repairHistoryOpen")->click(); };
    const auto makePage = [&] {
        auto page = std::make_unique<MojibakePage>(nullptr, &settings);
        page->setAttribute(Qt::WA_DontShowOnScreen); page->resize(1100, 800); page->show();
        return page;
    };
    const auto start = [&](MojibakePage& page, const QString& text) {
        page.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(text);
        page.findChild<QPushButton*>("mojibakeAnalyze")->click();
        auto* ask = page.findChild<QAction*>("mojibakeAiAnalyze");
        if (!QTest::qWaitFor([&] { return ask->isVisible() && ask->isEnabled() && page.findChild<QWidget*>("mojibakeOutput")->isVisible(); }, 60000)) return false;
        ask->trigger();
        return true;
    };
    int sections = 0;
    {
        // The page goes away while two sections are finished and the others are under way.
        auto page = makePage();
        QVERIFY(history(*page, [](QDialog* dialog) {
            QVERIFY(!dialog->findChild<QPushButton*>("repairHistoryOpen")); QVERIFY(!dialog->findChild<QPushButton*>("repairHistoryClear")->isEnabled());
        }));
        answers = 2;
        QVERIFY(start(*page, damaged));
        auto* ai = page->findChild<MojibakeAi*>();
        QTRY_COMPARE_WITH_TIMEOUT(ai->sectionsDone(), 2, 60000);
        sections = ai->sectionsNeeded(); QVERIFY(sections > 3);
        QVERIFY(ai->busy());
        const auto lost = page->unfinished();
        QCOMPARE(lost.size(), 1); QVERIFY(lost.first().running);
        QVERIFY2(lost.first().text.contains(QString::fromUtf8("历史记录")), qPrintable(lost.first().text));
        QCOMPARE(files().size(), 1);
        QVERIFY(history(*page, [](QDialog* dialog) { QVERIFY(!dialog->findChild<QPushButton*>("repairHistoryOpen")->isEnabled()); }));
    }
    QFile kept(QDir(historyDir).filePath(files().first())); QVERIFY(kept.open(QIODevice::ReadOnly));
    const auto stored = kept.readAll(); kept.close();
    for (const auto& plain : {passage.left(8).toUtf8(), QByteArray(reinterpret_cast<const char*>(passage.utf16()), 16), QByteArray("test-only-key"), damagedBytes.left(20)}) QVERIFY(!stored.contains(plain));
    {
        auto page = makePage();
        auto* ai = page->findChild<MojibakeAi*>();
        server.requests = 0; answers = 1000;
        QVERIFY(history(*page, [&](QDialog* dialog) {
            const auto facts = dialog->findChild<QLabel*>("repairHistoryFacts")->text();
            QVERIFY2(facts.contains(QString::fromUtf8("已修好 2/%1 段").arg(sections)), qPrintable(facts));
            openFirst(dialog);
        }));
        QCOMPARE(server.requests, 0);
        QCOMPARE(ai->sectionsDone(), 2); QVERIFY(ai->refinementIncomplete());
        QCOMPARE(page->findChild<ElaPlainTextEdit*>("mojibakeInput")->toPlainText(), damaged);
        QCOMPARE(page->findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), ai->text());
        QVERIFY(page->unfinished().isEmpty());
        QVERIFY(testui::saveUiShot(page.get(), "history-reopened.png"));
        // Going on asks only for the sections that are missing, says so, and stays one entry.
        QVERIFY(page->findChild<QPushButton*>("mojibakeAiMain")->text().contains(QString::number(sections - 2)));
        page->findChild<QPushButton*>("mojibakeAiMain")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!ai->busy(), 60000);
        QCOMPARE(server.requests, sections - 2); QCOMPARE(ai->sectionsDone(), sections);
        QCOMPARE(ai->text(), truth);
        QVERIFY(ai->hasUnkeptResult()); QVERIFY(page->unfinished().isEmpty());  // it is in the history
        QCOMPARE(files().size(), 1);
    }
    const auto path = dir.filePath("damaged.txt");
    {
        // A file is opened again as a file, if it is still the same.
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(damagedBytes); file.close();
        auto page = makePage();
        auto* filePage = page->findChild<TextFileRecoveryPage*>();
        filePage->openFile(path);
        auto* ask = page->findChild<QAction*>("fileRecoveryAiAnalyze");
        page->findChild<QPushButton*>("mojibakeFileMode")->click();
        QTRY_VERIFY_WITH_TIMEOUT(ask->isVisible() && ask->isEnabled(), 60000);
        ask->trigger();
        auto* ai = filePage->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly);
        QTRY_VERIFY_WITH_TIMEOUT(ai->sectionsDone() == sections && !ai->busy(), 60000);
        QVERIFY(page->unfinished().isEmpty());
        QCOMPARE(files().size(), 2);
    }
    for (const bool gone : {false, true}) {
        if (gone) { QFile file(path); QVERIFY(file.open(QIODevice::Append)); file.write("x"); file.close(); }
        auto page = makePage();
        server.requests = 0;
        QVERIFY(history(*page, [&](QDialog* dialog) {
            QVERIFY(dialog->findChild<QLabel*>("repairHistoryFacts")->text().contains("damaged.txt"));
            openFirst(dialog);
        }));
        auto* filePage = page->findChild<TextFileRecoveryPage*>();
        auto* fileAi = filePage->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly);
        auto* textAi = page->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly);
        QTRY_COMPARE_WITH_TIMEOUT((gone ? textAi : fileAi)->text(), truth, 60000);
        QVERIFY(!(gone ? fileAi : textAi)->hasResult());
        QTRY_COMPARE(filePage->isVisible(), !gone);
        if (gone) QVERIFY(page->findChild<QLabel*>("mojibakeStatus")->isVisible() && page->findChild<QLabel*>("mojibakeStatus")->text().contains(QString::fromUtf8("文件")));
        QCOMPARE(server.requests, 0);
    }
    {
        // An ordinary suggestion is kept too, and comes back with the local results.
        const auto garbled = QString::fromLatin1(QString::fromUtf8("你好世界").toUtf8());
        auto page = makePage();
        auto* ai = page->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly);
        server.onRequest = nullptr; server.response = TestHttpServer::success(QString::fromUtf8("你好世界")); server.hold = false;
        QVERIFY(start(*page, garbled));
        QTRY_VERIFY_WITH_TIMEOUT(ai->hasResult(), 10000);
        QTRY_COMPARE(files().size(), 3); QVERIFY(page->unfinished().isEmpty());
        page->findChild<QPushButton*>("mojibakeClear")->click(); QVERIFY(!ai->hasResult());
        QVERIFY(history(*page, openFirst));
        QTRY_COMPARE_WITH_TIMEOUT(ai->text(), QString::fromUtf8("你好世界"), 10000);
        QCOMPARE(page->findChild<ElaPlainTextEdit*>("mojibakeInput")->document()->toRawText(), garbled);  // toPlainText() changes the no-break space
        QCOMPARE(files().size(), 3);
        for (const auto theme : {ElaThemeType::Light, ElaThemeType::Dark}) {
            eTheme->setThemeMode(theme); QCoreApplication::processEvents();
            QVERIFY(history(*page, [&](QDialog* dialog) { QVERIFY(testui::saveUiShot(dialog, theme == ElaThemeType::Light ? "history-light.png" : "history-dark.png")); }));
        }
        bool shown = false;
        QTimer confirm; confirm.setInterval(20);
        connect(&confirm, &QTimer::timeout, &confirm, [&] {
            auto* dialog = page->findChild<QDialog*>("repairHistoryConfirm");
            if (!dialog || !dialog->isVisible()) return;
            if (!shown) { shown = true; testui::saveUiShot(dialog, "history-confirm.png"); dialog->findChild<QPushButton*>("dialogReject")->click(); return; }
            dialog->findChild<QPushButton*>("repairHistoryConfirmed")->click();
        });
        confirm.start();
        QVERIFY(history(*page, [&](QDialog* dialog) { dialog->findChild<QPushButton*>("repairHistoryDelete")->click(); }));
        QVERIFY(shown); QCOMPARE(files().size(), 3);  // thought better of it
        // Deleting one, then all. A result on show that is gone from the disk counts as unsaved again.
        QVERIFY(history(*page, [&](QDialog* dialog) { dialog->findChild<QPushButton*>("repairHistoryDelete")->click(); }));
        QCOMPARE(files().size(), 2); QCOMPARE(page->unfinished().size(), 1);
        QVERIFY(history(*page, [&](QDialog* dialog) { dialog->findChild<QPushButton*>("repairHistoryClear")->click(); }));
        QCOMPARE(files().size(), 0);
    }
    QString shown;
    {
        // Closed while the first section is still being written: what was on show comes back.
        const auto event = [](const QString& content) {
            return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"delta", QJsonObject{{"content", content}}}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
        };
        server.contentType = "text/event-stream"; server.omitContentLength = server.keepOpen = true;
        server.chunks = {event(QStringLiteral("{\"recovered_text\":\"") + passage.trimmed().left(30))};
        auto page = makePage();
        QVERIFY(start(*page, damaged.left(600)));
        auto* ai = page->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly);
        QTRY_VERIFY_WITH_TIMEOUT(ai->hasDraft() && ai->displayText() != ai->text(), 10000);
        shown = ai->displayText();
        QVERIFY(shown.startsWith(passage.left(30)));
        QCOMPARE(page->unfinished().size(), 1); QVERIFY(page->unfinished().first().text.contains(QString::fromUtf8("历史记录")));
    }
    QCOMPARE(files().size(), 1);
    {
        auto page = makePage();
        QVERIFY(history(*page, openFirst));
        QCOMPARE(page->findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), shown);
        QVERIFY(testui::saveUiShot(page.get(), "history-partial.png"));
        QVERIFY(history(*page, [&](QDialog* dialog) {
            QTimer::singleShot(0, dialog, [dialog] { dialog->findChild<QDialog*>("repairHistoryConfirm")->findChild<QPushButton*>("repairHistoryConfirmed")->click(); });
            dialog->findChild<QPushButton*>("repairHistoryClear")->click();
        }));
        QCOMPARE(files().size(), 0);
    }
    server.contentType = "application/json"; server.omitContentLength = server.keepOpen = false; server.chunks.clear();
    SettingsPage options(settings); options.setAttribute(Qt::WA_DontShowOnScreen); options.resize(900, 1200); options.show();
    auto* keep = options.findChild<QCheckBox*>("keepRepairHistory"); QVERIFY(keep && keep->isChecked());
    QVERIFY(options.findChild<QPushButton*>("settingsAiReport"));
    options.findChild<QPushButton*>("settingsTabApi")->click(); QVERIFY(testui::saveUiShot(&options, "history-settings.png"));
    keep->click(); QVERIFY(!settings.keepsRepairHistory());
    auto page = makePage();
    QVERIFY(start(*page, damaged.left(600)));
    QTRY_VERIFY_WITH_TIMEOUT(!page->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly)->busy(), 10000);
    QCOMPARE(files().size(), 0); QCOMPARE(page->unfinished().size(), page->findChild<MojibakeAi*>(Qt::FindDirectChildrenOnly)->hasUnkeptResult() ? 1 : 0);
}
void TestUi::buttonsWrapInNarrowWindows()
{
    {
        QWidget host; auto* row = new ui::WrapLayout; host.setLayout(row);
        QList<QPushButton*> buttons;
        for (int i = 0; i < 4; ++i) { auto* b = new QPushButton(&host); b->setFixedSize(100, 30); row->addWidget(b); buttons << b; }
        QCOMPARE(row->heightForWidth(424), 30); QCOMPARE(row->heightForWidth(423), 68); QCOMPARE(row->heightForWidth(100), 144);
        QCOMPARE(row->minimumSize().width(), 100); QCOMPARE(row->sizeHint().width(), 424);
        // A hidden control takes no room, not even the space beside it, and a wider one is followed.
        host.setAttribute(Qt::WA_DontShowOnScreen); host.resize(424, 200); host.show();
        buttons[1]->hide(); QCoreApplication::processEvents();
        QCOMPARE(row->sizeHint().width(), 316); QCOMPARE(buttons[2]->x(), 108);
        buttons[0]->setFixedWidth(150); QCoreApplication::processEvents();
        QCOMPARE(buttons[2]->x(), 158);
    }
    // No mode may need sideways scrolling, even in the narrowest window with every control on show.
    QTemporaryDir dir; AppSettings settings(dir.filePath("wrap.ini"));
    for (const auto* locale : {"zh_CN", "en"}) {
        QVERIFY(settings.setLocale(locale));
        MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(640, 800); page.show();
        QVERIFY2(page.minimumSizeHint().width() <= 640, locale);
        auto* sources = page.findChild<QStackedWidget*>("mojibakeSources");
        const auto modes = {"mojibakeTextMode", "mojibakeFileMode", "mojibakeBatchMode", "mojibakeNameMode", "mojibakeZipMode", "mojibakeClipboardMode"};
        for (const auto* mode : modes) {
            page.findChild<QPushButton*>(mode)->click();
            auto* source = sources->currentWidget();
            for (auto* w : source->findChildren<QWidget*>())
                if (w->isHidden() && !w->objectName().isEmpty() && !w->objectName().startsWith("qt_") && (qobject_cast<ElaPushButton*>(w) || qobject_cast<ElaComboBox*>(w))) w->show();
            for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
            auto* scroll = qobject_cast<QScrollArea*>(source);
            if (!scroll) scroll = source->findChild<QScrollArea*>();
            QVERIFY2(scroll, mode);
            QVERIFY2(scroll->horizontalScrollBar()->maximum() == 0, qPrintable(QStringLiteral("%1 %2: %3 px too wide").arg(locale, mode).arg(scroll->horizontalScrollBar()->maximum())));
        }
        // Nor with the results of damaged text on show, beside the window's own navigation.
        QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
        const QString damaged = utf8(gbk(QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯。")));
        const auto path = dir.filePath("damaged.txt");
        { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(damaged.toUtf8()); }
        MojibakePage small(nullptr, &settings); small.setAttribute(Qt::WA_DontShowOnScreen); small.resize(576, 440); small.show();
        small.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(damaged);
        small.findChild<QPushButton*>("mojibakeAnalyze")->click();
        small.findChild<TextFileRecoveryPage*>()->openFile(path);
        QTRY_VERIFY_WITH_TIMEOUT(small.findChild<QPushButton*>("mojibakeAnalyze")->isEnabled() && small.findChild<QPushButton*>("fileRecoveryAnalyze")->isEnabled(), 10000);
        for (const auto* mode : {"mojibakeTextMode", "mojibakeFileMode"}) {
            small.findChild<QPushButton*>(mode)->click();
            QTest::qWait(50);
            auto* bar = small.findChild<QStackedWidget*>("mojibakeSources")->currentWidget()->findChild<QScrollArea*>()->horizontalScrollBar();
            QVERIFY2(bar->maximum() == 0, qPrintable(QStringLiteral("%1 %2 with results: %3 px too wide").arg(locale, mode).arg(bar->maximum())));
        }
    }
}
void TestUi::mojibakeDialogsAreThemed()
{
    // Windows draws plain Qt controls light even in the dark theme, with the theme's light text on them.
    const auto plain = [](const QWidget* dialog) {
        QStringList names;
        for (const auto* w : dialog->findChildren<QWidget*>())
            if ((qobject_cast<const QAbstractButton*>(w) || qobject_cast<const QLineEdit*>(w) || qobject_cast<const QComboBox*>(w) || qobject_cast<const QPlainTextEdit*>(w))
                && !QByteArray(w->metaObject()->className()).startsWith("Ela") && w->objectName() != "qt_spinbox_lineedit") names << QString::fromLatin1(w->metaObject()->className()) + ' ' + w->objectName();
        return names;
    };
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const auto local = std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(QString(utf8(gbk(QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。"))))));
    FoundSourceDialog found(local, false, {}, nullptr);
    QCOMPARE(plain(&found), QStringList());
    MojibakePage page; page.setAttribute(Qt::WA_DontShowOnScreen); page.show();
    MojibakeAi ai(nullptr);
    QStringList received{"not opened"};
    QTimer::singleShot(0, &page, [&] {
        for (auto* dialog : page.findChildren<QDialog*>()) if (dialog->findChild<QPlainTextEdit*>("aiReceivedText")) { received = plain(dialog); dialog->findChild<ElaPushButton*>("dialogReject")->click(); }
    });
    MojibakePage::showReceivedOutput(&page, &ai);
    QCOMPARE(received, QStringList());
}
void TestUi::lossyLengthIsAnEstimate()
{
    // One mark per broken sequence: the page says that □ are counted by estimate and which letters may be misread.
    QFile file(QStringLiteral(TEST_DATA_DIR "/lossy_gbk_essay.txt")); QVERIFY(file.open(QIODevice::ReadOnly));
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(QString::fromUtf8(file.readAll()));
    QTemporaryDir dir; AppSettings settings(dir.filePath("lossy-length.ini")); QVERIFY(settings.setLocale("zh_CN"));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    const auto* stats = page.findChild<QLabel*>("mojibakeEvidenceStats");
    const auto* process = page.findChild<ElaPlainTextEdit*>("mojibakeProcess");
    const auto run = [&](const mojibake::Utf8Replacement how) {
        page.findChild<ElaPlainTextEdit*>("mojibakeInput")->setPlainText(mojibake::LossyGbkRecovery::lossyUtf8(bytes, how));
        analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 30000);
    };
    run(mojibake::Utf8Replacement::MaximalSubpart);
    if (QTest::currentTestFailed()) return;
    QVERIFY2(stats->text().contains(QString::fromUtf8("可能拼错")) && stats->text().contains(QString::fromUtf8("个数是估计值")), qPrintable(stats->text()));
    QTRY_VERIFY(stats->height() >= stats->heightForWidth(stats->width()));  // not cut off
    QVERIFY(process->toPlainText().contains(QString::fromUtf8("可能拼错的字")) && process->toPlainText().contains(QString::fromUtf8("吞掉")));
    QVERIFY(testui::saveUiShot(&page, "mojibake-lossy-length.png"));
    for (const QSize size : {QSize(1100, 1000), QSize(1100, 520), QSize(640, 480)}) {
        page.resize(size);
        page.findChild<QPushButton*>("mojibakeDetails")->setChecked(true); QTest::qWait(50);
        QVERIFY2(testui::squeezedParts(&page).isEmpty(), qPrintable(testui::squeezedParts(&page).join('\n')));
    }
    page.resize(1100, 1000); page.findChild<QPushButton*>("mojibakeDetails")->setChecked(false);
    // One mark per byte: nothing to estimate.
    run(mojibake::Utf8Replacement::PerByte);
    if (QTest::currentTestFailed()) return;
    QVERIFY2(!stats->text().contains(QString::fromUtf8("可能拼错")) && !stats->text().contains(QString::fromUtf8("估计值")), qPrintable(stats->text()));
    QVERIFY(!process->toPlainText().contains(QString::fromUtf8("吞掉")));
}
void TestUi::lossyRecoveryWorkflow()
{
    // GBK text read as UTF-8 with replacement characters and saved again.
    QTemporaryDir dir; AppSettings settings(dir.filePath("lossy-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    const QString truth = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯。");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    bool spanReplies = true;
    server.response = TestHttpServer::success(truth);
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
    auto* input = page.findChild<ElaPlainTextEdit*>("mojibakeInput");
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    auto* output = page.findChild<ElaPlainTextEdit*>("mojibakeOutput");
    auto* aiAnalyze = page.findChild<QAction*>("mojibakeAiAnalyze");
    input->setPlainText(damaged); analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 10000);
    auto* review = page.findChild<QAction*>("mojibakeAiReview");
    QVERIFY(review && !review->isVisible());
    QVERIFY(page.findChild<QLabel*>("mojibakeStatus")->text().contains(QString::fromUtf8("受损的 GBK")));
    QVERIFY(page.findChild<QLabel*>("mojibakeStatus")->text().contains(QString::fromUtf8("无法可靠")));  // heavy damage: no AI promise
    // An undamaged original beats any repair of what was pasted.
    {
        const auto* status = page.findChild<QLabel*>("mojibakeStatus");
        QVERIFY(status->text().contains(QString::fromUtf8("请先找找原文件")));
        QTRY_VERIFY(status->height() >= status->heightForWidth(status->width()));  // not cut off
    }
    QVERIFY(output->toPlainText().contains(QChar(0x25a1)));
    QVERIFY(page.findChild<QLabel*>("mojibakeEvidenceStats")->text().contains(QString::fromUtf8("丢失")));
    QVERIFY(aiAnalyze->text().contains(QString::fromUtf8("AI 精修")));
    // Most characters of this sentence lost every byte: the hint says AI will not make it accurate.
    QVERIFY(page.findChild<QLabel*>("mojibakeAiHint")->text().contains(QString::fromUtf8("损坏严重")));
    {
        mojibake::LossyRecovery light; light.text = QString(10, u'字'); light.unknown = 1;
        QVERIFY(MojibakeAi::heavyDamageWarning(light).isEmpty());
        light.unknown = 5;
        QVERIFY(MojibakeAi::heavyDamageWarning(light).contains("50%"));
        QVERIFY(MojibakeAi::heavyDamageWarning(mojibake::LossyRecovery{}).isEmpty());
    }
    QVERIFY(testui::saveUiShot(&page, "mojibake-lossy.png"));
    // Default mode is WholeSection (Route A): sends raw damaged sections and realigns replies.
    openAiOptions(page, "mojibake");
    auto* aiMode = page.findChild<ElaComboBox*>("mojibakeAiMode");
    auto* aiReasoning = page.findChild<ElaComboBox*>("mojibakeAiReasoning");
    auto* polish = page.findChild<QAction*>("mojibakeAiPolish");
    QVERIFY(aiMode && aiMode->isVisible() && aiMode->currentIndex() == 0);
    // Asking three times and voting is offered, but only on request, and says what it costs.
    {
        auto* attempts = page.findChild<ElaComboBox*>("mojibakeAiAttempts");
        const auto* hint = page.findChild<QLabel*>("mojibakeAiHint");
        QVERIFY(attempts && attempts->isVisible() && attempts->currentIndex() == 0);
        QCOMPARE(attempts->itemText(1), QString::fromUtf8("请求 3 次并投票"));
        QCOMPARE(attempts->count(), 4);
        QCOMPARE(attempts->itemText(3), QString::fromUtf8("请求 10 次并投票"));
        QVERIFY(!hint->text().contains(QString::fromUtf8("投票会")));
        attempts->setCurrentIndex(1);
        QVERIFY(hint->text().contains(QString::fromUtf8("约为 3 倍")));
        QTRY_VERIFY2(hint->height() >= hint->heightForWidth(hint->width()), qPrintable(QStringLiteral("hint %1 px, needs %2").arg(hint->height()).arg(hint->heightForWidth(hint->width()))));  // not cut off
        QVERIFY(testui::saveUiShot(&page, "mojibake-lossy-vote.png"));
        attempts->setCurrentIndex(3);
        QVERIFY(hint->text().contains(QString::fromUtf8("约为 10 倍")) && hint->text().contains(QString::fromUtf8("至少 3 次回复一致")));
        aiMode->setCurrentIndex(1);
        QVERIFY(!attempts->isVisible());
        aiMode->setCurrentIndex(0);
        attempts->setCurrentIndex(0);
    }
    QVERIFY(aiReasoning && !aiReasoning->isVisible()); // unknown mock endpoint hides reasoning selector
    QVERIFY(polish && !polish->isVisible());
    // Expected results follow the configured model; only measured setups get figures.
    {
        using Mode = MojibakeAi::RefinementMode;
        const auto hint = page.findChild<QLabel*>("mojibakeAiHint");
        QVERIFY(hint->text().contains(QString::fromUtf8("尚未实测")));
        const auto expect = [](const char* url, const char* model, const bool thinking, const Mode mode, const char* effort = "low") {
            return MojibakeAi::modelExpectation({.baseUrl = url, .model = model, .thinking = thinking, .reasoningEffort = effort}, mode);
        };
        const auto measured = QString::fromUtf8("8–55%");
        QVERIFY(expect("https://api.deepseek.com", "deepseek-flash", true, Mode::WholeSection).contains(measured));
        QVERIFY(expect("https://api.deepseek.com", "deepseek-flash", true, Mode::MarkedUnits).contains(QString::fromUtf8("整段语义对齐")));
        QVERIFY(expect("https://api.deepseek.com", "deepseek-flash", false, Mode::WholeSection).contains(QString::fromUtf8("3–46%")));
        QVERIFY(expect("https://api.xiaomimimo.com/v1", "mimo-v2.6-flash", true, Mode::WholeSection).contains(QString::fromUtf8("1–32%")));
        QVERIFY(expect("https://api.moonshot.cn/v1", "kimi-k3.2-flash", false, Mode::WholeSection).contains(QString::fromUtf8("9–58%")));
        QVERIFY(expect("https://api.moonshot.cn/v1", "kimi-k3.2-flash", false, Mode::WholeSection, "max").contains(QString::fromUtf8("尚未")));
        QVERIFY(expect("https://dashscope.aliyuncs.com/compatible-mode/v1", "qwen3.8-flash", false, Mode::WholeSection).contains(QString::fromUtf8("9–42%")));
        QVERIFY(expect("https://open.bigmodel.cn/api/paas/v4", "glm-5.3-flash", false, Mode::WholeSection).contains(QString::fromUtf8("输出上限")));
        const auto unmeasured = expect("https://example.com/v1", "unknown", false, Mode::WholeSection);
        QVERIFY(unmeasured.contains(QString::fromUtf8("尚未实测")));
        QCOMPARE(expect("https://example.com/v1", "deepseek-flash", true, Mode::WholeSection), unmeasured);
        QCOMPARE(expect("https://api.deepseek.com", "deepseek-other", true, Mode::WholeSection), unmeasured);
        QCOMPARE(expect("https://api.xiaomimimo.com/v1", "mimo-v2.6-pro-ultraspeed", true, Mode::WholeSection), unmeasured);
    }
    // The measured model says plainly which reasoning option to use; others claim nothing.
    {
        const auto hintFor = [](const char* model, const char* effort) { return MojibakeAi::reasoningHint({.baseUrl = "https://api.deepseek.com", .model = model, .thinking = true, .reasoningEffort = effort}); };
        QVERIFY(hintFor("deepseek-flash", "low").contains(QString::fromUtf8("推荐")));
        for (const auto* effort : {"high", "max"}) QVERIFY(hintFor("deepseek-flash", effort).contains(QString::fromUtf8("几乎不比「低」修得多")));
        QVERIFY(!hintFor("deepseek-other", "high").contains(QString::fromUtf8("推荐")) && !hintFor("deepseek-other", "high").contains(QString::fromUtf8("建议")));
    }
    // The advice on models: from the AI options, or from the bar before anything is set up.
    {
        auto* advice = page.findChild<QPushButton*>("mojibakeAiAdvice");
        QVERIFY(advice && advice->isVisible() && !page.findChild<QPushButton*>("mojibakeAiAdviceBar")->isVisible());
        bool seen = false;
        QTimer::singleShot(200, &page, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) dialog = page.findChild<QDialog*>("aiModelAdvice");
            if (!dialog) return;
            const auto* table = dialog->findChild<QLabel*>("aiModelAdviceTable");
            seen = table && table->text().contains("kimi-k3.2-flash") && table->text().contains("qwen3.8-flash") && table->text().contains(QString::fromUtf8("首选"));
            for (const auto* l : dialog->findChildren<QLabel*>()) seen = seen && l->height() >= l->heightForWidth(l->width());  // not cut off
            testui::saveUiShot(dialog, "ai-model-advice.png");
            dialog->reject();
        });
        advice->click();
        QVERIFY(seen);
    }
    // Verify reasoning hints across provider tiers without network calls.
    QVERIFY(MojibakeAi::reasoningHint({.baseUrl = "https://example.com/v1", .model = "unknown"}).isEmpty());
    QVERIFY(MojibakeAi::reasoningHint({.baseUrl = "https://api.deepseek.com", .model = "deepseek-flash", .thinking = false}).contains(QString::fromUtf8("思考已关闭")));
    QVERIFY(MojibakeAi::reasoningHint({.baseUrl = "https://api.deepseek.com", .model = "deepseek-flash", .thinking = true, .reasoningEffort = "high"}).contains(QString::fromUtf8("高")));
    QVERIFY(MojibakeAi::reasoningHint({.baseUrl = "https://api.xiaomimimo.com/v1", .model = "mimo-v2.6-flash", .thinking = true}).contains(QString::fromUtf8("限额思考")));
    {
        const auto local = mojibake::LossyGbkRecovery::recover(damaged);
        QCOMPARE(local.text.size(), truth.size());  // Qt's decoder replaces per byte: counts are exact
        const auto secChunks = MojibakeAi::sectionChunks(local);
        const auto unitChunks = MojibakeAi::refinementChunks(local);
        bool injectPolishGap = true;
        server.onRequest = [&, local, secChunks, unitChunks, injectPolishGap](const QByteArray& body) mutable {
            const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
            const auto request = QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
            const QString task = request.value("task").toString();
            if (task == "lossy_gbk_section") {
                const auto& chunk = secChunks.at(request.value("chunk").toInt() - 1);
                // Return a partial Pass 1 reply once so the Residual Polish button is exercised too.
                QString pass1 = truth.mid(chunk.textBegin, chunk.textEnd - chunk.textBegin);
                if (injectPolishGap) {
                    injectPolishGap = false;
                    const qsizetype uIdx = local.evidence.indexOf(static_cast<char>(mojibake::CharEvidence::Unknown), chunk.textBegin);
                    if (uIdx >= chunk.textBegin && uIdx < chunk.textEnd) pass1[uIdx - chunk.textBegin] = QChar(mojibake::LossyGbkRecovery::UnknownMark);
                }
                server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                    {"status", "recovered"}, {"confidence", "high"}, {"reason", "Section."},
                    {"recovered_text", pass1}
                }).toJson(QJsonDocument::Compact)));
                return;
            }
            if (task == "lossy_gbk_polish") {
                const auto& chunk = secChunks.at(request.value("chunk").toInt() - 1);
                server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                    {"status", "recovered"}, {"confidence", "high"}, {"reason", "Polished."},
                    {"recovered_text", truth.mid(chunk.textBegin, chunk.textEnd - chunk.textBegin)}
                }).toJson(QJsonDocument::Compact)));
                return;
            }
            const auto& chunk = unitChunks.at(request.value("chunk").toInt() - 1);
            if (!spanReplies) {
                server.response = TestHttpServer::success(truth.mid(chunk.textBegin, chunk.textEnd - chunk.textBegin));
                return;
            }
            const auto units = mojibake::LossyGbkRecovery::repairUnits(local, chunk.textBegin, chunk.textEnd, MojibakeAi::UnitCharacters);
            QJsonObject fills;
            for (qsizetype k = 0; k < units.size(); ++k) fills.insert(QString::number(k + 1), truth.mid(units[k].textBegin, units[k].textEnd - units[k].textBegin));
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"status", "recovered"}, {"confidence", "medium"},
                {"reason", "Context."}, {"fills", fills}}).toJson(QJsonDocument::Compact)));
        };
    }
    aiAnalyze->trigger();
    auto* aiCard = page.findChild<QPushButton*>("mojibakeAiCandidate");
    QTRY_VERIFY2_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), qPrintable(page.findChild<QLabel*>("mojibakeAiStatus")->text()), 10000);
    QVERIFY(aiCard->isEnabled() && aiCard->isChecked());
    QCOMPARE(server.requests, MojibakeAi::chunkCount(mojibake::LossyGbkRecovery::recover(damaged), MojibakeAi::RefinementMode::WholeSection));
    QVERIFY(server.lastBody.contains("lossy_gbk_section") && server.lastBody.contains("\\\"damaged\\\""));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiStatus")->text().contains(QString::fromUtf8("校验")));
    // Residual Polish button appears when Pass 1 leaves □ or rejected positions, and clears them on click.
    QVERIFY(polish->isVisible());
    QVERIFY(polish->text().contains(QString::fromUtf8("残差补修")));
    polish->trigger();
    QTRY_VERIFY2_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), qPrintable(page.findChild<QLabel*>("mojibakeAiStatus")->text()), 10000);
    QVERIFY(server.lastBody.contains("lossy_gbk_polish"));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiStatus")->text().contains(QString::fromUtf8("残差补修完成")));
    QCOMPARE(output->toPlainText(), truth);
    QVERIFY(!polish->isVisible());
    // Switching to legacy span-by-span fills mode still works end-to-end.
    const int afterSection = server.requests;
    aiMode->setCurrentIndex(1);
    aiAnalyze->trigger();
    QTRY_VERIFY2_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), qPrintable(page.findChild<QLabel*>("mojibakeAiStatus")->text()), 10000);
    QCOMPARE(output->toPlainText(), truth);
    QCOMPARE(server.requests - afterSection, MojibakeAi::chunkCount(mojibake::LossyGbkRecovery::recover(damaged), MojibakeAi::RefinementMode::MarkedUnits));
    QVERIFY(server.lastBody.contains("glossary") && server.lastBody.contains("before") && server.lastBody.contains("after"));
    QVERIFY(server.lastBody.contains("lossy_gbk_units") && server.lastBody.contains("\\\"units\\\""));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiStatus")->text().contains(QString::fromUtf8("校验")));
    QVERIFY(review->isVisible());
    QCOMPARE(review->text(), QStringLiteral("用可读邻段复审…"));
    // Null inputs are ignored safely; clicking review opens the readable-context dialog and sends lossy_gbk_review.
    MojibakePage::requestReadableContext(nullptr, nullptr);
    const auto chunkedOnRequest = server.onRequest;
    server.onRequest = [&](const QByteArray&) {
        server.response = TestHttpServer::wrap(QStringLiteral(R"({"replacements":{}})"));
    };
    QTimer::singleShot(0, &page, [] {
        QDialog* dialog = nullptr;
        for (auto* w : QApplication::topLevelWidgets()) {
            if ((dialog = qobject_cast<QDialog*>(w)) && dialog->findChild<QPlainTextEdit*>("readableContextBefore")) break;
            dialog = nullptr;
        }
        QVERIFY(dialog);
        auto* before = dialog->findChild<QPlainTextEdit*>("readableContextBefore");
        auto* after = dialog->findChild<QPlainTextEdit*>("readableContextAfter");
        QVERIFY(before && after);
        auto* ok = dialog->findChild<ElaPushButton*>("readableContextStart");
        QVERIFY(dialog->findChild<ElaPushButton*>("dialogReject"));
        QVERIFY(ok && !ok->isEnabled());
        before->setPlainText(QString::fromUtf8("石板路尽头的老茶馆。"));
        after->setPlainText(QString::fromUtf8("茶香顺着巷口飘过来。"));
        QVERIFY(ok->isEnabled());
        ok->click();
    });
    review->trigger();
    QTRY_VERIFY2_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), qPrintable(page.findChild<QLabel*>("mojibakeAiStatus")->text()), 10000);
    QVERIFY(server.lastBody.contains("lossy_gbk_review") && server.lastBody.contains("neighbor_context"));
    QVERIFY(server.lastBody.contains(QByteArray("石板路尽头的老茶馆。")));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiStatus")->text().contains(QString::fromUtf8("复审完成")));
    QCOMPARE(output->toPlainText(), truth);
    server.onRequest = chunkedOnRequest;
    // A chunk is sent with the local text on both sides as read-only context.
    {
        const auto local = mojibake::LossyGbkRecovery::recover(damaged);
        const qsizetype begin = 10, end = 20;
        const auto request = MojibakeAi::refineRequest(local, begin, end, 2, 3, {QString::fromUtf8("石板路")});
        QCOMPARE(request.value("draft").toString(), mojibake::LossyGbkRecovery::markup(local, begin, end, MojibakeAi::Options));
        QCOMPARE(request.value("before").toString(), mojibake::LossyGbkRecovery::markup(local, 0, begin));
        QCOMPARE(request.value("after").toString(), mojibake::LossyGbkRecovery::markup(local, end, local.text.size()));
        QCOMPARE(request.value("glossary").toArray().first().toString(), QString::fromUtf8("石板路"));
        QCOMPARE(request.value("chunk").toInt(), 2);
    }
    QVERIFY(testui::saveUiShot(&page, "mojibake-lossy-ai.png"));
    // The file mode offers the same refinement and saves the AI text as a copy. This reply
    // rewrites the whole chunk instead of filling spans, as a model ignoring the protocol does:
    // it is still used, as a guide for the whole chunk.
    server.response = TestHttpServer::success(truth);
    spanReplies = false;
    const auto source = dir.filePath("damaged.txt"), copy = dir.filePath("repaired.txt");
    { QFile file(source); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(damaged.toUtf8()); }
    page.findChild<QPushButton*>("mojibakeFileMode")->click();
    auto* filePage = page.findChild<TextFileRecoveryPage*>();
    filePage->openFile(source);
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoveryAnalyze")->isEnabled(), 10000);
    QVERIFY(page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview")->toPlainText().contains(QChar(0x25a1)));
    QVERIFY(page.findChild<QLabel*>("fileRecoveryStatus")->text().contains(QString::fromUtf8("请先找找备份")));
    QVERIFY(testui::saveUiShot(&page, "file-recovery-lossy-reminder.png"));
    auto* fileAi = page.findChild<QAction*>("fileRecoveryAiAnalyze");
    auto* fileReview = page.findChild<QAction*>("fileRecoveryAiReview");
    QVERIFY(fileReview && !fileReview->isVisible());
    QVERIFY(fileAi->isEnabled());
    QVERIFY(page.findChild<QLabel*>("fileRecoveryAiHint")->text().contains(QString::fromUtf8("损坏严重")));
    fileAi->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!page.findChild<QPushButton*>("fileRecoveryAiCancel")->isVisible(), 10000);
    QVERIFY(fileReview->isVisible());
    QCOMPARE(page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview")->toPlainText(), truth);
    filePage->exportCopy(copy); QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoverySave")->isEnabled(), 5000);
    { QFile file(copy); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(QString::fromUtf8(file.readAll()), truth); }
    QVERIFY(testui::saveUiShot(&page, "file-recovery-lossy-ai.png"));
    // Verified model enables per-page reasoning selector, updates hint, and sends thinking on the wire.
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "mimo-v2.6-flash", .apiKey = "test-only-key", .thinking = false, .reasoningEffort = "off"}));
    page.findChild<QPushButton*>("mojibakeTextMode")->click();
    QVERIFY(!aiMode->isVisible());  // the options closed when the page was left
    openAiOptions(page, "mojibake");
    QVERIFY(aiReasoning->isVisible());
    QCOMPARE(aiReasoning->currentData().toString(), QString("off"));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiHint")->text().contains(QString::fromUtf8("思考已关闭")));
    aiReasoning->setCurrentIndex(aiReasoning->findData("on"));
    QCOMPARE(aiReasoning->currentData().toString(), QString("on"));
    QVERIFY(page.findChild<QLabel*>("mojibakeAiHint")->text().contains(QString::fromUtf8("限额思考")));
    server.onRequest = [&](const QByteArray&) {
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"status", "recovered"}, {"confidence", "high"}, {"reason", "Section."}, {"recovered_text", truth}
        }).toJson(QJsonDocument::Compact)));
    };
    aiMode->setCurrentIndex(0);
    aiAnalyze->trigger();
    QTRY_VERIFY2_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), qPrintable(page.findChild<QLabel*>("mojibakeAiStatus")->text()), 10000);
    const auto sentWithThinking = QJsonDocument::fromJson(server.lastBody).object();
    QCOMPARE(sentWithThinking.value("thinking").toObject().value("type").toString(), QString("enabled"));
    QCOMPARE(sentWithThinking.value("max_completion_tokens").toInt(), ai::AiService::MiMoRepairMaxOutput);
}
// Stands in for the browser.
class OpenedUrls : public QObject
{
    Q_OBJECT
public:
    OpenedUrls() { QDesktopServices::setUrlHandler("https", this, "open"); }
    ~OpenedUrls() override { QDesktopServices::unsetUrlHandler("https"); }
    QList<QUrl> urls;
public slots:
    void open(const QUrl& url) { urls << url; }
};
void TestUi::foundSourceWorkflow()
{
    OpenedUrls browser;
    QTemporaryDir dir; AppSettings settings(dir.filePath("found-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    TestHttpServer server;
    const QString first = QString::fromUtf8("那天傍晚下着小雨，我撑着伞走过旧城区的石板路。街角的面包店还亮着灯，老板正把最后几个面包装进纸袋。");
    const QString second = QString::fromUtf8("我在门口站了一会儿，听见屋檐上的雨水一滴一滴落进铁桶里，忽然想起许多年前的那个夏天。");
    const QString truth = first + second;
    const QString other = QString::fromUtf8("果园在山坡的南面，每年秋天请十几个工人来摘苹果。今年雨水少，果子偏小，可是比往年甜。\n");
    QStringEncoder gbk("GBK"); QStringDecoder utf8(QStringConverter::Utf8);
    const QString damaged = utf8(gbk(truth));
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1100, 1000); page.show();
    auto* input = page.findChild<ElaPlainTextEdit*>("mojibakeInput");
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    auto* output = page.findChild<ElaPlainTextEdit*>("mojibakeOutput");
    auto* paste = page.findChild<QPushButton*>("mojibakeFoundSource");
    auto* card = page.findChild<QPushButton*>("mojibakeFoundCandidate");
    QVERIFY(paste && !paste->isVisible() && card && !card->isVisible());
    input->setPlainText(damaged); analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 10000);
    QVERIFY(paste->isVisible());
    const QString local = output->toPlainText();
    QVERIFY(local.contains(QChar(0x25a1)));
    // Opens the dialog with button, runs steps in it and closes it.
    const auto withDialog = [&](QPushButton* button, const std::function<void(FoundSourceDialog*)>& steps) {
        bool ran = false;
        QTimer::singleShot(0, &page, [&] {
            auto* dialog = page.findChild<FoundSourceDialog*>();
            if (!dialog) for (auto* w : QApplication::topLevelWidgets()) if (auto* d = qobject_cast<FoundSourceDialog*>(w)) dialog = d;
            if (!dialog) return;
            ran = true; steps(dialog);
            if (dialog->isVisible()) dialog->reject();
        });
        button->click();
        QVERIFY(ran);
    };
    const auto parts = [](const FoundSourceDialog* d) {
        return std::tuple{d->findChild<QPlainTextEdit*>("foundSourceText"), d->findChild<QPushButton*>("foundSourceUse"), d->findChild<QLabel*>("foundSourceStatus")};
    };
    // Unrelated text cannot be used, and a match no longer counts once the text is edited. Cancelling changes nothing.
    withDialog(paste, [&](FoundSourceDialog* dialog) {
        const auto [text, use, status] = parts(dialog);
        QVERIFY(!use->isEnabled());
        text->setPlainText(other);
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QString::fromUtf8("没有任何部分")), 5000);
        QVERIFY(!use->isEnabled());
        text->setPlainText(truth);
        QTRY_VERIFY_WITH_TIMEOUT(use->isEnabled(), 5000);
        QVERIFY(status->text().contains(QString::fromUtf8("吻合")) && status->text().contains(QString::fromUtf8("不等于确认")));
        text->setPlainText(other);
        QVERIFY(!use->isEnabled());
    });
    QVERIFY(!card->isVisible());
    QCOMPARE(output->toPlainText(), local);
    // Searching: only surviving phrases are suggested, and nothing leaves before the button is pressed.
    withDialog(paste, [&](FoundSourceDialog* dialog) {
        auto* query = dialog->findChild<QLineEdit*>("foundSourceQuery");
        auto* go = dialog->findChild<QPushButton*>("foundSourceSearch");
        auto* others = dialog->findChild<QPushButton*>("foundSourceOtherPhrases");
        auto* engine = dialog->findChild<QComboBox*>("foundSourceEngine");
        QVERIFY(query && go && others && engine);
        QVERIFY(query->text().isEmpty() && !go->isEnabled() && !others->isVisible());  // too little survived to search with
        engine->setCurrentIndex(1);
        QVERIFY(browser.urls.isEmpty());
        const auto edited = QString::fromUtf8("\"雨水\" a+b&c=d#e 100%");
        query->setText(edited);
        const auto [text, use, status] = parts(dialog);
        text->setPlainText(truth); QTRY_VERIFY_WITH_TIMEOUT(use->isEnabled(), 5000);
        query->setFocus(); QTest::keyClick(query, Qt::Key_Return);  // searches; does not use the text
        QVERIFY(dialog->isVisible());
        QCOMPARE(browser.urls.size(), 1);
        QCOMPARE(browser.urls[0].host(), QString("www.baidu.com"));
        QCOMPARE(browser.urls[0].fragment(), QString());
        QCOMPARE(QUrl::fromPercentEncoding(browser.urls[0].query(QUrl::FullyEncoded).toLatin1()), "wd=" + edited);
        QCOMPARE(browser.urls[0].query(QUrl::FullyEncoded).count('&'), 0);
        query->setText("  "); QVERIFY(!go->isEnabled());
    });
    QCOMPARE(output->toPlainText(), local);
    // A longer text has more phrases to try, one set after the other and round again.
    {
        const auto longer = truth + other + QString::fromUtf8("小猫在屋顶上看着远处的山，一直到天黑才慢慢走回家。大家都说今年的雪来得很早，山路也不好走。");
        FoundSourceDialog dialog(std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(QString(utf8(gbk(longer))))), false, {}, &page);
        dialog.setVisible(true);
        auto* query = dialog.findChild<QLineEdit*>("foundSourceQuery");
        auto* others = dialog.findChild<QPushButton*>("foundSourceOtherPhrases");
        QVERIFY(others->isVisible());
        const auto suggested = query->text();
        QVERIFY(!suggested.isEmpty() && dialog.findChild<QPushButton*>("foundSourceSearch")->isEnabled());
        for (const auto& phrase : suggested.split('"', Qt::SkipEmptyParts)) QVERIFY2(phrase == " " || longer.contains(phrase), qPrintable(phrase));
        others->click(); QVERIFY(!query->text().isEmpty() && query->text() != suggested);
        for (int i = 0; i < FoundSourceDialog::SearchSets && query->text() != suggested; ++i) others->click();
        QCOMPARE(query->text(), suggested);
        QVERIFY(testui::saveUiShot(&dialog, "found-source-search.png"));
        QCOMPARE(browser.urls.size(), 1);
    }
    // Only the second half was found, among other text: it is filled in and the first half stays as it was.
    withDialog(paste, [&](FoundSourceDialog* dialog) {
        const auto [text, use, status] = parts(dialog);
        text->setPlainText(other + second + '\n' + other);
        QTRY_VERIFY_WITH_TIMEOUT(use->isEnabled(), 5000);
        QVERIFY(status->height() >= status->heightForWidth(status->width()));
        QVERIFY(testui::saveUiShot(dialog, "found-source-dialog.png"));
        use->click();
    });
    QVERIFY(card->isVisible() && card->isChecked());
    QVERIFY(output->toPlainText().contains(second.mid(4, second.size() - 8)));
    QCOMPARE(output->toPlainText().left(first.size() - 4), local.left(first.size() - 4));
    QVERIFY(page.findChild<QLabel*>("mojibakeEvidenceStats")->text().contains(QString::fromUtf8("来自原文")));
    QVERIFY(page.findChild<ElaPlainTextEdit*>("mojibakeProcess")->toPlainText().contains(QString::fromUtf8("补进本地结果")));
    for (const bool dark : {false, true})
        for (const auto e : {mojibake::CharEvidence::Partial, mojibake::CharEvidence::Guided, mojibake::CharEvidence::Agreed, mojibake::CharEvidence::Majority, mojibake::CharEvidence::Minority, mojibake::CharEvidence::Unknown})
        {
            QVERIFY(EvidenceView::color(EvidenceView::FoundMark, dark) != EvidenceView::color(static_cast<char>(e), dark));
            QVERIFY(EvidenceView::color(EvidenceView::DoubtMark, dark) != EvidenceView::color(static_cast<char>(e), dark));
        }
    QString copied; page.setClipboardWriter([&](const QString& text) { copied = text; return true; });
    page.findChild<QPushButton*>("mojibakeCopy")->click();
    QCOMPARE(copied, output->toPlainText());
    {
        const auto mode = eTheme->getThemeMode();
        const auto restore = qScopeGuard([mode] { eTheme->setThemeMode(mode); });
        eTheme->setThemeMode(ElaThemeType::Light); QCoreApplication::processEvents();
        QVERIFY(testui::saveUiShot(&page, "found-source-light.png"));
        eTheme->setThemeMode(ElaThemeType::Dark); QCoreApplication::processEvents();
        QVERIFY(testui::saveUiShot(&page, "found-source-dark.png"));
    }
    QCOMPARE(server.requests, 0);  // nothing of this was sent
    // On top of an AI result: the AI got the second half wrong, the found text corrects it and the first half is kept.
    QString reply = truth;
    const auto draft = mojibake::LossyGbkRecovery::recover(damaged);
    QCOMPARE(draft.text.size(), truth.size());
    for (qsizetype i = first.size() + 4; i < truth.size() - 4; ++i)
        if (static_cast<mojibake::CharEvidence>(draft.evidence[i]) == mojibake::CharEvidence::Unknown) reply[i] = u'人';
    server.response = TestHttpServer::success(reply);
    page.findChild<QAction*>("mojibakeAiAnalyze")->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!page.findChild<QPushButton*>("mojibakeAiCancel")->isVisible(), 10000);
    auto* aiCard = page.findChild<QPushButton*>("mojibakeAiCandidate");
    QVERIFY(aiCard->isVisible() && card->isVisible());
    aiCard->click();
    QVERIFY(output->toPlainText() != truth);
    withDialog(paste, [&](FoundSourceDialog* dialog) {
        const auto [text, use, status] = parts(dialog);
        QVERIFY(text->toPlainText().contains(second));  // the earlier text is offered again
        QTRY_VERIFY_WITH_TIMEOUT(use->isEnabled(), 5000);
        use->click();
    });
    QVERIFY(card->isChecked());
    QCOMPARE(output->toPlainText(), truth);
    QVERIFY(page.findChild<ElaPlainTextEdit*>("mojibakeProcess")->toPlainText().contains(QString::fromUtf8("补进 AI 结果")));
    // Other input: the found text belongs to the old one.
    input->setPlainText(other);
    QVERIFY(!card->isVisible() && !paste->isVisible());
    // The file page offers the same and saves the completed text.
    const auto source = dir.filePath("damaged.txt"), saved = dir.filePath("repaired.txt");
    { QFile file(source); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(damaged.toUtf8()); }
    page.findChild<QPushButton*>("mojibakeFileMode")->click();
    auto* filePage = page.findChild<TextFileRecoveryPage*>();
    filePage->openFile(source);
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoveryAnalyze")->isEnabled(), 10000);
    auto* filePaste = page.findChild<QPushButton*>("fileRecoveryFoundSource");
    QVERIFY(filePaste->isVisible());
    withDialog(filePaste, [&](FoundSourceDialog* dialog) {
        const auto [text, use, status] = parts(dialog);
        text->setPlainText(truth);
        QTRY_VERIFY_WITH_TIMEOUT(use->isEnabled(), 5000);
        use->click();
    });
    QCOMPARE(page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview")->toPlainText(), truth);
    filePage->exportCopy(saved); QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoverySave")->isEnabled(), 5000);
    { QFile file(saved); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(QString::fromUtf8(file.readAll()), truth); }
}
void TestUi::modelListingWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("models.ini"));
    QVERIFY(settings.setLocale("en"));
    TestHttpServer server; server.response = R"({"data":[{"id":"model-a"},{"id":"model-b"}]})";
    SettingsPage page(settings);
    auto* url = page.findChild<ElaLineEdit*>("aiApiUrl");
    auto* key = page.findChild<ElaLineEdit*>("aiApiKey");
    auto* models = page.findChild<ElaComboBox*>("aiApiModel");
    auto* fetch = page.findChild<ElaPushButton*>("aiFetchModels");
    auto* effort = page.findChild<ElaComboBox*>("aiReasoningEffort");
    QVERIFY(effort); QVERIFY(!effort->isEnabled());
    url->setText("https://open.bigmodel.cn/api/paas/v4/"); models->setEditText("glm-5.3-flash");
    QVERIFY(effort->isEnabled()); effort->setCurrentIndex(effort->findData("high"));
    page.findChild<ElaPushButton*>("aiSaveSettings")->click();
    QCOMPARE(settings.aiConfiguration().reasoningEffort, QString("high"));
    QVERIFY(!settings.aiConfiguration().thinking);
    url->setText("https://api.deepseek.com"); models->setEditText("deepseek-flash");
    QVERIFY(effort->isEnabled()); QCOMPARE(effort->count(), 4);
    effort->setCurrentIndex(effort->findData("low"));
    page.findChild<ElaPushButton*>("aiSaveSettings")->click();
    QVERIFY(settings.aiConfiguration().thinking);
    QCOMPARE(settings.aiConfiguration().reasoningEffort, QString("low"));
    url->setText("https://api.xiaomimimo.com/v1"); models->setEditText("mimo-v2.6-flash");
    QVERIFY(effort->isEnabled()); QCOMPARE(effort->count(), 2);
    effort->setCurrentIndex(effort->findData("on"));
    page.findChild<ElaPushButton*>("aiSaveSettings")->click();
    QVERIFY(settings.aiConfiguration().thinking);
    QCOMPARE(settings.aiConfiguration().reasoningEffort, QString("on"));
    QCOMPARE(server.requests, 0);
    url->setText(server.url()); key->setText("test-only-key");
    models->setEditText("glm-5.3-flash");
    QVERIFY(!effort->isEnabled());
    models->setEditText("");
    QVERIFY(!effort->isEnabled());
    QVERIFY(models->isEditable()); QCOMPARE(server.requests, 0);
    fetch->click(); QTRY_COMPARE_WITH_TIMEOUT(models->count(), 2, 3000);
    QVERIFY(models->currentText().isEmpty());
    models->setCurrentIndex(1);
    page.findChild<ElaPushButton*>("aiSaveSettings")->click();
    QCOMPARE(settings.aiConfiguration().model, QString("model-b"));
    fetch->click(); QTRY_COMPARE_WITH_TIMEOUT(server.requests, 2, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(fetch->text(), QString("Fetch models"), 3000);
    QCOMPARE(models->currentText(), QString("model-b"));
    page.resize(850, 750); page.setAttribute(Qt::WA_DontShowOnScreen); page.show();
    QVERIFY(testui::saveUiShot(&page, "ai-model-list.png"));
    key->setText("changed-test-key"); QCOMPARE(models->count(), 0);
    QCOMPARE(models->currentText(), QString("model-b"));
    server.hold = true; fetch->click(); QTRY_COMPARE_WITH_TIMEOUT(server.requests, 3, 3000);
    url->setText(server.url() + "/other");
    QTRY_COMPARE_WITH_TIMEOUT(fetch->text(), QString("Fetch models"), 3000);
    QCOMPARE(models->count(), 0);
    models->setEditText("manual-model");
    QCOMPARE(models->currentText(), QString("manual-model"));
    // Voice API: an independent form that never inherits Text AI credentials.
    auto* voiceUrl = page.findChild<ElaLineEdit*>("voiceApiUrl");
    auto* voiceKey = page.findChild<ElaLineEdit*>("voiceApiKey");
    auto* voiceModels = page.findChild<ElaComboBox*>("voiceApiModel");
    auto* voiceFetch = page.findChild<ElaPushButton*>("voiceFetchModels");
    auto* voiceSave = page.findChild<ElaPushButton*>("voiceSaveSettings");
    auto* voiceStatus = page.findChild<QLabel*>("voiceApiStatus");
    QVERIFY(voiceUrl && voiceKey && voiceModels && voiceFetch && voiceSave && voiceStatus && voiceUrl != url);
    QVERIFY(!settings.hasVoiceConfiguration());
    QCOMPARE(voiceModels->currentText(), AppSettings::defaultVoiceModel()); // Never the text model.
    QCOMPARE(voiceUrl->text(), AppSettings::defaultVoiceBaseUrl());
    QVERIFY(voiceKey->text().isEmpty()); // Never prefills Text AI's key.
    QVERIFY(settings.voiceConfiguration().apiKey.isEmpty());
    // Editing Voice URL clears any unsaved key (including path-only changes).
    voiceKey->setText("unsaved-voice-key");
    voiceUrl->setText(AppSettings::defaultVoiceBaseUrl() + "/alt");
    QVERIFY(voiceKey->text().isEmpty());
    QVERIFY(!voiceStatus->text().isEmpty());
    TestHttpServer voiceServer;
    voiceServer.response = R"({"data":[{"id":"mimo-v2.6-flash"},{"id":"mimo-v2.5-tts"},{"id":"mimo-v2.5-tts-voicedesign"}]})";
    voiceKey->setText("another-unsaved-key");
    voiceUrl->setText(voiceServer.url());
    QVERIFY(voiceKey->text().isEmpty());
    QVERIFY(!voiceStatus->text().isEmpty());
    // Re-saving text API after voice URL was edited must not inject the text key into the voice form or config.
    QVERIFY(settings.setAiConfiguration(settings.aiConfiguration()));
    QVERIFY(voiceKey->text().isEmpty());
    QVERIFY(settings.voiceConfiguration().apiKey.isEmpty());
    voiceKey->setText("voice-test-key");
    voiceFetch->click(); QTRY_COMPARE_WITH_TIMEOUT(voiceModels->count(), 3, 3000);
    QCOMPARE(voiceModels->itemText(0), QString("mimo-v2.5-tts-voicedesign")); // Voice design models are listed first.
    QCOMPARE(voiceModels->currentText(), QString("mimo-v2.5-tts-voicedesign"));
    voiceServer.response = R"({"data":[{"id":"other-tts"},{"id":"Acme-Voice_Design-2"}]})";
    voiceFetch->click(); QTRY_COMPARE_WITH_TIMEOUT(voiceModels->itemText(0), QString("Acme-Voice_Design-2"), 3000);
    QCOMPARE(voiceModels->currentText(), QString("Acme-Voice_Design-2")); // A model this endpoint does not offer is replaced.
    voiceServer.response = R"({"data":[{"id":"text-only"}]})";
    voiceFetch->click(); QTRY_COMPARE_WITH_TIMEOUT(voiceModels->count(), 1, 3000);
    QCOMPARE(voiceModels->currentText(), QString("Acme-Voice_Design-2")); // Nothing suitable: keep the entered model.
    voiceSave->click();
    QVERIFY(settings.hasVoiceConfiguration());
    QCOMPARE(settings.voiceConfiguration().model, QString("Acme-Voice_Design-2"));
    QCOMPARE(settings.voiceConfiguration().apiKey, QString("voice-test-key"));
    QCOMPARE(settings.aiConfiguration().model, QString("model-b")); // The text API is untouched.
    QVERIFY(testui::saveUiShot(&page, "settings-voice-api.png"));
    // Text API: the saved key stays with the server it was saved for.
    server.hold = false;
    auto* save = page.findChild<ElaPushButton*>("aiSaveSettings");
    auto* status = page.findChild<QLabel*>("aiApiStatus");
    QVERIFY(save && status);
    url->setText(server.url()); key->setText("stored-key"); models->setEditText("model-b"); save->click();
    QCOMPARE(settings.aiConfiguration().apiKey, QString("stored-key"));
    url->setText(server.url() + "/other"); QCOMPARE(key->text(), QString("stored-key"));
    TestHttpServer elsewhere; elsewhere.response = server.response;
    url->setText(elsewhere.url());
    QVERIFY(key->text().isEmpty()); QVERIFY(!status->text().isEmpty());
    fetch->click(); QTRY_COMPARE_WITH_TIMEOUT(elsewhere.requests, 1, 3000);
    QVERIFY(!elsewhere.lastHeaders.contains("stored-key"));
    url->setText(server.url()); QCOMPARE(key->text(), QString("stored-key"));
    url->setText(elsewhere.url()); save->click();
    QVERIFY(settings.aiConfiguration().apiKey.isEmpty());
    key->setText("typed-key"); url->setText(server.url()); QCOMPARE(key->text(), QString("typed-key"));
}
void TestUi::textFileWaitsForAi()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("file-ai.ini")); QVERIFY(settings.setLocale("en"));
    TestHttpServer server; server.hold = true;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-model", .apiKey = "test-only-key"}));
    const auto first = dir.filePath("first.txt"), second = dir.filePath("second.txt");
    for (const auto& path : {first, second}) { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(QByteArray("plain text of ") + QFileInfo(path).fileName().toUtf8()); }
    TextFileRecoveryPage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 900); page.show();
    auto* ask = page.findChild<QAction*>("fileRecoveryAiAnalyze"); auto* preview = page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview");
    auto* other = page.findChild<QPushButton*>("fileRecoveryOther"); auto* cancel = page.findChild<QPushButton*>("fileRecoveryAiCancel");
    page.openFile(first); QTRY_VERIFY_WITH_TIMEOUT(ask->isEnabled(), 10000);
    ask->trigger(); QTRY_COMPARE_WITH_TIMEOUT(server.requests, 1, 5000);
    QVERIFY(!other->isEnabled());
    page.openFile(second); QTest::qWait(100);
    QVERIFY(preview->toPlainText().contains("first")); QVERIFY(cancel->isVisible());  // the AI is still at it
    cancel->click(); QTRY_VERIFY_WITH_TIMEOUT(other->isEnabled(), 5000);
    page.openFile(second); QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains("second"), 10000);
}
void TestUi::fileRecoveryWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("file-ui.ini")); QVERIFY(settings.setLocale("en"));
    const auto source = dir.filePath("input.log"), destination = dir.filePath("output.log");
    const QString text = "你好\r\nNBSP 😀\n";
    const auto original = mojibake::ByteEncodingAnalyzer::bom(mojibake::Encoding::Utf16LE) + *mojibake::EncodingConverter::encode(text, mojibake::Encoding::Utf16LE);
    { QFile file(source); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(original); }
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 1000); page.show();
    auto* pasted = page.findChild<ElaPlainTextEdit*>("mojibakeInput"); pasted->setPlainText("preserve pasted input");
    page.findChild<QPushButton*>("mojibakeFileMode")->click();
    auto* filePage = page.findChild<TextFileRecoveryPage*>(); QVERIFY(filePage);
    for (const char* comboName : {"fileRecoverySource", "fileRecoveryOutputEncoding"}) {
        auto* combo = page.findChild<QComboBox*>(comboName); QVERIFY(combo);
        const QStringList tail{"EUC-JP", "Windows-1251", "KOI8-R", "CP866", "CP437"};
        QVERIFY(combo->count() >= tail.size());
        for (int i = 0; i < tail.size(); ++i)
            QCOMPARE(combo->itemText(combo->count() - tail.size() + i), tail[i]);
    }
    auto* analyze = page.findChild<QPushButton*>("fileRecoveryAnalyze");
    auto* save = page.findChild<QPushButton*>("fileRecoverySave");
    auto* preview = page.findChild<ElaPlainTextEdit*>("fileRecoveryPreview");
    auto* details = page.findChild<ElaPlainTextEdit*>("fileRecoveryDetails");
    auto* status = page.findChild<QLabel*>("fileRecoveryStatus");
    filePage->openFile(source); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QVERIFY(preview->toPlainText().startsWith(QString::fromUtf8("你好"))); QVERIFY(save->isEnabled());
    QVERIFY(details->toPlainText().contains("UTF-16LE")); QVERIFY(details->toPlainText().contains("CRLF 1"));
    QVERIFY(testui::saveUiShot(&page, "file-recovery-preview.png"));
    filePage->exportCopy(destination); QTRY_VERIFY_WITH_TIMEOUT(save->isEnabled(), 5000);
    QVERIFY(status->text().contains("Created copy"));
    { QFile file(destination); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), mojibake::ByteEncodingAnalyzer::bom(mojibake::Encoding::Utf8) + text.toUtf8()); }
    filePage->exportCopy(source); QTRY_VERIFY_WITH_TIMEOUT(save->isEnabled(), 5000);
    QVERIFY(status->text().contains("never overwritten"));
    { QFile file(source); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), original); }
    QVERIFY(settings.setLocale("zh_CN")); QCoreApplication::processEvents();
    QCOMPARE(page.findChild<QPushButton*>("mojibakeFileMode")->text(), QString::fromUtf8("文本文件"));
    QCOMPARE(save->text(), QString::fromUtf8("另存修复副本…"));
    page.findChild<QPushButton*>("mojibakeTextMode")->click(); QCOMPARE(pasted->toPlainText(), QString("preserve pasted input"));
    const auto large = dir.filePath("large.txt"), largeCopy = dir.filePath("large-copy.txt");
    const QByteArray bytes(100 * 1024, 'a');
    { QFile file(large); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(bytes); }
    filePage->openFile(large); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QVERIFY(preview->toPlainText().size() <= 32768); QVERIFY(details->toPlainText().contains(QString::fromUtf8("完整候选")));
    filePage->exportCopy(largeCopy); QTRY_VERIFY_WITH_TIMEOUT(save->isEnabled(), 5000);
    { QFile file(largeCopy); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), bytes); }
}
void TestUi::filenameRecoveryWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("names-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    const auto root = dir.filePath("source"), output = dir.filePath("repaired");
    QVERIFY(QDir().mkpath(root + "/浣犲ソ"));
    { QFile f(root + "/浣犲ソ/浣犲ソ.txt"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("bytes stay unchanged\r\n"); }
    { QFile f(root + "/浣犲ソ/other.txt"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("other"); }
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 1000); page.show();
    auto* mode = page.findChild<QPushButton*>("mojibakeNameMode"); QCOMPARE(mode->text(), QString("文件名")); QCOMPARE(mode->toolTip(), QString("文件与文件夹名")); mode->click();
    auto* names = page.findChild<FilenameRecoveryPage*>(); QVERIFY(names);
    if (auto* combo = page.findChild<QComboBox*>("filenameFolderEncoding")) {
        const QStringList tail{"EUC-JP", "Windows-1251", "KOI8-R", "CP866", "CP437"};
        QVERIFY(combo->count() >= tail.size());
        for (int i = 0; i < tail.size(); ++i)
            QCOMPARE(combo->itemText(combo->count() - tail.size() + i), tail[i]);
    } else { QFAIL("filenameFolderEncoding missing"); }
    auto* rescan = page.findChild<QPushButton*>("filenameRescan");
    auto* exportButton = page.findChild<QPushButton*>("filenameExport");
    auto* tree = page.findChild<QTreeView*>("filenameTree");
    auto* details = page.findChild<ElaPlainTextEdit*>("filenameDetails");
    auto* field = page.findChild<ElaLineEdit*>("filenameProposedName");
    auto* status = page.findChild<QLabel*>("filenameStatus");
    names->scanDirectory(root); QTRY_VERIFY_WITH_TIMEOUT(rescan->isEnabled(), 5000); QVERIFY(exportButton->isEnabled());
    // One-click apply recommended & restore originals work cleanly on the scanned tree.
    page.findChild<QPushButton*>("filenameApplyRecommended")->click();
    QCOMPARE(tree->model()->index(0, 1).data().toString(), QString::fromUtf8("你好"));
    page.findChild<QPushButton*>("filenameRestoreOriginals")->click();
    QCOMPARE(tree->model()->index(0, 1).data().toString(), QString::fromUtf8("浣犲ソ"));
    const auto folder = tree->model()->index(0, 0); QCOMPARE(folder.data().toString(), QString("浣犲ソ"));
    auto choose = [&page](const QString& name) {
        for (int i = 1; i <= 5; ++i) {
            if (auto* b = page.findChild<QPushButton*>(QString("filenameCandidate%1").arg(i)); b->isEnabled() && b->toolTip() == name) {
                b->click(); return true;
            }
        }
        return false;
    };
    tree->setCurrentIndex(folder); QVERIFY(choose("你好"));
    QModelIndex file;
    for (int i = 0; i < tree->model()->rowCount(folder); ++i) {
        const auto index = tree->model()->index(i, 0, folder);
        if (index.data().toString() == "浣犲ソ.txt") file = index;
    }
    QVERIFY(file.isValid()); tree->setCurrentIndex(file); QVERIFY(choose("你好.txt"));
    QVERIFY(details->toPlainText().contains("你好/你好.txt"));
    field->setText("other.txt"); page.findChild<QPushButton*>("filenameApplyName")->click();
    QVERIFY(!exportButton->isEnabled()); QVERIFY(details->toPlainText().contains("名称冲突"));
    field->setText("../escape"); page.findChild<QPushButton*>("filenameApplyName")->click(); QVERIFY(!exportButton->isEnabled());
    QVERIFY(choose("你好.txt")); QVERIFY(exportButton->isEnabled());
    QVERIFY(testui::saveUiShot(&page, "filename-recovery-preview.png"));
    names->exportCopy(output); QTRY_VERIFY_WITH_TIMEOUT(rescan->isEnabled(), 5000);
    QVERIFY2(status->text().contains("已创建目录副本"), qPrintable(status->text()));
    { QFile f(output + "/你好/你好.txt"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("bytes stay unchanged\r\n")); }
    QVERIFY(QFileInfo::exists(root + "/浣犲ソ/浣犲ソ.txt")); QVERIFY(!QFileInfo::exists(root + "/你好"));
    names->exportCopy(output); QTRY_VERIFY_WITH_TIMEOUT(rescan->isEnabled(), 5000); QVERIFY2(status->text().contains("输出已存在"), qPrintable(status->text()));
    QVERIFY(settings.setLocale("en")); QCoreApplication::processEvents(); QCOMPARE(mode->text(), QString("Names")); QCOMPARE(mode->toolTip(), QString("File and folder names"));
    QCOMPARE(tree->model()->headerData(1, Qt::Horizontal).toString(), QString("Proposed name"));
}
void TestUi::clipboardSourceWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("clipboard-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 900); page.show();
    auto* mode = page.findChild<QPushButton*>("mojibakeClipboardMode"); QCOMPARE(mode->text(), QString("剪贴板")); mode->click();
    auto* clipboardPage = page.findChild<ClipboardSourcePage*>(); QVERIFY(clipboardPage);
    auto* input = page.findChild<ElaPlainTextEdit*>("mojibakeInput"); input->setPlainText("keep current input");
    auto* read = page.findChild<QPushButton*>("clipboardRead");
    auto* use = page.findChild<QPushButton*>("clipboardUse");
    auto* plain = page.findChild<QPushButton*>("clipboardPlain");
    auto* html = page.findChild<QPushButton*>("clipboardHtml");
    auto* details = page.findChild<ElaPlainTextEdit*>("clipboardDetails");
    auto* status = page.findChild<QLabel*>("clipboardStatus");
    QVERIFY(!use->isEnabled()); QVERIFY(status->text().contains("不会自动监听"));
    QMimeData mime; mime.setText("浣犲ソ"); mime.setHtml("<p>你好</p>"); mime.setData("text/rtf", "{not parsed}");
    clipboardPage->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000);
    QVERIFY(use->isEnabled()); QVERIFY(plain->isChecked()); QVERIFY(!html->isChecked());
    QVERIFY(status->text().contains("内容不同")); QVERIFY(details->toPlainText().contains("暂不解析")); QCOMPARE(input->toPlainText(), QString("keep current input"));
    html->click(); QVERIFY(html->isChecked()); QVERIFY(!plain->isChecked());
    QVERIFY(testui::saveUiShot(&page, "clipboard-source-preview.png"));
    use->click(); QCOMPARE(input->toPlainText(), QString("你好")); QCOMPARE(page.findChild<QStackedWidget*>("mojibakeSources")->currentIndex(), 0);
    QVERIFY(!page.findChild<QPushButton*>("mojibakeCandidate1")->isEnabled()); // Reading/importing does not start analysis.
    auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze"); analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(page.findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), QString("你好"));
    mode->click(); plain->click(); use->click(); QCOMPARE(input->toPlainText(), QString("浣犲ソ"));
    analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000); QCOMPARE(page.findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), QString("你好"));
    mode->click(); mime.setText(QString("ä½ å¥½")); mime.setHtml("<p>ä½&nbsp;å¥½</p>"); clipboardPage->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000);
    QVERIFY(details->toPlainText().contains("相同的 Unicode")); html->click(); use->click();
    QVERIFY(input->document()->toRawText().contains(QChar(0xa0))); analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    QCOMPARE(page.findChild<ElaPlainTextEdit*>("mojibakeOutput")->toPlainText(), QString("你好"));
    mode->click(); mime.clear(); mime.setHtml("<p>HTML only</p>"); clipboardPage->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000);
    QVERIFY(!plain->isEnabled()); QVERIFY(html->isChecked()); QVERIFY(use->isEnabled());
    mime.clear(); mime.setData("application/x-unknown", "opaque"); clipboardPage->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000); QVERIFY(!use->isEnabled());
    // Nothing usable opens the details, which must not push into each other.
    for (const QSize size : {QSize(1000, 900), QSize(1400, 900), QSize(640, 480)}) {
        page.resize(size); QTest::qWait(50);
        QVERIFY(details->isVisible());
        QVERIFY2(testui::squeezedParts(clipboardPage).isEmpty(), qPrintable(testui::squeezedParts(clipboardPage).join('\n')));
        QVERIFY(testui::saveUiShot(&page, qPrintable(QStringLiteral("clipboard-source-none-%1.png").arg(size.width()))));
    }
    page.resize(1000, 900);
    mime.setText(QString(100 * 1024, 'a')); clipboardPage->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000);
    QVERIFY(page.findChild<ElaPlainTextEdit*>("clipboardPlainPreview")->toPlainText().size() <= 32768); QVERIFY(details->toPlainText().contains("完整文本"));
    use->click(); QCOMPARE(input->toPlainText().size(), 100 * 1024);
    mode->click(); page.findChild<QPushButton*>("clipboardClear")->click(); QVERIFY(!use->isEnabled()); QCOMPARE(input->toPlainText().size(), 100 * 1024);
    QVERIFY(settings.setLocale("en")); QCoreApplication::processEvents(); QCOMPARE(mode->text(), QString("Clipboard")); QCOMPARE(read->text(), QString("Read clipboard"));
    page.resize(640, 480); QCoreApplication::processEvents(); QVERIFY(testui::saveUiShot(&page, "clipboard-source-small.png"));
    // A worker only owns captured values; destroying a page during extraction is safe.
    auto* closing = new ClipboardSourcePage(); mime.setHtml("<p>" + QString(200 * 1024, 'x') + "</p>"); closing->inspect(mime); delete closing;
}
void TestUi::diagnosticReportWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("report-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 1100); page.show();
    auto* input = page.findChild<ElaPlainTextEdit*>("mojibakeInput"); auto* analyze = page.findChild<QPushButton*>("mojibakeAnalyze");
    auto* report = page.findChild<DiagnosticReportWidget*>("textDiagnosticReport"); QVERIFY(report);
    auto* exportButton = report->findChild<QPushButton*>("diagnosticExport"); QVERIFY(!exportButton->isEnabled());
    input->setPlainText("浣犲ソ"); analyze->click(); QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 5000);
    page.findChild<QPushButton*>("mojibakeDetails")->click(); // The report sits with the recovery process.
    QVERIFY(exportButton->isEnabled()); QVERIFY(report->findChild<QLabel*>("diagnosticSummary")->text().contains("Unicode 文本"));
    const auto destination = dir.filePath("diagnostic.json"); QVERIFY(report->exportReport(destination));
    QVERIFY(report->findChild<QLabel*>("diagnosticExportStatus")->isVisible());
    { QFile file(destination); QVERIFY(file.open(QIODevice::ReadOnly)); const auto bytes = file.readAll(); QVERIFY(!bytes.contains(QString("浣犲ソ").toUtf8())); QCOMPARE(QJsonDocument::fromJson(bytes).object()["selected_candidate"].toInt(), 1); }
    page.findChild<QPushButton*>("mojibakeCandidate2")->click(); QVERIFY(report->exportReport(dir.filePath("alternative.json")));
    { QFile file(dir.filePath("alternative.json")); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(QJsonDocument::fromJson(file.readAll()).object()["selected_candidate"].toInt(), 2); }
    QVERIFY(!report->exportReport(destination)); input->setPlainText("changed"); QVERIFY(!exportButton->isEnabled());
    const auto source = dir.filePath("utf8.txt"); { QFile file(source); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(QString("正常文字").toUtf8()); }
    page.findChild<QPushButton*>("mojibakeFileMode")->click(); page.findChild<TextFileRecoveryPage*>()->openFile(source);
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("fileRecoveryAnalyze")->isEnabled(), 5000);
    auto* fileReport = page.findChild<DiagnosticReportWidget*>("fileDiagnosticReport"); QVERIFY(fileReport->findChild<QLabel*>("diagnosticSummary")->text().contains("原始文件字节"));
    QVERIFY(!fileReport->exportReport(source));
    page.findChild<QPushButton*>("mojibakeClipboardMode")->click(); QMimeData mime; mime.setText("normal");
    page.findChild<ClipboardSourcePage*>()->inspect(mime); QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("clipboardRead")->isEnabled(), 5000);
    auto* clipboardReport = page.findChild<DiagnosticReportWidget*>("clipboardDiagnosticReport");
    QVERIFY(clipboardReport->findChild<QLabel*>("diagnosticSummary")->text().contains("尚未运行"));
    page.findChild<QPushButton*>("clipboardClear")->click(); QVERIFY(!clipboardReport->findChild<QPushButton*>("diagnosticExport")->isEnabled());
    page.findChild<QPushButton*>("mojibakeNameMode")->click(); const auto root = dir.filePath("names"); QVERIFY(QDir().mkdir(root));
    { QFile file(root + "/浣犲ソ.txt"); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("body"); }
    page.findChild<FilenameRecoveryPage*>()->scanDirectory(root); QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton*>("filenameRescan")->isEnabled(), 5000);
    auto* nameReport = page.findChild<DiagnosticReportWidget*>("nameDiagnosticReport"); QVERIFY(nameReport->exportReport(dir.filePath("names.json")));
    auto* field = page.findChild<ElaLineEdit*>("filenameProposedName"); field->setText("CON.txt"); page.findChild<QPushButton*>("filenameApplyName")->click();
    QVERIFY(nameReport->findChild<QLabel*>("diagnosticSummary")->text().contains("操作受阻"));
    QVERIFY(testui::saveUiShot(&page, "diagnostic-report-preview.png"));
    QVERIFY(settings.setLocale("en")); QCoreApplication::processEvents(); QCOMPARE(nameReport->findChild<QPushButton*>("diagnosticExport")->text(), QString("Export diagnostic report…"));
    QVERIFY(nameReport->findChild<QLabel*>("diagnosticSummary")->text().contains("Blocked"));
}
void TestUi::batchFileRecoveryWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("batch-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    const QString root = dir.filePath("src"); QVERIFY(QDir().mkpath(root));
    const QString gbkText = QString::fromUtf8("批量文件转码界面测试内容，检验中文编码还原。");
    const auto gbkBytes = mojibake::EncodingConverter::encode(gbkText, mojibake::Encoding::Gbk);
    QVERIFY(gbkBytes.has_value());
    { QFile f(root + "/a_gbk.txt"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(*gbkBytes); }
    const QString cleanText = QString::fromUtf8("这段文字保存成了乱码，批量修复应当自动恢复。");
    const auto garbled = mojibake::EncodingConverter::decode(cleanText.toUtf8(), mojibake::Encoding::Latin1);
    QVERIFY(garbled.has_value());
    { QFile f(root + "/b_garbled.txt"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(garbled->toUtf8()); }
    { QFile f(root + "/c_bin.dat"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray("\x00\x01\x02\x03\x04\x05", 6)); }

    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 1000); page.show();
    auto* mode = page.findChild<QPushButton*>("mojibakeBatchMode");
    QVERIFY(mode); QCOMPARE(mode->text(), QString::fromUtf8("批量文件"));
    mode->click();
    auto* batch = page.findChild<BatchFileRecoveryPage*>();
    QVERIFY(batch);
    for (const char* comboName : {"batchSourceEncoding", "batchOutputEncoding"}) {
        auto* combo = batch->findChild<QComboBox*>(comboName); QVERIFY(combo);
        const QStringList tail{"EUC-JP", "Windows-1251", "KOI8-R", "CP866", "CP437"};
        QVERIFY(combo->count() >= tail.size());
        for (int i = 0; i < tail.size(); ++i)
            QCOMPARE(combo->itemText(combo->count() - tail.size() + i), tail[i]);
    }
    batch->scanDirectory(root);
    auto* exportBtn = batch->findChild<QPushButton*>("batchExport");
    QTRY_VERIFY_WITH_TIMEOUT(exportBtn->isEnabled(), 8000);
    QVERIFY(batch->findChild<QLabel*>("batchSummary")->text().contains("2"));
    QVERIFY(!batch->findChild<ElaPlainTextEdit*>("batchPreview")->toPlainText().isEmpty());

    // Select repaired only -> deselects plain GBK file, keeps garbled file.
    batch->findChild<QPushButton*>("batchSelectRepaired")->click();
    QVERIFY(batch->findChild<QLabel*>("batchSummary")->text().contains(QString::fromUtf8("已选 1 个转换")));
    // Select all text -> back to 2 files.
    batch->findChild<QPushButton*>("batchSelectAll")->click();
    QVERIFY(batch->findChild<QLabel*>("batchSummary")->text().contains(QString::fromUtf8("已选 2 个转换")));

    const QString out = dir.filePath("converted");
    batch->exportCopy(out);
    QTRY_VERIFY_WITH_TIMEOUT(batch->findChild<QLabel*>("batchStatus")->text().contains(QString::fromUtf8("已创建目录副本")), 8000);
    { QFile f(out + "/a_gbk.txt"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(QString::fromUtf8(f.readAll()), gbkText); }
    { QFile f(out + "/b_garbled.txt"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(QString::fromUtf8(f.readAll()), cleanText); }
    { QFile f(out + "/c_bin.dat"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("\x00\x01\x02\x03\x04\x05", 6)); }
    QVERIFY(settings.setLocale("en")); QCoreApplication::processEvents();
    QCOMPARE(mode->text(), QString("Batch files"));
}
void TestUi::zipArchiveRecoveryWorkflow()
{
    QTemporaryDir dir; AppSettings settings(dir.filePath("zip-ui.ini")); QVERIFY(settings.setLocale("zh_CN"));
    const QString zipPath = dir.filePath("mixed.zip");
    const auto sjisDir = mojibake::EncodingConverter::encode(QString::fromUtf8("日本語"), mojibake::Encoding::ShiftJis);
    const auto sjisFile = mojibake::EncodingConverter::encode(QString::fromUtf8("表示テスト.txt"), mojibake::Encoding::ShiftJis);
    const auto gbkFile = mojibake::EncodingConverter::encode(QString::fromUtf8("中文说明.txt"), mojibake::Encoding::Gbk);
    QVERIFY(sjisDir && sjisFile && gbkFile);

    // Build a minimal valid Store ZIP with mixed Shift-JIS + GBK entries.
    auto appendLE16 = [](QByteArray& b, quint16 v) { b.append(static_cast<char>(v & 0xFF)); b.append(static_cast<char>((v >> 8) & 0xFF)); };
    auto appendLE32 = [](QByteArray& b, quint32 v) { for (int i = 0; i < 4; ++i) b.append(static_cast<char>((v >> (i * 8)) & 0xFF)); };
    auto crc32Simple = [](const QByteArray& d) {
        quint32 c = 0xFFFFFFFFu;
        for (unsigned char byte : d) {
            c ^= byte;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
        }
        return c ^ 0xFFFFFFFFu;
    };
    QByteArray archive, cd;
    const QList<QPair<QByteArray, QByteArray>> items{
        {*sjisDir + '/' + *sjisFile, QByteArray("sjis data")},
        {*sjisDir + '/' + *gbkFile, QByteArray("gbk data")},
    };
    for (const auto& [name, data] : items) {
        const quint32 off = static_cast<quint32>(archive.size());
        const quint32 crc = crc32Simple(data);
        const quint32 sz = static_cast<quint32>(data.size());
        appendLE32(archive, 0x04034b50u); appendLE16(archive, 20); appendLE16(archive, 0); appendLE16(archive, 0);
        appendLE16(archive, 0); appendLE16(archive, 0); appendLE32(archive, crc); appendLE32(archive, sz); appendLE32(archive, sz);
        appendLE16(archive, static_cast<quint16>(name.size())); appendLE16(archive, 0); archive.append(name); archive.append(data);
        appendLE32(cd, 0x02014b50u); appendLE16(cd, 20); appendLE16(cd, 20); appendLE16(cd, 0); appendLE16(cd, 0);
        appendLE16(cd, 0); appendLE16(cd, 0); appendLE32(cd, crc); appendLE32(cd, sz); appendLE32(cd, sz);
        appendLE16(cd, static_cast<quint16>(name.size())); appendLE16(cd, 0); appendLE16(cd, 0); appendLE16(cd, 0);
        appendLE16(cd, 0); appendLE32(cd, 0); appendLE32(cd, off); cd.append(name);
    }
    const quint32 cdOff = static_cast<quint32>(archive.size()), cdSz = static_cast<quint32>(cd.size());
    archive.append(cd);
    appendLE32(archive, 0x06054b50u); appendLE16(archive, 0); appendLE16(archive, 0);
    appendLE16(archive, static_cast<quint16>(items.size())); appendLE16(archive, static_cast<quint16>(items.size()));
    appendLE32(archive, cdSz); appendLE32(archive, cdOff); appendLE16(archive, 0);
    { QFile f(zipPath); QVERIFY(f.open(QIODevice::WriteOnly)); QCOMPARE(f.write(archive), archive.size()); }

    MojibakePage page(nullptr, &settings); page.setAttribute(Qt::WA_DontShowOnScreen); page.resize(1000, 1000); page.show();
    auto* mode = page.findChild<QPushButton*>("mojibakeZipMode");
    QVERIFY(mode); QCOMPARE(mode->text(), QString("ZIP")); QCOMPARE(mode->toolTip(), QString::fromUtf8("ZIP 压缩包"));
    mode->click();
    auto* zipPage = page.findChild<ZipArchiveRecoveryPage*>();
    QVERIFY(zipPage);
    if (auto* combo = zipPage->findChild<QComboBox*>("zipFolderEncoding")) {
        const QStringList tail{"EUC-JP", "Windows-1251", "KOI8-R", "CP866", "CP437"};
        QVERIFY(combo->count() >= tail.size());
        for (int i = 0; i < tail.size(); ++i)
            QCOMPARE(combo->itemText(combo->count() - tail.size() + i), tail[i]);
    } else { QFAIL("zipFolderEncoding missing"); }
    zipPage->openArchive(zipPath);
    auto* exportBtn = zipPage->findChild<QPushButton*>("zipExport");
    QTRY_VERIFY_WITH_TIMEOUT(exportBtn->isEnabled(), 8000);
    auto* tree = zipPage->findChild<QTreeView*>("zipTree");
    QVERIFY(tree && tree->model()->rowCount() == 1);
    const auto folderIdx = tree->model()->index(0, 0);
    QCOMPARE(folderIdx.data().toString(), QString::fromUtf8("日本語"));
    QCOMPARE(tree->model()->rowCount(folderIdx), 2);

    const QString out = dir.filePath("extracted");
    zipPage->extractTo(out);
    QTRY_VERIFY_WITH_TIMEOUT(zipPage->findChild<QLabel*>("zipStatus")->text().contains(QString::fromUtf8("已安全解压至")), 8000);
    { QFile f(out + QString::fromUtf8("/日本語/表示テスト.txt")); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("sjis data")); }
    { QFile f(out + QString::fromUtf8("/日本語/中文说明.txt")); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("gbk data")); }
    QVERIFY(settings.setLocale("en")); QCoreApplication::processEvents();
    QCOMPARE(mode->toolTip(), QString("ZIP archive"));
}
#include "TestUiMojibake.moc"
