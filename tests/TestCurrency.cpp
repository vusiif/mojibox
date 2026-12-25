#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "CurrencyMath.h"
#include "CurrencyNames.h"
#include "CurrencyState.h"
#include "NoteCalcUnits.h"

using namespace currency;

class TestCurrency : public QObject {
    Q_OBJECT

private slots:
    void amounts_data();
    void amounts();
    void numbersAreReadable();
    void everyKnownCurrencyHasNames();
    void searchFindsCodesNamesAndAliases();
    void choicesAreRemembered();
};

void TestCurrency::amounts_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<double>("value");
    QTest::newRow("plain") << "100" << true << 100.0;
    QTest::newRow("thousands") << "1,234,567.5" << true << 1234567.5;
    QTest::newRow("spaces") << " 12 000 " << true << 12000.0;
    QTest::newRow("full width") << QStringLiteral("１，２３４．５") << true << 1234.5;
    QTest::newRow("no whole part") << ".5" << true << 0.5;
    QTest::newRow("still typing") << "3." << true << 3.0;
    QTest::newRow("negative") << "-20" << true << -20.0;
    QTest::newRow("decimal comma") << "1,5" << false << 0.0;
    QTest::newRow("empty") << "" << false << 0.0;
    QTest::newRow("sign only") << "-" << false << 0.0;
    QTest::newRow("exponent") << "1e5" << false << 0.0;
    QTest::newRow("word") << "nan" << false << 0.0;
    QTest::newRow("too large") << "1000000000001" << false << 0.0;
}

void TestCurrency::amounts() {
    QFETCH(QString, text);
    QFETCH(bool, valid);
    QFETCH(double, value);
    const auto amount = CurrencyMath::parseAmount(text);
    QCOMPARE(amount.has_value(), valid);
    if (valid) QCOMPARE(*amount, value);
}

void TestCurrency::numbersAreReadable() {
    QCOMPARE(CurrencyMath::formatAmount(1234.5, "CNY"), QString("1,234.50"));
    QCOMPARE(CurrencyMath::formatAmount(1234.5678, "KWD"), QString("1,234.568"));
    QCOMPARE(CurrencyMath::formatAmount(16195.4, "JPY"), QString("16,195"));
    QCOMPARE(CurrencyMath::formatAmount(0, "CNY"), QString("0.00"));
    QCOMPARE(CurrencyMath::formatAmount(0.5, "CNY"), QString("0.50"));
    // One dong is not "0.00" dollars.
    QCOMPARE(CurrencyMath::formatAmount(1 / 25300.0, "USD"), QString("0.00003953"));
    QCOMPARE(CurrencyMath::formatRate(6.6887), QString("6.6887"));
    QCOMPARE(CurrencyMath::formatRate(18429), QString("18,429"));
    QCOMPARE(CurrencyMath::formatRate(1 / 18429.0), QString("0.0000542623"));
    QCOMPARE(CurrencyMath::formatRate(100), QString("100"));
}

