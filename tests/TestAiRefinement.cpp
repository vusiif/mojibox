#include <QTest>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFile>
#include <QRegularExpression>
#include <QStringConverter>
#include <memory>
#include "TestHttpServer.h"
#include "MojibakeAi.h"
#include "RepairHistory.h"
#include "services/AppSettings.h"

namespace {
std::shared_ptr<mojibake::LossyRecovery> fixture(const int count, const bool atomic = false) {
    auto local = std::make_shared<mojibake::LossyRecovery>();
    local->success = true;
    local->replacement = mojibake::Utf8Replacement::PerByte;
    for (int i = 0; i < count; ++i) {
        // ASCII survives; each unknown was a two-byte GBK character whose two
        // bytes became replacement characters. Each boundary is independent.
        for (const bool known : {true, false}) {
            const auto begin = local->source.size(), textBegin = local->text.size();
            local->source += known ? QString("A") : QString(2, QChar(0xfffd));
            local->bytes += known ? QByteArray("A") : QByteArray::fromHex("d6d0");
            local->text += known ? QChar('A') : QChar(mojibake::LossyGbkRecovery::UnknownMark);
            local->evidence += known ? 'E' : 'U';
            local->spans.append({begin, local->source.size(), textBegin, local->text.size()});
        }
    }
    if (atomic) {
        local->spans = {{0, local->source.size(), 0, local->text.size()}};
        local->bytes.clear(); // no trustworthy finer mapping available
    }
    local->count();
    return local;
}
QByteArray limitResponse() {
    return R"({"choices":[{"finish_reason":"length","message":{"content":""}}]})";
}
QJsonObject refinementPrompt(const QByteArray& body) {
    const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
    return QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
}
QByteArray fillResponse(const QByteArray& body) {
    const auto request = refinementPrompt(body);
    QJsonObject fills;
    for (const auto& value : request.value("units").toArray()) {
        const auto unit = value.toObject();
        fills.insert(unit.value("id").toString(), QString(unit.value("length").toInt(), QChar(0x4e2d)));
    }
    return TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
        {"status", "recovered"}, {"confidence", "medium"}, {"fills", fills}}).toJson(QJsonDocument::Compact)));
}
class TestAiRefinement : public QObject {
    Q_OBJECT
private slots:
    // Retries have their own test in TestAi; here a failure is final.
    void initTestCase() { ai::AiService::retryDelaysMs.clear(); }
    void boundedPlanning();
    void decoderBoundaries();
    void corpusPlanning();
    void crossingByteSuggestionsAreRejected();
    void readableContextReview();
    void outputLimitSplitsWithoutLosingText();
    void cappedCompleteFillsAreKept();
    void estimatesDoNotControlRequests();
    void repeatedReasoningStopsQueue();
    void splitBudgetIsFinite();
    void otherFailuresDoNotSplit();
    void oversizedAtomicSpanIsNotSent();
    void cancellationAndResume();
    void reviewKeepsTopUnchangedAlternative();
    void reviewMaximalSubpartOffsetDrift();
    void cancelDuringReviewAndImmediateRestart();
    void failChunkDuringReview();
    void protocolParsingAndRequestBuilders();
    void wholeSectionProtocolAndDriftRecovery();
    void wholeSectionSplitsOnOutputLimit();
    void residualPolishImprovesAndGuardsRegression();
    void deepGuessFillsWhatIsLeft();
    void deepGuessStopsAndGoesOn();
    void findsDoubtfulMarks();
    void deepGuessReadsDoubtfulMarksAgain();
    void interruptedReadingGoesOn();
    void deepGuessMayChangeTheLength();
    void deepGuessRewordsWrongGuesses();
    void sectionsAreVoted();
    void voteSurvivesFailuresAndResumes();
    void partialReplies();
    void draftsFollowTheAnswer();
    void interruptedAnswersAreKept();
    void splitChunkKeepsParentPartialWhenChildrenFail();
};
void TestAiRefinement::boundedPlanning() {
    const auto local = fixture(150);
    const auto chunks = MojibakeAi::refinementChunks(*local);
    QVERIFY(chunks.size() > 3);
    QCOMPARE(MojibakeAi::chunkCount(*local), static_cast<int>(chunks.size()));
    qsizetype sourceAt = 0, textAt = 0;
    for (const auto& chunk : chunks) {
        QCOMPARE(chunk.damagedBegin, sourceAt); QCOMPARE(chunk.textBegin, textAt);
        sourceAt = chunk.damagedEnd; textAt = chunk.textEnd;
        const auto units = mojibake::LossyGbkRecovery::repairUnits(*local, chunk.textBegin, chunk.textEnd, MojibakeAi::UnitCharacters);
        QVERIFY(units.size() <= MojibakeAi::MaxUnitsPerRequest);
        int characters = 0;
        for (const auto& unit : units) characters += unit.maxLength;
        QVERIFY(characters <= MojibakeAi::MaxUncertainCharacters);
    }
    QCOMPARE(sourceAt, local->source.size()); QCOMPARE(textAt, local->text.size());
}
void TestAiRefinement::decoderBoundaries() {
    for (const auto replacement : {mojibake::Utf8Replacement::PerByte, mojibake::Utf8Replacement::MaximalSubpart}) {
        for (const auto& raw : {QByteArray::fromHex("e4b8b0ae"), QByteArray::fromHex("d6e4b8d0")}) {
            mojibake::LossyRecovery local;
            local.bytes = raw; local.replacement = replacement;
            QStringDecoder gbk("GBK"); local.text = gbk(raw);
            local.evidence = QByteArray(local.text.size(), 'U');
            local.source = mojibake::LossyGbkRecovery::lossyUtf8(raw, replacement);
            const auto pieces = mojibake::LossyGbkRecovery::independentSpans(local, 1);
            QVERIFY(!pieces.isEmpty());
            qsizetype atText = 0, atSource = 0;
            for (const auto& piece : pieces) {
                QCOMPARE(piece.textBegin, atText); QCOMPARE(piece.damagedBegin, atSource);
                const auto bytes = raw.mid(2 * piece.textBegin, 2 * (piece.textEnd - piece.textBegin));
                QCOMPARE(mojibake::LossyGbkRecovery::lossyUtf8(bytes, replacement), local.source.mid(piece.damagedBegin, piece.damagedEnd - piece.damagedBegin));
                atText = piece.textEnd; atSource = piece.damagedEnd;
            }
            QCOMPARE(atText, local.text.size()); QCOMPARE(atSource, local.source.size());
            if (raw == QByteArray::fromHex("e4b8b0ae") || replacement == mojibake::Utf8Replacement::MaximalSubpart)
                QCOMPARE(pieces.size(), 1); // cannot cut a surviving sequence or a maximal-subpart replacement
            else QCOMPARE(pieces.size(), 2);
        }
    }
}
void TestAiRefinement::corpusPlanning() {
    QFile file(QString::fromUtf8(TEST_DATA_DIR) + QString::fromUtf8("/corpus/国史作业/ground_truth.txt"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QString truth = QString::fromUtf8(file.readAll());
    if (truth.startsWith(QChar(0xfeff))) truth.remove(0, 1);
    QStringEncoder gbk("GBK");
    const QByteArray bytes = gbk(truth);
    const auto local = mojibake::LossyGbkRecovery::recover(mojibake::LossyGbkRecovery::lossyUtf8(bytes, mojibake::Utf8Replacement::PerByte));
    QVERIFY(local.success);
    const auto all = mojibake::LossyGbkRecovery::repairUnits(local, 0, local.text.size(), MojibakeAi::UnitCharacters);
    const auto chunks = MojibakeAi::refinementChunks(local);
    qsizetype at = 0, sourceAt = 0, unitAt = 0;
    for (const auto& chunk : chunks) {
        QCOMPARE(chunk.textBegin, at); QCOMPARE(chunk.damagedBegin, sourceAt);
        at = chunk.textEnd; sourceAt = chunk.damagedEnd;
        const auto units = mojibake::LossyGbkRecovery::repairUnits(local, chunk.textBegin, chunk.textEnd, MojibakeAi::UnitCharacters);
        QVERIFY(units.size() <= MojibakeAi::MaxUnitsPerRequest);
        int characters = 0;
        for (const auto& unit : units) {
            QVERIFY(unitAt < all.size());
            QCOMPARE(unit.textBegin, all[unitAt].textBegin); QCOMPARE(unit.textEnd, all[unitAt].textEnd);
            characters += unit.maxLength; ++unitAt;
        }
        QVERIFY(characters <= MojibakeAi::MaxUncertainCharacters);
    }
    QCOMPARE(unitAt, all.size()); QCOMPARE(at, local.text.size()); QCOMPARE(sourceAt, local.source.size());
}
void TestAiRefinement::outputLimitSplitsWithoutLosingText() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    server.onRequest = [&](const QByteArray& body) { server.response = server.requests == 1 ? limitResponse() : fillResponse(body); };
    const auto local = fixture(4);
    QCOMPARE(MojibakeAi::chunkCount(*local), 1);
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 3); QCOMPARE(ai.progressMaximum(), 2); QCOMPARE(ai.progress(), 2);
    QCOMPARE(ai.text(), QString::fromUtf8("A中A中A中A中"));
    QVERIFY(ai.status().contains("all 2"));
    QVERIFY(ai.explanation().join(' ').contains("additional requests"));
}
void TestAiRefinement::crossingByteSuggestionsAreRejected() {
    auto local = std::make_shared<mojibake::LossyRecovery>();
    local->success = true; local->replacement = mojibake::Utf8Replacement::PerByte;
    local->bytes = QByteArray::fromHex("d6d0d6d0");
    local->source = QString(4, QChar(0xfffd)); local->text = QString(2, QChar(0x25a1));
    local->evidence = "UU"; local->spans = {{0, 4, 0, 2}}; local->count();
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    server.onRequest = [&](const QByteArray& body) {
        if (server.requests == 1) { server.response = limitResponse(); return; }
        const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
        const auto request = QJsonDocument::fromJson(messages.last().toObject().value("content").toString().toUtf8()).object();
        QStringDecoder gbk("GBK");
        const QString value = gbk(request.value("before").toString().isEmpty() ? QByteArray::fromHex("e4b8") : QByteArray::fromHex("b0ae"));
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"status", "recovered"}, {"confidence", "medium"}, {"fills", QJsonObject{{"1", value}}}}).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 3);
    QVERIFY(ai.text().contains(QChar(0x25a1))); // both hints together would create a new surviving UTF-8 character
    QVERIFY(ai.status().contains("1 of 2"));
}
void TestAiRefinement::readableContextReview() {
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    QList<QJsonObject> requests;
    server.onRequest = [&](const QByteArray& body) {
        requests.append(refinementPrompt(body));
        if (server.requests == 1) {
            server.response = fillResponse(body);
            return;
        }
        const QJsonObject alternatives{{"1", QJsonArray{"too long", QStringLiteral("么"), QStringLiteral("文")}},
                                       {"2", QJsonArray{QStringLiteral("么")}}};
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"replacements", alternatives}}).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings);
    QVERIFY(!ai.canReview());
    ai.refine(fixture(2));
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(server.requests, 1);
    QCOMPARE(ai.text(), QStringLiteral("A中A中"));
    QVERIFY(ai.canReview());
    QVERIFY(!requests.first().contains("neighbor_context"));
    ai.review({}, {});
    QCOMPARE(server.requests, 1);
    ai.review("Readable opening", "Readable ending");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(server.requests, 2);
    const auto request = requests.last();
    QCOMPARE(request.value("task").toString(), "lossy_gbk_review");
    QCOMPARE(request.value("draft").toString(), QStringLiteral("A⟦1:中⟧A⟦2:中⟧"));
    const QJsonObject neighbors{{"before", "Readable opening"}, {"after", "Readable ending"}};
    QCOMPARE(request.value("neighbor_context").toObject(), neighbors);
    QCOMPARE(ai.text(), QStringLiteral("A文A中"));
    QCOMPARE(ai.evidence(), QByteArray("EGEG"));
    QVERIFY(ai.status().contains("1 of 1"));
}
void TestAiRefinement::cappedCompleteFillsAreKept() {
    for (const bool streaming : {false, true}) {
        QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
        TestHttpServer server;
        QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
        const QString content = QString::fromUtf8(R"({"status":"uncertain","confidence":"low","fills":{"1":"中","2":null}})");
        if (streaming) {
            server.contentType = "text/event-stream";
            server.response = "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{
                {"delta", QJsonObject{{"content", content}}}, {"finish_reason", "length"}}}}}).toJson(QJsonDocument::Compact) + "\n\ndata: [DONE]\n\n";
        } else {
            server.response = QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{
                {"message", QJsonObject{{"content", content}}}, {"finish_reason", "length"}}}}}).toJson(QJsonDocument::Compact);
        }
        MojibakeAi ai(&settings); ai.refine(fixture(4));
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 3000);
        QCOMPARE(server.requests, 1); QCOMPARE(ai.progress(), 1);
        QCOMPARE(ai.text(), QString::fromUtf8("A中A□A□A□"));
        QVERIFY(ai.explanation().join(' ').contains("complete JSON"));
    }
}
void TestAiRefinement::estimatesDoNotControlRequests() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    QVERIFY(settings.setLocale("en"));
    TestHttpServer server;
    const ai::Configuration config{.baseUrl = server.url(), .model = "test"};
    QVERIFY(settings.setAiConfiguration(config));
    const auto local = fixture(4);
    MojibakeAi ai(&settings);
    QVERIFY(ai.consumptionEstimate(*local).contains("unknown"));
    settings.recordAiOutputUsage(config, 24000); settings.recordAiOutputUsage(config, 40000);
    QVERIFY(ai.consumptionEstimate(*local).contains("24000–40000"));
    server.onRequest = [&](const QByteArray& body) {
        auto response = QJsonDocument::fromJson(fillResponse(body)).object();
        response.insert("usage", QJsonObject{{"completion_tokens", 50000}});
        server.response = QJsonDocument(response).toJson(QJsonDocument::Compact);
    };
    ai.refine(local); QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 3000);
    QCOMPARE(server.requests, 1); QCOMPARE(ai.text(), QString::fromUtf8("A中A中A中A中"));
    QVERIFY(!QJsonDocument::fromJson(server.lastBody).object().contains("max_tokens"));
    QCOMPARE(settings.aiOutputUsage(config).last(), 50000);
    QVERIFY(ai.consumptionEstimate(*local).contains("24000–50000"));
}
void TestAiRefinement::repeatedReasoningStopsQueue() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    const QString repeated = QString("Repeatedly reconsider the same unresolved candidate without making any new decision.\n").repeated(300);
    const auto loop = "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{
        {"delta", QJsonObject{{"reasoning_content", repeated}}}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
    server.onRequest = [&](const QByteArray& body) {
        const int chunk = refinementPrompt(body).value("chunk").toInt();
        server.chunks.clear(); server.hold = false;
        // The parallel HTTP connections can reach the server in a different order.
        if (chunk == 1) {
            server.contentType = "application/json"; server.response = fillResponse(body);
        } else if (chunk == 2) {
            server.contentType = "text/event-stream"; server.response.clear();
            for (int n = 0; n < 30; ++n) { server.chunks << ": waiting\n\n"; server.response += server.chunks.last(); }
            server.chunks << loop; server.response += loop;
        } else {
            server.contentType = "text/event-stream"; server.response.clear();
            for (int n = 0; n < 100; ++n) { server.chunks << ": waiting\n\n"; server.response += server.chunks.last(); }
            const auto answer = QJsonDocument::fromJson(fillResponse(body)).object()["choices"].toArray().first().toObject()["message"].toObject()["content"].toString();
            const auto tail = "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{
                {"delta", QJsonObject{{"content", answer}}}, {"finish_reason", "stop"}}}}}).toJson(QJsonDocument::Compact) + "\n\ndata: [DONE]\n\n";
            server.chunks << tail; server.response += tail;
        }
    };
    const auto local = fixture(40);
    QVERIFY(MojibakeAi::chunkCount(*local) > MojibakeAi::Parallel + 1);
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QVERIFY(server.requests <= MojibakeAi::Parallel + 1);
    QVERIFY(ai.text().startsWith(QString::fromUtf8("A中"))); // verified work survives the later loop
    QVERIFY(ai.text().count(QChar(0x4e2d)) > MojibakeAi::MaxUnitsPerRequest); // active healthy replies were drained too
    QVERIFY(ai.status().contains("repeatedly"));
    QVERIFY(ai.receivedText().contains("Repeatedly reconsider"));
    const auto requests = server.requests; QTest::qWait(100); QCOMPARE(server.requests, requests);
    ai.reset(); QVERIFY(ai.receivedText().isEmpty());
}
void TestAiRefinement::splitBudgetIsFinite() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server; server.response = limitResponse();
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    const auto local = fixture(12);
    const int initial = MojibakeAi::chunkCount(*local);
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(server.requests <= initial + 2 * MojibakeAi::MaxAutomaticSplits);
    QCOMPARE(ai.text(), local->text);
    const int finishedRequests = server.requests;
    QTest::qWait(50); QCOMPARE(server.requests, finishedRequests);
}
void TestAiRefinement::otherFailuresDoNotSplit() {
    for (const int status : {401, 429, 500, 200}) {
        QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
        TestHttpServer server; server.status = status; server.response = "invalid JSON";
        QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
        const auto local = fixture(4);
        MojibakeAi ai(&settings); ai.refine(local);
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 3000);
        QCOMPARE(server.requests, 1); QCOMPARE(ai.progressMaximum(), 1); QCOMPARE(ai.text(), local->text);
    }
}
void TestAiRefinement::oversizedAtomicSpanIsNotSent() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    const auto local = fixture(100, true);
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 1000);
    QCOMPARE(server.requests, 0); QCOMPARE(ai.text(), local->text);
    QVERIFY(ai.explanation().join(' ').contains("without sending"));
}
void TestAiRefinement::cancellationAndResume() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    server.onRequest = [&](const QByteArray& body) {
        if (server.requests == 1) server.response = limitResponse();
        else { server.hold = true; server.response = fillResponse(body); }
    };
    const auto local = fixture(4);
    MojibakeAi ai(&settings); ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(server.requests >= 2, 3000);
    ai.cancel(); QVERIFY(!ai.busy()); QCOMPARE(ai.text(), local->text);
    server.hold = false;
    server.onRequest = [&](const QByteArray& body) { server.response = fillResponse(body); };
    ai.refine(local); // also covers resume before the old cancelled callback arrives
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(ai.text(), QString::fromUtf8("A中A中A中A中"));
}
void TestAiRefinement::reviewKeepsTopUnchangedAlternative() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    int phase = 0;
    server.onRequest = [&](const QByteArray& body) {
        if (phase == 0) { server.response = fillResponse(body); return; }
        const QJsonObject alternatives = phase == 1
            ? QJsonObject{{"1", QJsonArray{QStringLiteral("中"), QStringLiteral("文")}},
                          {"2", QJsonArray{QStringLiteral("国"), QStringLiteral("人")}}}
            : QJsonObject{{"1", QJsonArray{QStringLiteral("中"), QStringLiteral("文")}},
                          {"2", QJsonArray{QStringLiteral("国"), QStringLiteral("人")}}};
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"replacements", alternatives}}).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings);
    ai.refine(fixture(2));
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(ai.text(), QStringLiteral("A中A中"));
    phase = 1;
    ai.review("Opening", "Closing");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(ai.text(), QStringLiteral("A中A国"));
    phase = 2;
    ai.review("Opening2", "Closing2");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(ai.text(), QStringLiteral("A中A国"));
    QVERIFY(ai.status().contains("0 of 1"));
}
void TestAiRefinement::reviewMaximalSubpartOffsetDrift() {
    auto local = std::make_shared<mojibake::LossyRecovery>();
    local->success = true;
    local->replacement = mojibake::Utf8Replacement::MaximalSubpart;
    local->source = QString(2, QChar(0xfffd)) + QChar('A') + QString(2, QChar(0xfffd));
    local->bytes = QByteArray::fromHex("e4b8e4b8") + QByteArray("A") + QByteArray::fromHex("e4b8e4b8");
    local->text = QString(2, QChar(mojibake::LossyGbkRecovery::UnknownMark)) + QChar('A') + QString(2, QChar(mojibake::LossyGbkRecovery::UnknownMark));
    local->evidence = "UUEUU";
    local->spans = {{0, 2, 0, 2}, {2, 3, 2, 3}, {3, 5, 3, 5}};
    local->count();

    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    QList<QJsonObject> requests;
    server.onRequest = [&](const QByteArray& body) {
        const auto req = refinementPrompt(body);
        requests.append(req);
        if (server.requests == 1) {
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                {"status", "recovered"}, {"confidence", "medium"},
                {"fills", QJsonObject{{"1", QStringLiteral("中")}, {"2", QStringLiteral("文")}}}}).toJson(QJsonDocument::Compact)));
            return;
        }
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"replacements", QJsonObject{{"2", QJsonArray{QStringLiteral("国")}}}}}).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(ai.text(), QStringLiteral("中A文"));
    QVERIFY(ai.canReview());
    ai.review("Opening", "Closing");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(requests.last().value("draft").toString(), QStringLiteral("⟦1:中⟧A⟦2:文⟧"));
    QCOMPARE(ai.text(), QStringLiteral("中A国"));
}
void TestAiRefinement::cancelDuringReviewAndImmediateRestart() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    server.onRequest = [&](const QByteArray& body) {
        if (server.requests == 1) { server.response = fillResponse(body); return; }
        if (server.requests == 2) { server.hold = true; return; }
        server.hold = false;
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"replacements", QJsonObject{{"1", QJsonArray{QStringLiteral("文")}}}}}).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings);
    ai.refine(fixture(2));
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    ai.review("Before1", "After1");
    QTRY_COMPARE_WITH_TIMEOUT(server.requests, 2, 3000);
    ai.cancel();
    QVERIFY(!ai.busy());
    QVERIFY(ai.canReview());
    server.hold = false;
    ai.review("Before2", "After2");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QCOMPARE(server.requests, 3);
    QCOMPARE(ai.text(), QStringLiteral("A文A中"));
}
void TestAiRefinement::failChunkDuringReview() {
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test"}));
    const auto local = fixture(10);
    const int chunks = MojibakeAi::chunkCount(*local);
    QVERIFY(chunks >= 2);
    server.onRequest = [&](const QByteArray& body) {
        server.status = 200;
        const auto req = refinementPrompt(body);
        if (req.value("task").toString() != "lossy_gbk_review") { server.response = fillResponse(body); return; }
        if (req.value("chunk").toInt() == 1) {
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                {"replacements", QJsonObject{{"1", QJsonArray{QStringLiteral("文")}}}}}).toJson(QJsonDocument::Compact)));
            return;
        }
        server.status = 500;
        server.response = "error";
    };
    MojibakeAi ai(&settings);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    ai.review("Before", "After");
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 5000);
    QVERIFY(ai.text().startsWith(QStringLiteral("A文")));
    QVERIFY(ai.status().contains("stopped"));
    QVERIFY(ai.canReview());
}
void TestAiRefinement::protocolParsingAndRequestBuilders() {
    const auto suggestionJson = QJsonDocument::fromJson(R"({"status":"uncertain","confidence":"unknown","recovered_text":null,"reason":"Missing bytes","selected_candidate":null,"guessed_spans":[]})").object();
    QVERIFY(MojibakeAi::parseSuggestion(suggestionJson, 1));
    auto badConfidence = suggestionJson; badConfidence.insert("confidence", "certain");
    QVERIFY(!MojibakeAi::parseSuggestion(badConfidence, 1));
    auto badCandidate = suggestionJson; badCandidate.insert("selected_candidate", 1.5);
    QVERIFY(!MojibakeAi::parseSuggestion(badCandidate, 2));
    auto outOfRange = suggestionJson; outOfRange.insert("selected_candidate", 2);
    QVERIFY(!MojibakeAi::parseSuggestion(outOfRange, 1));

    const auto fillsJson = QJsonDocument::fromJson(R"({"status":"recovered","confidence":"low","reason":"r","fills":{"1":"继承","2":null,"3":"发"}})").object();
    const auto fills = MojibakeAi::parseFills(fillsJson);
    QVERIFY(fills); QCOMPARE(fills->size(), 2); QCOMPARE(fills->value("1").toString(), QString("继承"));
    auto badNullFill = fillsJson; auto fillsObj = badNullFill.value("fills").toObject(); fillsObj.insert("2", 7); badNullFill.insert("fills", fillsObj);
    QVERIFY(!MojibakeAi::parseFills(badNullFill));

    const auto reviewJson = QJsonDocument::fromJson(R"({"replacements":{"1":["文"]}})").object();
    QVERIFY(MojibakeAi::parseReplacements(reviewJson));
    QVERIFY(!MojibakeAi::parseReplacements(QJsonObject{{"replacements", QJsonArray{}}}));

    const auto unitsReq = MojibakeAi::buildUnitsRequest({{"task", "lossy_gbk_units"}}, "zh_CN");
    QVERIFY(unitsReq.boundedThinking && unitsReq.allowOutputLimited);
    QVERIFY(unitsReq.systemPrompt.contains("Simplified Chinese"));
    QVERIFY(unitsReq.acceptsReply(fillsJson, true));
    QVERIFY(!unitsReq.acceptsReply(QJsonObject{{"status", "recovered"}, {"confidence", "low"}, {"reason", "r"}, {"fills", QJsonObject{}}}, true));

    const auto reviewReq = MojibakeAi::buildReviewRequest({{"task", "lossy_gbk_review"}}, "en");
    QVERIFY(reviewReq.boundedThinking && reviewReq.allowOutputLimited);
    QVERIFY(reviewReq.systemPrompt.contains("Review a Chinese text"));
    QVERIFY(reviewReq.acceptsReply(reviewJson, true));
    QVERIFY(!reviewReq.acceptsReply(QJsonObject{{"replacements", QJsonObject{}}}, true));

    const auto secJson = QJsonDocument::fromJson(R"({"status":"recovered","recovered_text":"测试段落","confidence":"high","reason":"ok"})").object();
    QCOMPARE(MojibakeAi::parseSectionText(secJson).value_or(QString{}), QStringLiteral("测试段落"));
    QVERIFY(!MojibakeAi::parseSectionText(QJsonObject{{"recovered_text", "   "}}));
    const auto secReq = MojibakeAi::buildSectionRequest({{"task", "lossy_gbk_section"}}, "zh_CN");
    QVERIFY(secReq.boundedThinking && !secReq.allowOutputLimited);
    QVERIFY(secReq.acceptsReply(secJson, false));
    QVERIFY(!secReq.acceptsReply(secJson, true));
}
void TestAiRefinement::wholeSectionProtocolAndDriftRecovery() {
    const QString truth = QStringLiteral(
        "经过几年不懈的努力，扫盲运动取得了显著的成效。据统计，全国的文盲率大幅下降。\n"
        "警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。");
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray gbkBytes = gbk(truth);
    const QString damaged = mojibake::LossyGbkRecovery::lossyUtf8(gbkBytes, mojibake::Utf8Replacement::PerByte);
    const auto local = std::make_shared<mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(damaged));
    QVERIFY(local->success);
    QCOMPARE(MojibakeAi::chunkCount(*local, MojibakeAi::RefinementMode::WholeSection), 1);

    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    QJsonObject captured;
    server.onRequest = [&](const QByteArray& body) {
        captured = refinementPrompt(body);
        // Simulate a free-form Flash reply that inserted extra words in paragraph 1 (>2 chars drift).
        QString drifted = truth;
        drifted.insert(10, QStringLiteral("在全社会共同推动之下"));
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"status", "recovered"}, {"confidence", "high"}, {"reason", "Context."}, {"recovered_text", drifted}
        }).toJson(QJsonDocument::Compact)));
    };
    MojibakeAi ai(&settings);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    QCOMPARE(ai.cachedChunkCount(local), 1);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 1);
    QCOMPARE(captured.value("task").toString(), QStringLiteral("lossy_gbk_section"));
    QCOMPARE(captured.value("damaged").toString(), damaged);
    QCOMPARE(captured.value("paragraphs").toInt(), 2);
    QVERIFY(mojibake::LossyGbkRecovery::consistent(ai.text(), damaged, mojibake::Utf8Replacement::PerByte));
    QCOMPARE(ai.text().size(), truth.size());
    int matches = 0;
    for (qsizetype i = 0; i < truth.size(); ++i) matches += (ai.text()[i] == truth[i]);
    QVERIFY2(matches * 100 >= truth.size() * 90, qPrintable(QString("matches %1/%2").arg(matches).arg(truth.size())));
    QCOMPARE(ai.text().section(u'\n', 1, 1), truth.section(u'\n', 1, 1));
    QVERIFY(ai.canReview());
}
void TestAiRefinement::wholeSectionSplitsOnOutputLimit() {
    const QString p1 = QStringLiteral("经过几年不懈的努力，扫盲运动取得了显著的成效。");
    const QString p2 = QStringLiteral("警察到达现场的时候，房间里的灯还开着。");
    const QString truth = p1 + u'\n' + p2;
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray gbkBytes = gbk(truth);
    const QString damaged = mojibake::LossyGbkRecovery::lossyUtf8(gbkBytes, mojibake::Utf8Replacement::PerByte);
    const auto local = std::make_shared<mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(damaged));
    QVERIFY(local->success);

    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    bool splitExplained = false;  // the total grows from one to two while the user watches
    server.onRequest = [&](const QByteArray& body) {
        if (server.requests == 1) { server.response = limitResponse(); return; }
        splitExplained = splitExplained || ai.status().contains("split in two");
        const auto req = refinementPrompt(body);
        const QString chunkDmg = req.value("damaged").toString();
        const QString replyText = chunkDmg.contains(QStringLiteral("\n")) ? p1 : p2;
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"status", "recovered"}, {"confidence", "medium"}, {"reason", "Split."}, {"recovered_text", replyText}
        }).toJson(QJsonDocument::Compact)));
    };
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 3); QVERIFY(splitExplained); QVERIFY(!ai.status().contains("split in two"));
    QCOMPARE(ai.text(), truth);
}
namespace {
std::shared_ptr<const mojibake::LossyRecovery> damagedLocal(const QString& truth, const mojibake::Utf8Replacement replacement = mojibake::Utf8Replacement::PerByte) {
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(truth);
    return std::make_shared<mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(mojibake::LossyGbkRecovery::lossyUtf8(bytes, replacement)));
}
const QString draftTruth = QStringLiteral("经过几年不懈的努力，扫盲运动取得了显著的成效。\n\n　　警察到达现场的时候，房间里的灯还开着。\n死者倒在书桌旁边，手里握着一支钢笔。");
}
namespace {
// What a complete answer becomes once it is checked against the surviving bytes.
QString checkedText(const mojibake::LossyRecovery& local, const QString& truth, const mojibake::Utf8Replacement replacement) {
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(truth);
    return mojibake::LossyGbkRecovery::guided(mojibake::LossyGbkRecovery::lossyUtf8(bytes, replacement),
        mojibake::LossyGbkRecovery::alignGuide(local, 0, local.text.size(), truth), replacement).text;
}
}
void TestAiRefinement::partialReplies() {
    const std::pair<const char*, const char*> cases[] = {
        {"", ""}, {"{\"status\":\"recovered\",\"recov", ""}, {"{\"recovered_text\"", ""}, {"{\"recovered_text\": ", ""},
        {"{\"recovered_text\": \"ab", "ab"},
        {"{\"recovered_text\":\"a\\nb\\\"c\\\\\",\"reason\":\"x\"}", "a\nb\"c\\"},
        // Cut inside an escape: the unfinished part waits.
        {"{\"recovered_text\":\"a\\", "a"}, {"{\"recovered_text\":\"a\\u4e", "a"}, {"{\"recovered_text\":\"a\\u4e2d", "a\xE4\xB8\xAD"},
        {"<think>\"recovered_text\":\"no\"</think>{\"recovered_text\":\"yes", "yes"},
    };
    for (const auto& [reply, text] : cases) QCOMPARE(MojibakeAi::partialSectionText(QString::fromUtf8(reply)), QString::fromUtf8(text));
}
void TestAiRefinement::draftsFollowTheAnswer() {
    for (const auto replacement : {mojibake::Utf8Replacement::PerByte, mojibake::Utf8Replacement::MaximalSubpart}) {
        const auto local = damagedLocal(draftTruth, replacement);
        QVERIFY(local->success);
        int before = 0;
        for (qsizetype n = 0; n <= draftTruth.size(); ++n) {
            const auto draft = MojibakeAi::draftSection(*local, 0, local->text.size(), draftTruth.left(n));
            QCOMPARE(draft.text.size(), local->text.size()); QCOMPARE(draft.evidence.size(), local->evidence.size());
            QCOMPARE(draft.answered, n);
            for (qsizetype i = 0; i < draft.text.size(); ++i) {
                // Only marked characters differ from the local result, and no proven one is touched.
                if (draft.evidence[i] == MojibakeAi::DraftMark) QVERIFY(static_cast<mojibake::CharEvidence>(local->evidence[i]) != mojibake::CharEvidence::Exact);
                else { QCOMPARE(draft.text[i], local->text[i]); QCOMPARE(draft.evidence[i], local->evidence[i]); }
            }
            const int now = static_cast<int>(draft.evidence.count(MojibakeAi::DraftMark));
            if (replacement == mojibake::Utf8Replacement::PerByte) {
                QVERIFY2(now + 3 >= before, qPrintable(QString("%1 after %2 at %3").arg(now).arg(before).arg(n)));  // it grows with the answer
                // Nothing appears far beyond what was written.
                for (qsizetype i = n; i < draft.text.size(); ++i) QVERIFY(draft.evidence[i] != MojibakeAi::DraftMark);
            }
            before = now;
        }
        if (replacement == mojibake::Utf8Replacement::PerByte)
            QCOMPARE(MojibakeAi::draftSection(*local, 0, local->text.size(), draftTruth).text, checkedText(*local, draftTruth, replacement));
    }
    // Characters the surviving bytes rule out are not shown.
    const auto local = damagedLocal(draftTruth);
    const auto wrong = MojibakeAi::draftSection(*local, 0, local->text.size(), QString(draftTruth).replace(u'经', u'中').replace(u'取', u'国'));
    for (qsizetype i = 0; i < wrong.text.size(); ++i)
        if (wrong.evidence[i] == MojibakeAi::DraftMark) QVERIFY(mojibake::LossyGbkRecovery::fits(*local, i, i + 1, wrong.text.mid(i, 1)) || local->evidence[i] == 'U');
    // Extra paragraphs or none at all do no harm.
    QCOMPARE(MojibakeAi::draftSection(*local, 0, local->text.size(), draftTruth + QStringLiteral("\n多\n余")).text, checkedText(*local, draftTruth, mojibake::Utf8Replacement::PerByte));
    QCOMPARE(MojibakeAi::draftSection(*local, 0, local->text.size(), "\n\n").text, local->text);
}
void TestAiRefinement::interruptedAnswersAreKept() {
    const auto local = damagedLocal(draftTruth);
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    const auto event = [](const QJsonObject& delta, const QJsonValue& finish = {}) {
        return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"delta", delta}, {"finish_reason", finish}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
    };
    const auto json = QString::fromUtf8(QJsonDocument(QJsonObject{{"recovered_text", draftTruth}}).toJson(QJsonDocument::Compact));
    server.contentType = "text/event-stream"; server.omitContentLength = true; server.keepOpen = true;
    server.chunks = {event({{"reasoning_content", "Perhaps a police report."}}), event({{"content", json.left(40)}})};
    MojibakeAi ai(&settings); ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QCOMPARE(ai.draftRevision(), quint64(0));
    QTRY_VERIFY_WITH_TIMEOUT(ai.hasDraft(), 8000);
    QVERIFY(ai.draftRevision() > 0);
    QVERIFY(ai.displayEvidence().contains(MojibakeAi::DraftMark)); QVERIFY(ai.displayText() != ai.text());
    QVERIFY(ai.liveNote().contains(QString::number(json.left(40).size())));
    // The checked text is untouched while the answer arrives.
    QCOMPARE(ai.text(), local->text); QCOMPARE(ai.evidence(), local->evidence);
    QCOMPARE(ai.recovery()->text, local->text);
    // Closing or cancelling now keeps every character that was on show, checked against the bytes.
    const auto shown = ai.displayText();
    MojibakeAi later(&settings);
    QVERIFY(ai.hasWork()); QVERIFY(later.restoreState(ai.saveState()));
    ai.cancel();
    for (const auto* now : {&ai, &later}) {
        QVERIFY(!now->hasDraft()); QCOMPARE(now->draftRevision(), quint64(0)); QVERIFY(now->liveNote().isEmpty());
        QCOMPARE(now->text(), shown); QCOMPARE(now->displayText(), shown); QVERIFY(!now->evidence().contains(MojibakeAi::DraftMark));
        const auto kept = now->recovery(); QVERIFY(kept); QCOMPARE(kept->text, shown); QVERIFY(kept->guided > 0);
        QVERIFY(now->hasUnkeptResult()); QVERIFY(now->refinementIncomplete()); QVERIFY(now->status().contains("is kept"));
    }
    // A new answer that breaks off earlier takes nothing back.
    server.keepOpen = false;
    server.chunks = {event({{"content", json.left(24)}})};
    later.refine(later.local());
    QTRY_VERIFY_WITH_TIMEOUT(!later.busy(), 10000);
    QCOMPARE(later.text(), shown);
    server.keepOpen = true;
    // A complete answer replaces the draft by the checked result.
    server.chunks = {event({{"content", json.left(40)}}), event({{"content", json.mid(40)}}, "stop"), "data: [DONE]\n\n"};
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(!ai.hasDraft()); QCOMPARE(ai.text(), checkedText(*local, draftTruth, mojibake::Utf8Replacement::PerByte)); QCOMPARE(ai.displayText(), ai.text()); QCOMPARE(ai.text(), draftTruth);  // the indent of its second paragraph included
    QVERIFY(ai.text().endsWith(draftTruth.section(u'\n', -1))); QVERIFY(!ai.displayEvidence().contains(MojibakeAi::DraftMark));
}
void TestAiRefinement::splitChunkKeepsParentPartialWhenChildrenFail() {
    const auto local = damagedLocal(draftTruth);
    QVERIFY(local->success);
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    const auto event = [](const QJsonObject& delta, const QJsonValue& finish = {}) {
        return "data: " + QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"delta", delta}, {"finish_reason", finish}}}}}).toJson(QJsonDocument::Compact) + "\n\n";
    };
    const auto json = QString::fromUtf8(QJsonDocument(QJsonObject{{"recovered_text", draftTruth}}).toJson(QJsonDocument::Compact));

    // Request 1 streams enough of paragraph 1 for updateDrafts() to capture a checked partial,
    // then hits finish_reason="length" (output limit) so the section splits into two children.
    // Both children then fail (HTTP 500): the parent's byte-checked recovered text must survive.
    QList<QByteArray> streamParts;
    streamParts << event({{"content", json.left(40)}});
    for (int i = 0; i < 130; ++i) streamParts << ": wait\n\n";
    streamParts << event({{"content", ""}}, "length") << "data: [DONE]\n\n";

    QString capturedDraft;
    server.onRequest = [&](const QByteArray&) {
        if (server.requests == 1) {
            server.status = 200;
            server.contentType = "text/event-stream";
            server.omitContentLength = true;
            server.keepOpen = false;
            server.chunks = streamParts;
            server.response.clear();
        } else {
            server.status = 500;
            server.contentType = "application/json";
            server.omitContentLength = false;
            server.chunks.clear();
            server.response = R"({"error":{"message":"backend failure"}})";
        }
    };

    MojibakeAi ai(&settings);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(ai.hasDraft(), 8000);
    capturedDraft = ai.displayText();
    QVERIFY(capturedDraft != local->text);

    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 15000);
    QVERIFY2(server.requests >= 3, qPrintable(QString("requests=%1").arg(server.requests)));
    QCOMPARE(ai.text(), capturedDraft);
    QVERIFY(!ai.evidence().contains(MojibakeAi::DraftMark));
    const auto rec = ai.recovery();
    QVERIFY(rec);
    QCOMPARE(rec->text, capturedDraft);
    QCOMPARE(mojibake::LossyGbkRecovery::lossyUtf8(rec->bytes, rec->replacement), local->source);
    QVERIFY(rec->guided > 0);

    // When a subsequent answer succeeds for one child while the other fails,
    // the succeeded child replaces its inherited partial and the failed sibling keeps its own.
    const QString firstPara = draftTruth.section(u'\n', 0, 0);
    const QString restParas = draftTruth.section(u'\n', 1);
    server.onRequest = [&](const QByteArray& body) {
        server.contentType = "application/json";
        server.omitContentLength = false;
        server.chunks.clear();
        const auto req = refinementPrompt(body);
        const QString chunkDmg = req.value("damaged").toString();
        if (chunkDmg.startsWith(local->source.left(8))) {
            // Left child fails again: must retain its inherited partial from parent.
            server.status = 500;
            server.response = R"({"error":{"message":"left failed"}})";
        } else {
            // Right child succeeds with full recovery for its half.
            server.status = 200;
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                {"status", "recovered"}, {"confidence", "medium"}, {"reason", "Split."}, {"recovered_text", restParas}
            }).toJson(QJsonDocument::Compact)));
        }
    };
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(ai.text().startsWith(capturedDraft.section(u'\n', 0, 0)));
    QVERIFY(ai.text().endsWith(firstPara.isEmpty() ? QString() : draftTruth.section(u'\n', -1)));
    QVERIFY(!ai.evidence().contains(MojibakeAi::DraftMark));
    const auto rec2 = ai.recovery();
    QVERIFY(rec2);
    QCOMPARE(rec2->text, ai.text());
    QCOMPARE(mojibake::LossyGbkRecovery::lossyUtf8(rec2->bytes, rec2->replacement), local->source);
}
void TestAiRefinement::residualPolishImprovesAndGuardsRegression() {
    const QString truth = QStringLiteral("警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。");
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray gbkBytes = gbk(truth);
    const QString damaged = mojibake::LossyGbkRecovery::lossyUtf8(gbkBytes, mojibake::Utf8Replacement::PerByte);
    const auto local = std::make_shared<mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(damaged));
    QVERIFY(local->success);

    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    int phase = 0;
    QJsonObject lastPolishReq;
    server.onRequest = [&](const QByteArray& body) {
        const auto req = refinementPrompt(body);
        if (req.value("task").toString() == "lossy_gbk_polish") lastPolishReq = req;
        QString replyText;
        if (phase == 0) {
            // Pass 1: partially right, leaves some □ and wrong partial guess -> has residual.
            replyText = QStringLiteral("警察到达现场的时候，□□里的灯还开着。死者倒在书桌旁边，手里握着一支铅笔。");
        } else if (phase == 1) {
            // Pass 2 regression attempt: completely unrelated text -> high rejected/unknown, must be blocked by monotonic guard!
            replyText = QStringLiteral("今天天气非常晴朗，我们一起去公园划船吃冰淇淋玩得特别开心呢。");
        } else {
            // Pass 2 improvement: exact truth -> accepted and clears all residuals.
            replyText = truth;
        }
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"status", "recovered"}, {"confidence", "medium"}, {"reason", "Test."}, {"recovered_text", replyText}
        }).toJson(QJsonDocument::Compact)));
    };

    MojibakeAi ai(&settings);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(ai.canPolish());
    QCOMPARE(ai.polishCount(), 1);
    const QString pass1Text = ai.text();
    QVERIFY(pass1Text != truth);

    // Phase 1: regressive Pass 2 reply must be rejected by monotonic guard.
    phase = 1;
    ai.polish();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(lastPolishReq.value("task").toString(), QStringLiteral("lossy_gbk_polish"));
    QVERIFY(lastPolishReq.value("unknown").toInt() + lastPolishReq.value("rejected").toInt() > 0);
    QCOMPARE(ai.text(), pass1Text);
    QVERIFY(ai.status().contains("kept"));
    QVERIFY(ai.canPolish());

    // Phase 2: clean Pass 2 reply improves the section and clears residuals.
    phase = 2;
    ai.polish();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(ai.text(), truth);
    QVERIFY(!ai.canPolish());
    QCOMPARE(ai.polishCount(), 0);
}
namespace {
const QString VoteTruth = QStringLiteral("警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。");
std::shared_ptr<const mojibake::LossyRecovery> voteFixture() {
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(VoteTruth);
    return std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(
        mojibake::LossyGbkRecovery::lossyUtf8(bytes, mojibake::Utf8Replacement::PerByte)));
}
QByteArray sectionReply(const QString& text) {
    return TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
        {"status", "recovered"}, {"confidence", "medium"}, {"reason", "Test."}, {"recovered_text", text}}).toJson(QJsonDocument::Compact)));
}
}
namespace {
// Refines with a reply that knows nothing about the lost characters, so that they stay □.
void refineLeavingGaps(MojibakeAi& ai, TestHttpServer& server, const std::shared_ptr<const mojibake::LossyRecovery>& local) {
    server.response = sectionReply(local->text);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(ai.text().contains(QChar(mojibake::LossyGbkRecovery::UnknownMark)));
}
QByteArray guessReply(const QJsonObject& fills) {
    return TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"fills", fills}}).toJson(QJsonDocument::Compact)));
}
QString garbled(const QString& text) {
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk(text);
    return mojibake::LossyGbkRecovery::lossyUtf8(bytes, mojibake::Utf8Replacement::PerByte);
}
}
void TestAiRefinement::deepGuessFillsWhatIsLeft() {
    const auto local = voteFixture();
    QVERIFY(local->success);
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    QVERIFY(!ai.canGuess());
    refineLeavingGaps(ai, server, local);
    if (QTest::currentTestFailed()) return;
    const auto faithful = ai.text(); const auto evidence = ai.evidence();
    const int lost = static_cast<int>(evidence.count('U'));
    QVERIFY(ai.canGuess()); QCOMPARE(ai.guessCount(), lost); QCOMPARE(ai.guessSections(), 1);
    const auto gaps = MojibakeAi::guessGaps(*ai.recovery(), 0, faithful.size());
    QVERIFY(gaps.size() >= 3);
    // Gap 1 never gets a fitting fill (its bytes would have survived), gap 2 gets one in the
    // second round, the others at once after unusable alternatives.
    QList<QJsonObject> asked;
    server.onRequest = [&](const QByteArray& body) {
        const auto request = refinementPrompt(body); asked << request;
        QJsonObject fills;
        for (const auto& value : request.value("gaps").toArray()) {
            const auto gap = value.toObject(); const int length = gap.value("length").toInt();
            // Later requests number only the gaps still open, which are the first ones here.
            const auto index = gap.value("id").toString().toInt() - 1;
            const auto& at = gaps[index];
            const QString right = VoteTruth.mid(at.textBegin, length);
            const QString impossible(length, QChar(0x4e00)); // 一 is D2 BB, valid UTF-8, so it could not have been lost
            const bool bad = index == 0 || (index == 1 && asked.size() == 1);
            fills.insert(gap.value("id").toString(), bad ? QJsonArray{impossible}
                : QJsonArray{right + u'多', QString(length, QChar(0x25a1)), QString(length, u' '), right});
        }
        server.response = guessReply(fills);
    };
    const int before = server.requests;
    ai.guess();
    QVERIFY(ai.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    // The word model began the text with a punctuation mark in gap 1, so it is read once more.
    QCOMPARE(server.requests - before, MojibakeAi::GuessRequests);
    QCOMPARE(asked.last().value("task").toString(), QStringLiteral("lossy_gbk_proof"));
    QCOMPARE(asked[0].value("task").toString(), QStringLiteral("lossy_gbk_guess"));
    QVERIFY(asked[0].value("text").toString().contains(QStringLiteral("⟦1:□")));
    QVERIFY(!asked[0].value("gaps").toArray()[0].toObject().contains("rejected"));
    QVERIFY(asked[1].value("gaps").toArray()[0].toObject().contains("rejected"));
    QVERIFY(!asked[1].value("gaps").toArray()[0].toObject().value("fitting").toArray().isEmpty());
    // Everything is filled, garbles to the same text, and changes only what was lost.
    QVERIFY(ai.hasGuess());
    const auto guess = ai.guessText(); const auto marks = ai.guessEvidence();
    QVERIFY(!guess.contains(QChar(mojibake::LossyGbkRecovery::UnknownMark)));
    QCOMPARE(garbled(guess), local->source);
    QCOMPARE(guess.size(), faithful.size()); QCOMPARE(marks.size(), guess.size());
    for (qsizetype i = 0; i < guess.size(); ++i) {
        if (evidence[i] == 'U') QCOMPARE(marks[i], MojibakeAi::GuessMark);
        else { QCOMPARE(guess[i], faithful[i]); QCOMPARE(marks[i], evidence[i]); }
    }
    for (qsizetype k = 1; k < gaps.size(); ++k)
        QCOMPARE(guess.mid(gaps[k].textBegin, gaps[k].maxLength), VoteTruth.mid(gaps[k].textBegin, gaps[k].maxLength));
    // The faithful result is untouched.
    QCOMPARE(ai.text(), faithful); QCOMPARE(ai.evidence(), evidence);
    QVERIFY(ai.recovery()); QCOMPARE(ai.recovery()->text, faithful);
    QVERIFY(!ai.guessExplanation().isEmpty());
    ai.reset();
    QVERIFY(!ai.hasGuess()); QVERIFY(!ai.canGuess());
}
void TestAiRefinement::deepGuessRewordsWrongGuesses() {
    // The user's case: 法 lost both bytes, 释 kept one, and the refinement read 公仆.
    const QString truth = QStringLiteral("2026年6月29日 法释〔2026〕12号公布"), wrong = QStringLiteral("2026年6月29日 公仆。2026第12号公告");
    const auto local = std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(garbled(truth)));
    QVERIFY(local->success); QCOMPARE(local->text.size(), truth.size());
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    server.response = sectionReply(wrong);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(ai.text(), wrong);
    // Nothing is □, but there is something to check.
    QCOMPARE(ai.guessCount(), 0); QVERIFY(ai.canGuess()); QCOMPARE(ai.guessSections(), 1);
    QList<QJsonObject> asked;
    QJsonArray fixes;
    QJsonObject fills;
    server.onRequest = [&](const QByteArray& body) {
        asked << refinementPrompt(body);
        const bool first = asked.size() == 1;
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
            {"fills", first ? QJsonObject{} : fills}, {"fixes", first ? fixes : QJsonArray{}}}).toJson(QJsonDocument::Compact)));
    };
    const auto fix = [](const char16_t* from, const QStringList& to) {
        return QJsonObject{{"from", QString::fromUtf16(from)}, {"to", QJsonArray::fromStringList(to)}};
    };
    // What the user expected cannot be: the byte CD survived. The next request says what can.
    // Changes to certain characters, of another length or of text that is not there are ignored.
    fixes = {fix(u"29日 公仆", {QStringLiteral("29日 公布"), QStringLiteral("29日 公示")}), fix(u"6月", {QStringLiteral("7月")}),
             fix(u"公告", {QStringLiteral("公告栏")}), fix(u"没有这句", {QStringLiteral("也没有它")})};
    fills = {{"1", QJsonArray{QStringLiteral("法释")}}};
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(asked.size(), 2);
    QVERIFY(asked[0].value("gaps").toArray().isEmpty());
    QVERIFY(asked[1].value("text").toString().contains(QStringLiteral("⟦1:公仆⟧")));
    const auto gap = asked[1].value("gaps").toArray().at(0).toObject();
    QCOMPARE(gap.value("rejected").toArray().size(), 2);
    QCOMPARE(gap.value("possible").toArray().size(), 2);
    QVERIFY(gap.value("possible").toArray().at(1).toString().contains(QStringLiteral("释")));
    QVERIFY(ai.hasGuess());
    QCOMPARE(ai.guessText(), QStringLiteral("2026年6月29日 法释。2026第12号公告"));
    QCOMPARE(garbled(ai.guessText()), local->source);
    for (qsizetype i = 0; i < wrong.size(); ++i)
        QCOMPARE(ai.guessEvidence()[i], ai.guessText()[i] == wrong[i] ? ai.evidence()[i] : MojibakeAi::GuessMark);
    QCOMPARE(ai.text(), wrong);
    // A complete guess starts over; corrections that never fit leave the text as it was.
    asked.clear();
    fills = {{"1", QJsonArray{QStringLiteral("公示")}}};
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(asked.size(), MojibakeAi::GuessRounds);
    QVERIFY(!ai.hasGuess()); QCOMPARE(ai.text(), wrong);
    // Nothing to fix is an answer too.
    asked.clear(); fixes = {};
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(asked.size(), 1); QVERIFY(!ai.hasGuess());
}
void TestAiRefinement::deepGuessMayChangeTheLength() {
    // A mark per broken sequence does not say how many bytes are gone: 丢 (B6 AA) and 涓涓 (E4 B8 E4 B8) both leave two.
    using mojibake::LossyGbkRecovery, mojibake::Utf8Replacement;
    QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = gbk("(丢)" + VoteTruth);
    const auto local = std::make_shared<const mojibake::LossyRecovery>(LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(bytes)));
    QVERIFY(local->success); QCOMPARE(local->replacement, Utf8Replacement::MaximalSubpart);
    QVERIFY(local->text.startsWith(QStringLiteral("(□)")));
    for (const bool fix : {false, true}) {  // once as a filled gap, once as a correction
        QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
        TestHttpServer server;
        QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
        MojibakeAi ai(&settings);
        auto refined = local->text;
        if (fix) refined[1] = u'丢';
        server.response = sectionReply(refined);
        ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
        ai.refine(local);
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
        QCOMPARE(ai.text(), refined);
        const auto evidence = ai.evidence();
        QList<QJsonObject> asked;
        server.onRequest = [&](const QByteArray& body) {
            asked << refinementPrompt(body);
            const bool first = asked.size() == 1;
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{
                {"fills", first && !fix ? QJsonObject{{"1", QJsonArray{QStringLiteral("一"), QStringLiteral("涓涓")}}} : QJsonObject{}},
                {"fixes", first && fix ? QJsonArray{QJsonObject{{"from", QStringLiteral("(丢)")}, {"to", QJsonArray{QStringLiteral("(涓涓)")}}}} : QJsonArray{}}
            }).toJson(QJsonDocument::Compact)));
        };
        ai.guess();
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
        QVERIFY(!asked.isEmpty());
        QCOMPARE(asked[0].value("lost_count_exact").toBool(true), false);
        // Later requests see the longer text, with the other gaps in the right place.
        if (asked.size() > 1) QVERIFY(asked[1].value("text").toString().startsWith(QStringLiteral("(涓涓)")));
        QVERIFY(ai.hasGuess());
        const auto guess = ai.guessText(); const auto marks = ai.guessEvidence();
        QVERIFY2(guess.startsWith(QStringLiteral("(涓涓)")), qPrintable(guess));
        QCOMPARE(guess.size(), refined.size() + 1); QCOMPARE(marks.size(), guess.size());
        QCOMPARE(marks.mid(1, 2), QByteArray("II"));
        for (qsizetype i = 2; i < refined.size(); ++i)
            if (evidence[i] != 'U') { QCOMPARE(guess[i + 1], refined[i]); QCOMPARE(marks[i + 1], evidence[i]); }
        const QByteArray again = gbk(guess);
        if (!guess.contains(QChar(LossyGbkRecovery::UnknownMark))) QCOMPARE(LossyGbkRecovery::lossyUtf8(again), local->source);
        QCOMPARE(ai.text(), refined);
    }
}
void TestAiRefinement::findsDoubtfulMarks() {
    using mojibake::MarkCheck, mojibake::LossyGbkRecovery, mojibake::Utf8Replacement;
    // Everything in the text was guessed, so that every finding is reported.
    const auto found = [](const QString& text, const qsizetype begin = 0, qsizetype end = -1) {
        QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
        mojibake::LossyRecovery r;
        r.text = text; r.bytes = gbk(text); r.replacement = Utf8Replacement::PerByte;
        r.source = LossyGbkRecovery::lossyUtf8(r.bytes, r.replacement);
        r.evidence = QByteArray(text.size(), static_cast<char>(mojibake::CharEvidence::Guided));
        r.spans = {{.damagedBegin = 0, .damagedEnd = r.source.size(), .textBegin = 0, .textEnd = text.size()}};
        r.success = true;
        QStringList list;
        for (const auto& s : MarkCheck::suspects(r, begin, end < 0 ? text.size() : end)) list << QString::number(s.at) + s.mark + (s.missing.isNull() ? QString() : QString(s.missing));
        return list;
    };
    for (const auto* fine : {u"他说：“好，《书》（第一版）‘很好’。”", u"真的吗？！太好了！！", u"他想了想。。。", u"1）第一\n（2）第二\n一）第三", u"见(附录）。",
                             u"“第一段。\n“第二段。”", u"参见《很长的\n书名》一书。", u"他说「你好『世界』」。", u"亦有异者\n。至于指纹"})
        QVERIFY2(found(QString::fromUtf16(fine)).isEmpty(), qPrintable(QString::fromUtf16(fine) + found(QString::fromUtf16(fine)).join(u' ')));
    QCOMPARE(found(QStringLiteral("我碳中和”目标")), QStringList{QStringLiteral("4”“")});
    QCOMPARE(found(QStringLiteral("他“说好\n\n然后走了")), QStringList{QStringLiteral("1“”")});
    QCOMPARE(found(QStringLiteral("“好“坏”")), QStringList{QStringLiteral("0“”")});
    QCOMPARE(found(QStringLiteral("承诺，，是")), QStringList{QStringLiteral("3，")});
    QCOMPARE(found(QStringLiteral("好。\n，然后")), QStringList{QStringLiteral("3，")});
    // The rest of a paragraph may still close it, and what was in an earlier part is not reported again.
    QVERIFY(found(QStringLiteral("他说：“好，我去。”"), 0, 6).isEmpty());
    QVERIFY(found(QStringLiteral("他说：“好，我去。”"), 6).isEmpty());
    QVERIFY(found(QStringLiteral("我好”，他走了"), 4).isEmpty());
}
void TestAiRefinement::deepGuessReadsDoubtfulMarksAgain() {
    // The user's case: a gap before 碳 was filled with 我, and nobody looked at the finished text.
    const QString truth = QStringLiteral("在这样的背景下，“碳达峰、碳中和”目标的提出，是我国的庄严承诺。");
    const auto at = truth.indexOf(u'“');
    auto wrong = truth; wrong[at] = u'我';
    const auto local = std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(garbled(truth)));
    QVERIFY(local->success); QCOMPARE(local->text.size(), truth.size());
    enum { Corrects, LeavesAlone, MakesWorse, TooLong, Fine };
    for (const int answer : {Corrects, LeavesAlone, MakesWorse, TooLong, Fine}) {
        QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
        TestHttpServer server;
        QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
        MojibakeAi ai(&settings);
        server.response = sectionReply(answer == Fine ? truth : wrong);
        ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
        ai.refine(local);
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
        const auto refined = ai.text();
        QCOMPARE(refined, answer == Fine ? truth : wrong);
        QList<QJsonObject> asked;
        server.onRequest = [&](const QByteArray& body) {
            asked << refinementPrompt(body);
            QJsonArray fixes;
            if (asked.size() == 2 && answer == TooLong) { server.response = limitResponse(); return; }
            if (asked.size() == 2 && answer == Corrects) fixes = {QJsonObject{{"from", QStringLiteral("下，我碳达")}, {"to", QJsonArray{QStringLiteral("下，“碳达")}}}};
            if (asked.size() == 2 && answer == MakesWorse) fixes = {QJsonObject{{"from", QStringLiteral("下，我碳达")}, {"to", QJsonArray{QStringLiteral("下，，碳达"), QStringLiteral("下，”碳达")}}}};
            server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"fills", QJsonObject{}}, {"fixes", fixes}}).toJson(QJsonDocument::Compact)));
        };
        ai.guess();
        QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
        QCOMPARE(asked.size(), answer == Fine ? 1 : 2);  // never more than once more
        QCOMPARE(ai.text(), refined);
        QCOMPARE(ai.hasGuess(), answer == Corrects);
        if (answer == Fine) continue;
        QCOMPARE(asked[1].value("task").toString(), QStringLiteral("lossy_gbk_proof"));
        QCOMPARE(asked[1].value("text").toString(), wrong);
        const auto suspects = asked[1].value("suspects").toArray();
        QCOMPARE(suspects.size(), 1);
        const auto suspect = suspects.first().toObject();
        QVERIFY(suspect.value("where").toString().contains(QStringLiteral("碳中和⟦”⟧目标")));
        QVERIFY(suspect.value("places").toVariant().toStringList().join(u' ').contains(QStringLiteral("下，⟦我⟧碳达峰")));
        if (answer != Corrects) continue;
        QCOMPARE(ai.guessText(), truth); QCOMPARE(ai.guessEvidence()[at], MojibakeAi::GuessMark);
        QCOMPARE(garbled(ai.guessText()), local->source);
    }
}
void TestAiRefinement::interruptedReadingGoesOn() {
    // Every gap is filled, and the second reading of the last part is cut short.
    const QString truth = QStringLiteral("在这样的背景下，“碳达峰、碳中和”目标的提出，是我国的庄严承诺。");
    auto wrong = truth; wrong[truth.indexOf(u'“')] = u'，';  // two commas in a row
    const auto local = std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(garbled(truth)));
    QVERIFY(local->success);
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server, other;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    server.onRequest = [&](const QByteArray&) { server.response = limitResponse(); };
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);  // keeps the local text with its gaps
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(ai.guessCount() > 0);
    QStringList tasks;
    bool hold = true;
    const auto answer = [&](const QByteArray& body) {
        const auto request = refinementPrompt(body);
        tasks << request.value("task").toString();
        server.hold = hold && tasks.last() == QStringLiteral("lossy_gbk_proof");
        const QRegularExpression marker(QStringLiteral("⟦\\d+:|⟧"));
        const auto text = request.value("text").toString();
        QJsonObject fills;
        for (const auto& value : request.value("gaps").toArray()) {
            const auto id = value.toObject().value("id").toString();
            auto head = text.left(text.indexOf(QStringLiteral("⟦%1:").arg(id))); head.remove(marker);
            fills.insert(id, QJsonArray{wrong.mid(head.size(), value.toObject().value("length").toInt())});
        }
        server.response = TestHttpServer::wrap(QString::fromUtf8(QJsonDocument(QJsonObject{{"fills", fills}, {"fixes", QJsonArray{}}}).toJson(QJsonDocument::Compact)));
    };
    server.onRequest = answer;
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!tasks.isEmpty() && tasks.last() == QStringLiteral("lossy_gbk_proof"), 10000);
    // New settings stop the run: nothing goes to the new address unasked, and what is done stays.
    QVERIFY(settings.setAiConfiguration({.baseUrl = other.url(), .model = "test-flash"}));
    QVERIFY(!ai.busy());
    QTest::qWait(200);
    QCOMPARE(other.requests, 0);
    const auto guessed = ai.guessText();
    QVERIFY(!guessed.isEmpty()); QCOMPARE(ai.guessCount(), 0);
    QVERIFY(ai.canGuess());
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    QCOMPARE(ai.guessText(), guessed);
    // Going on asks for that reading alone, here and after a restart, and keeps the guess.
    hold = false;
    MojibakeAi later(&settings);
    QVERIFY(later.restoreState(ai.saveState()));
    for (auto* one : {&ai, &later}) {
        tasks.clear();
        one->guess();
        QTRY_VERIFY_WITH_TIMEOUT(!one->busy(), 10000);
        QCOMPARE(tasks, QStringList{QStringLiteral("lossy_gbk_proof")});
        QCOMPARE(one->guessText(), guessed);
    }
}
void TestAiRefinement::deepGuessStopsAndGoesOn() {
    // Three paragraphs long enough for a request each.
    QString truth;
    for (int i = 0; i < 3; ++i) { while (truth.size() < (i + 1) * (MojibakeAi::GuessCharacters + 50)) truth += VoteTruth; truth += u'\n'; }
    const auto local = std::make_shared<const mojibake::LossyRecovery>(mojibake::LossyGbkRecovery::recover(garbled(truth)));
    QVERIFY(local->success); QCOMPARE(local->text.size(), truth.size());
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    server.onRequest = [&](const QByteArray&) { server.response = limitResponse(); };
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.refine(local);  // keeps the local text: every reply is cut off
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    const int sections = ai.guessSections();
    QVERIFY(sections >= 3);
    int asked = 0;
    enum { Fail, Hold, LimitOnce, Work } mode = Fail;
    server.onRequest = [&](const QByteArray& body) {
        const auto request = refinementPrompt(body); ++asked;
        server.status = 200; server.hold = false;
        if (mode == Fail && asked == 2) { server.status = 500; server.response = "{}"; return; }
        if (mode == Hold) { server.hold = true; return; }
        if (mode == LimitOnce) { mode = Work; server.response = limitResponse(); return; }
        // The passage is unique only with its position, so answer from the fixture's repeating text.
        const auto text = request.value("text").toString();
        QJsonObject fills;
        const auto now = ai.hasGuess() ? ai.guessText() : ai.text();
        QString plain = text; plain.remove(QRegularExpression(QStringLiteral("⟦\\d+:|⟧")));
        qsizetype at = now.indexOf(plain);
        for (; at >= 0; at = now.indexOf(plain, at + 1)) if (now.mid(0, at).right(300) == request.value("before").toString()) break;
        if (at < 0) return;
        for (const auto& value : request.value("gaps").toArray()) {
            const auto id = value.toObject().value("id").toString();
            auto head = text.left(text.indexOf(QStringLiteral("⟦%1:").arg(id))); head.remove(QRegularExpression(QStringLiteral("⟦\\d+:|⟧")));
            fills.insert(id, QJsonArray{truth.mid(at + head.size(), value.toObject().value("length").toInt())});
        }
        server.response = guessReply(fills);
    };
    // A failure keeps what was filled, and the next click goes on from there.
    const int all = ai.guessCount();
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(ai.hasGuess());
    const int left = ai.guessCount();
    QVERIFY2(left > 0 && left < all, qPrintable(QString("%1 of %2").arg(left).arg(all)));
    QCOMPARE(garbled(ai.guessText()), local->source);
    // Kept on disk and taken up again: sections that failed, the guess and where it stopped.
    const auto state = ai.saveState();
    if (RepairHistory history(dir.filePath("history")); history.usable()) {
        history.save({.summary = {.id = "one", .created = QDateTime::currentDateTime(), .updated = QDateTime::currentDateTime(), .title = "title"}, .state = state});
        const auto record = history.load("one");
        QVERIFY(record); QCOMPARE(record->state, state); QCOMPARE(record->summary.title, QString("title"));
        QVERIFY(history.stored("one"));
        // A damaged file is listed, so that it can be deleted, but not opened.
        QFile broken(dir.filePath("history/two.repair")); QVERIFY(broken.open(QIODevice::WriteOnly)); broken.write("TBR1 nonsense"); broken.close();
        QCOMPARE(history.list().size(), 2);
        QVERIFY(!history.load("two"));
        QCOMPARE(history.clear(), 0); QVERIFY(history.list().isEmpty()); QVERIFY(!history.stored("one"));
    }
    {
        MojibakeAi later(&settings);
        QVERIFY(later.restoreState(state));
        QCOMPARE(later.text(), ai.text()); QCOMPARE(later.evidence(), ai.evidence());
        QCOMPARE(later.guessText(), ai.guessText()); QCOMPARE(later.guessCount(), left); QCOMPARE(later.guessSections(), ai.guessSections());
        QCOMPARE(later.guessExplanation().size() + 1, ai.guessExplanation().size());  // only how the last run ended is gone
        QCOMPARE(later.saveState(), state);
        // Text that no longer fits the damaged text is refused, and nothing changes.
        auto changed = state;
        auto damaged = changed[QStringLiteral("local")].toMap();
        auto bytes = damaged[QStringLiteral("bytes")].toByteArray(); bytes[0] = bytes[0] == 'a' ? 'b' : 'a';
        damaged[QStringLiteral("bytes")] = bytes; changed[QStringLiteral("local")] = damaged;
        QVERIFY(!later.restoreState(changed)); QCOMPARE(later.text(), ai.text());
        changed = state; auto chunks = changed[QStringLiteral("chunks")].toArray(); chunks.removeLast(); changed[QStringLiteral("chunks")] = chunks;
        QVERIFY(!later.restoreState(changed)); QVERIFY(!later.restoreState({})); QCOMPARE(later.guessText(), ai.guessText());
    }
    mode = Hold;
    ai.guess();
    QTRY_COMPARE_WITH_TIMEOUT(asked, 3, 10000);
    ai.cancel();
    QVERIFY(!ai.busy()); QCOMPARE(ai.guessCount(), left);
    // A reply that hits the output limit splits the part instead of ending the run.
    mode = LimitOnce; server.hold = false; asked = 0;
    ai.guess();
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(asked, sections - 1 + 2);
    QVERIFY(!ai.guessText().contains(QChar(mojibake::LossyGbkRecovery::UnknownMark)));
    QCOMPARE(garbled(ai.guessText()), local->source);
}
void TestAiRefinement::sectionsAreVoted() {
    const auto local = voteFixture();
    QVERIFY(local->success);
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    // Every reply gets another third of the lost characters wrong, with a character whose bytes fit.
    server.onRequest = [&](const QByteArray&) {
        QString text = VoteTruth;
        for (qsizetype i = 0, lost = 0; i < text.size(); ++i)
            if (static_cast<mojibake::CharEvidence>(local->evidence[i]) == mojibake::CharEvidence::Unknown && lost++ % 3 == server.requests % 3)
                text[i] = u'人';
        server.response = sectionReply(text);
    };
    MojibakeAi ai(&settings);
    QCOMPARE(ai.attempts(), 1);
    ai.setAttempts(3);
    QCOMPARE(ai.attempts(), 1);  // spans and chunks are never voted
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    QCOMPARE(ai.attempts(), 3);
    ai.refine(local);
    QCOMPARE(ai.progressMaximum(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 3);
    QCOMPARE(ai.text(), VoteTruth);
    QCOMPARE(ai.progress(), 3);
    QVERIFY(ai.explanation().join('\n').contains("Vote: 1 sections combine 3"));
    QVERIFY(ai.status().contains("all 1 chunks"));
    // One attempt again: the old result is dropped and one request is enough.
    ai.setAttempts(1);
    QVERIFY(!ai.hasResult());
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 4);
}
void TestAiRefinement::voteSurvivesFailuresAndResumes() {
    const auto local = voteFixture();
    QTemporaryDir dir; AppSettings settings(dir.filePath("settings.ini"));
    TestHttpServer server;
    QVERIFY(settings.setAiConfiguration({.baseUrl = server.url(), .model = "test-flash"}));
    MojibakeAi ai(&settings);
    ai.setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    ai.setAttempts(3);
    // One empty reply and one that hands the damaged text back: the good one stands alone.
    server.onRequest = [&](const QByteArray&) {
        server.response = sectionReply(server.requests == 1 ? QString() : server.requests == 2 ? local->source : VoteTruth);
    };
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 3);
    QCOMPARE(ai.text(), VoteTruth);
    QVERIFY(!ai.explanation().join('\n').contains("Vote:"));
    // Nothing but the damaged text back: a failure, not a repair.
    ai.reset();
    server.onRequest = [&](const QByteArray&) { server.response = sectionReply(local->source); };
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests, 6);
    QCOMPARE(ai.text(), local->text);
    QVERIFY(ai.explanation().join('\n').contains("damaged text instead of a repair"));
    // Truncated replies split the section once all of its attempts are back.
    ai.reset();
    server.onRequest = [&](const QByteArray&) { server.response = limitResponse(); };
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QVERIFY(server.requests > 9);
    QCOMPARE(ai.text(), local->text);
    // Cancelling keeps the verified replies; continuing asks only for the missing ones.
    ai.reset();
    const int before = server.requests;
    server.onRequest = [&](const QByteArray&) {
        server.hold = server.requests > before + 2;
        server.response = sectionReply(VoteTruth);
    };
    ai.refine(local);
    QTRY_COMPARE_WITH_TIMEOUT(ai.progress(), 2, 10000);
    ai.cancel();
    QVERIFY(!ai.busy());
    server.hold = false;
    server.onRequest = [&](const QByteArray&) { server.response = sectionReply(VoteTruth); };
    {
        // The same after the program was closed in between.
        MojibakeAi later(&settings);
        QVERIFY(later.restoreState(ai.saveState()));
        QCOMPARE(later.refinementMode(), MojibakeAi::RefinementMode::WholeSection); QCOMPARE(later.attempts(), 3);
        QVERIFY(later.refinementIncomplete()); QCOMPARE(later.source(), local->source);
        const int already = server.requests;
        later.refine(later.local());
        QTRY_VERIFY_WITH_TIMEOUT(!later.busy(), 10000);
        QCOMPARE(server.requests - already, 1);
        QCOMPARE(later.text(), VoteTruth);
        QVERIFY(later.explanation().join('\n').contains("combine 3"));
    }
    {
        // Stopped while the replies were being combined: all three are there and none is asked for again.
        auto state = ai.saveState();
        auto chunks = state[QStringLiteral("chunks")].toArray();
        auto chunk = chunks[0].toMap();
        auto replies = chunk[QStringLiteral("replies")].toArray();
        QCOMPARE(replies.size(), 2);
        // Which characters are only guesses is kept too; version 0.5.0 did not write it.
        auto old = replies[0].toMap();
        QCOMPARE(old[QStringLiteral("guessed")].toByteArray().size() * 2, old[QStringLiteral("text")].toByteArray().size());
        MojibakeAi same(&settings);
        QVERIFY(same.restoreState(state)); QCOMPARE(same.saveState(), state);
        old.remove(QStringLiteral("guessed"));
        replies.append(old);
        chunk[QStringLiteral("replies")] = replies; chunks[0] = chunk; state[QStringLiteral("chunks")] = chunks;
        MojibakeAi later(&settings);
        QVERIFY(later.restoreState(state));
        const int already = server.requests;
        later.refine(later.local());
        QTRY_VERIFY_WITH_TIMEOUT(!later.busy(), 10000);
        QCOMPARE(server.requests, already);
        QCOMPARE(later.text(), VoteTruth);
    }
    const int sent = server.requests;
    ai.refine(local);
    QTRY_VERIFY_WITH_TIMEOUT(!ai.busy(), 10000);
    QCOMPARE(server.requests - sent, 1);
    QCOMPARE(ai.text(), VoteTruth);
    QVERIFY(ai.explanation().join('\n').contains("combine 3"));
}
}
QTEST_GUILESS_MAIN(TestAiRefinement)
#include "TestAiRefinement.moc"