void TestCurrency::everyKnownCurrencyHasNames() {
    for (const auto& code : notecalc::UnitRegistry::defaultCurrencyUnitsPerUsd().keys()) QVERIFY2(CurrencyNames::find(code), qPrintable(code));
    // The codes open.er-api.com returned on 2026-12-25.
    const QStringList codes = QString("USD AED AFN ALL AMD ANG AOA ARS AUD AWG AZN BAM BBD BDT BGN BHD BIF BMD BND BOB BRL BSD BTN BWP BYN BZD CAD CDF CHF CLF CLP CNH CNY COP CRC CUP CVE CZK DJF DKK DOP DZD EGP ERN ETB EUR FJD FKP FOK GBP GEL GGP GHS GIP GMD GNF GTQ GYD HKD HNL HRK HTG HUF IDR ILS IMP INR IQD IRR ISK JEP JMD JOD JPY KES KGS KHR KID KMF KRW KWD KYD KZT LAK LBP LKR LRD LSL LYD MAD MDL MGA MKD MMK MNT MOP MRU MUR MVR MWK MXN MYR MZN NAD NGN NIO NOK NPR NZD OMR PAB PEN PGK PHP PKR PLN PYG QAR RON RSD RUB RWF SAR SBD SCR SDG SEK SGD SHP SLE SLL SOS SRD SSP STN SYP SZL THB TJS TMT TND TOP TRY TTD TVD TWD TZS UAH UGX UYU UZS VES VND VUV WST XAF XCD XCG XDR XOF XPF YER ZAR ZMW ZWG ZWL").split(' ');
    QCOMPARE(codes.size(), 166);
    for (const auto* locale : {"en", "zh_CN", "zh_TW"}) {
        QStringList names;
        for (const auto& code : codes) {
            const QString name = CurrencyNames::name(code, locale);
            QVERIFY2(!name.isEmpty() && !names.contains(name), qPrintable(code + ' ' + name));
            names << name;
        }
    }
    QVERIFY(CurrencyNames::name("QQQ", "en").isEmpty());
    QCOMPARE(CurrencyNames::sorted({"ZAR", "QQQ", "AFN", "CNY"}), QStringList({"CNY", "AFN", "ZAR", "QQQ"}));
}

void TestCurrency::searchFindsCodesNamesAndAliases() {
    const QStringList codes = notecalc::UnitRegistry::defaultCurrencyUnitsPerUsd().keys() + QStringList{"ISK", "CNH", "MOP"};
    const auto first = [&codes](const QString& query) { return CurrencyNames::search(codes, query).value(0); };
    QCOMPARE(CurrencyNames::search(codes, "").size(), codes.size());
    QCOMPARE(first(""), QString("CNY"));
    QCOMPARE(first("jpy"), QString("JPY"));
    QCOMPARE(first("rmb"), QString("CNY"));
    QCOMPARE(first(QStringLiteral("块")), QString("CNY"));
    QCOMPARE(first(QStringLiteral("元")), QString("CNY"));
    QCOMPARE(first(QStringLiteral("美金")), QString("USD"));
    QCOMPARE(first(QStringLiteral("€")), QString("EUR"));
    QCOMPARE(first(QStringLiteral("冰岛")), QString("ISK"));
    QCOMPARE(first(QStringLiteral("冰島")), QString("ISK"));
    QCOMPARE(first("swiss"), QString("CHF"));
    QCOMPARE(CurrencyNames::search(codes, QStringLiteral("克朗")).size(), 5);
    QCOMPARE(first("kr won"), QString("KRW"));
    QVERIFY(CurrencyNames::search(codes, "qqq").isEmpty());
}

void TestCurrency::choicesAreRemembered() {
    QTemporaryDir dir;
    const QString path = dir.filePath("new/currency_converter.json");
    QCOMPARE(CurrencyState::load(path, "zh_CN").to, QString("CNY"));
    QCOMPARE(CurrencyState::load(path, "zh_TW").to, QString("TWD"));
    QVERIFY((CurrencyState{"ISK", "JPY", {"EUR"}}.save(path)));
    auto state = CurrencyState::load(path, "zh_CN");
    QCOMPARE(state.from, QString("ISK"));
    QCOMPARE(state.to, QString("JPY"));
    QCOMPARE(state.favourites, QStringList{"EUR"});
    // An empty list is a choice too.
    QVERIFY((CurrencyState{"ISK", "JPY", {}}.save(path)));
    QVERIFY(CurrencyState::load(path, "zh_CN").favourites.isEmpty());

    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(R"({"from":"EUR","to":"EUR","favourites":["USD","USD",7,"<b>"]})");
    file.close();
    state = CurrencyState::load(path, "zh_CN");
    QVERIFY(state.from != state.to);
    QCOMPARE(state.favourites, QStringList{"USD"});
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("{ broken");
    file.close();
    QCOMPARE(CurrencyState::load(path, "zh_CN").from, QString("USD"));
}

QTEST_GUILESS_MAIN(TestCurrency)
#include "TestCurrency.moc"
