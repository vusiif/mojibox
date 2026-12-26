#include <QTest>
#include "PolynomialSolver.h"
#include "PolynomialTypes.h"
#include <cmath>
#include <limits>
#include <random>

using namespace poly;

class TestPolynomial : public QObject {
    Q_OBJECT

private slots:
    void testLinear();
    void testQuadraticReal();
    void testScaledQuadratic();
    void testQuadraticDoubleRoot();
    void testQuadraticComplex();
    void testCubicReal();
    void testCubicComplex();
    void testCubicCasusIrreducibilis();
    void testQuarticBiquadratic();
    void testQuarticPureComplex();
    void testQuarticGeneralFerrari();
    void testQuarticMultiplicityAndScaling();
    void testNonFiniteCoefficients();
    void rootsOfVeryDifferentSize();
};

void TestPolynomial::testLinear() {
    auto res = PolynomialSolver::solve({2.0, -6.0});
    QCOMPARE(res.degree, 1);
    QCOMPARE(res.realRootCount, 1);
    QCOMPARE(res.roots.size(), 1);
    QVERIFY(std::abs(res.roots[0].value.real() - 3.0) < 1e-6);
}

void TestPolynomial::testQuadraticReal() {
    // x^2 - 5x + 6 = 0 -> roots 3, 2
    auto res = PolynomialSolver::solve({1.0, -5.0, 6.0});
    QCOMPARE(res.degree, 2);
    QCOMPARE(res.realRootCount, 2);
    QCOMPARE(res.complexPairCount, 0);

    QVERIFY(std::abs(res.roots[0].value.real() - 3.0) < 1e-6);
    QVERIFY(std::abs(res.roots[1].value.real() - 2.0) < 1e-6);
}

void TestPolynomial::testScaledQuadratic() {
    for (double scale : {1e-6, 1e-100, 1e100}) {
        const auto result = PolynomialSolver::solve({scale, 0.0, -0.01 * scale});
        QCOMPARE(result.degree, 2);
        QCOMPARE(result.roots.size(), 2);
        QVERIFY(std::abs(result.roots[0].value.real() - 0.1) < 1e-12);
        QVERIFY(std::abs(result.roots[1].value.real() + 0.1) < 1e-12);
    }
}

void TestPolynomial::testQuadraticDoubleRoot() {
    // x^2 - 4x + 4 = 0 -> root 2 (multiplicity 2)
    auto res = PolynomialSolver::solve({1.0, -4.0, 4.0});
    QCOMPARE(res.degree, 2);
    QCOMPARE(res.roots.size(), 1);
    QCOMPARE(res.roots[0].multiplicity, 2);
    QVERIFY(std::abs(res.roots[0].value.real() - 2.0) < 1e-6);
}

void TestPolynomial::testQuadraticComplex() {
    // x^2 + 1 = 0 -> roots +i, -i
    auto res = PolynomialSolver::solve({1.0, 0.0, 1.0});
    QCOMPARE(res.degree, 2);
    QCOMPARE(res.realRootCount, 0);
    QCOMPARE(res.complexPairCount, 1);
    QCOMPARE(res.roots.size(), 2);
    QVERIFY(std::abs(std::abs(res.roots[0].value.imag()) - 1.0) < 1e-6);
}

void TestPolynomial::testCubicReal() {
    // (x + 2)(x^2 - 2x - 2) = x^3 - 6x - 4 = 0 -> roots -2, 1 + sqrt(3) ~= 2.732, 1 - sqrt(3) ~= -0.732
    auto res = PolynomialSolver::solve({1.0, 0.0, -6.0, -4.0});
    QCOMPARE(res.degree, 3);
    QCOMPARE(res.realRootCount, 3);
    QCOMPARE(res.complexPairCount, 0);

    bool hasNeg2 = false;
    for (const auto& r : res.roots) {
        if (std::abs(r.value.real() - (-2.0)) < 1e-5) hasNeg2 = true;
    }
    QVERIFY(hasNeg2);
}

void TestPolynomial::testCubicComplex() {
    // x^3 - 1 = 0 -> root 1, -0.5 +/- sqrt(3)/2 i
    auto res = PolynomialSolver::solve({1.0, 0.0, 0.0, -1.0});
    QCOMPARE(res.degree, 3);
    QCOMPARE(res.realRootCount, 1);
    QCOMPARE(res.complexPairCount, 1);

    bool hasOne = false;
    for (const auto& r : res.roots) {
        if (r.isReal && std::abs(r.value.real() - 1.0) < 1e-5) hasOne = true;
    }
    QVERIFY(hasOne);
}

void TestPolynomial::testCubicCasusIrreducibilis() {
    // x^3 - 3x + 1 = 0 (Delta < 0, 3 distinct real roots)
    auto res = PolynomialSolver::solve({1.0, 0.0, -3.0, 1.0});
    QCOMPARE(res.degree, 3);
    QCOMPARE(res.realRootCount, 3);
    QCOMPARE(res.complexPairCount, 0);

    for (const auto& r : res.roots) {
        QVERIFY(r.isReal);
        // Verify P(r) ~= 0
        double x = r.value.real();
        double pVal = x * x * x - 3.0 * x + 1.0;
        QVERIFY(std::abs(pVal) < 1e-5);
    }
}

void TestPolynomial::testQuarticBiquadratic() {
    // x^4 - 5x^2 + 4 = 0 -> roots +/- 1, +/- 2
    auto res = PolynomialSolver::solve({1.0, 0.0, -5.0, 0.0, 4.0});
    QCOMPARE(res.degree, 4);
    QCOMPARE(res.realRootCount, 4);
    QCOMPARE(res.complexPairCount, 0);

    QList<double> expected = {2.0, 1.0, -1.0, -2.0};
    for (double expVal : expected) {
        bool found = false;
        for (const auto& r : res.roots) {
            if (std::abs(r.value.real() - expVal) < 1e-5) found = true;
        }
        QVERIFY(found);
    }
}

void TestPolynomial::testQuarticPureComplex() {
    // x^4 + 1 = 0 -> 4 complex roots with magnitude 1
    auto res = PolynomialSolver::solve({1.0, 0.0, 0.0, 0.0, 1.0});
    QCOMPARE(res.degree, 4);
    QCOMPARE(res.realRootCount, 0);
    QCOMPARE(res.complexPairCount, 2);

    for (const auto& r : res.roots) {
        QVERIFY(!r.isReal);
        QVERIFY(std::abs(std::abs(r.value) - 1.0) < 1e-5);
    }
}

void TestPolynomial::testQuarticGeneralFerrari() {
    // (x-1)(x-2)(x-3)(x-4) = x^4 - 10x^3 + 35x^2 - 50x + 24 = 0
    auto res = PolynomialSolver::solve({1.0, -10.0, 35.0, -50.0, 24.0});
    QCOMPARE(res.degree, 4);
    QCOMPARE(res.realRootCount, 4);
    QCOMPARE(res.complexPairCount, 0);

    QList<double> expected = {4.0, 3.0, 2.0, 1.0};
    for (double expVal : expected) {
        bool found = false;
        for (const auto& r : res.roots) {
            if (std::abs(r.value.real() - expVal) < 1e-4) found = true;
        }
        QVERIFY(found);
    }
}

void TestPolynomial::testQuarticMultiplicityAndScaling() {
    // x^4 = 0 -> root 0 with multiplicity 4
    auto zeroQuartic = PolynomialSolver::solve({1.0, 0.0, 0.0, 0.0, 0.0});
    QCOMPARE(zeroQuartic.degree, 4);
    QCOMPARE(zeroQuartic.roots.size(), 1);
    QCOMPARE(zeroQuartic.roots[0].multiplicity, 4);
    QCOMPARE(zeroQuartic.realRootCount, 4);

    // (x^2 - 1)^2 = x^4 - 2x^2 + 1 = 0 -> roots +1 (mult 2) and -1 (mult 2)
    auto doublePair = PolynomialSolver::solve({1.0, 0.0, -2.0, 0.0, 1.0});
    QCOMPARE(doublePair.degree, 4);
    QCOMPARE(doublePair.roots.size(), 2);
    QCOMPARE(doublePair.roots[0].multiplicity, 2);
    QCOMPARE(doublePair.roots[1].multiplicity, 2);
    QCOMPARE(doublePair.realRootCount, 4);

    // Scaled cubic: 1e-30 * (x - 1e-4)(x - 2e-4)(x - 3e-4) = 1e-30 * (x^3 - 6e-4 x^2 + 11e-8 x - 6e-12)
    auto smallCubic = PolynomialSolver::solve({1e-30, -6e-34, 1.1e-37, -6e-42});
    QCOMPARE(smallCubic.degree, 3);
    QCOMPARE(smallCubic.realRootCount, 3);
    for (double expectedRoot : {3e-4, 2e-4, 1e-4}) {
        bool found = false;
        for (const auto& r : smallCubic.roots) {
            if (std::abs(r.value.real() - expectedRoot) < 1e-8) found = true;
        }
        QVERIFY(found);
    }

    // Scaled quartic: 1e30 * (x^4 - 5x^2 + 4)
    auto largeQuartic = PolynomialSolver::solve({1e30, 0.0, -5e30, 0.0, 4e30});
    QCOMPARE(largeQuartic.degree, 4);
    QCOMPARE(largeQuartic.realRootCount, 4);

    // Quartic where positive resolvent root m_+ is tiny (< 1e-12) while q != 0:
    // y^4 + 1000 y^2 + 0.01 y - 1 = 0 must NOT discard q into biquadratic form
    const QList<double> smallSQuarticCoeffs = {1.0, 0.0, 1000.0, 0.01, -1.0};
    auto smallSQuartic = PolynomialSolver::solve(smallSQuarticCoeffs);
    QCOMPARE(smallSQuartic.degree, 4);
    int totalMult = 0;
    for (const auto& r : smallSQuartic.roots) {
        totalMult += r.multiplicity;
        const std::complex<double> x = r.value;
        const std::complex<double> pVal = (((x * x + 1000.0) * x) + 0.01) * x - 1.0;
        QVERIFY2(std::abs(pVal) < 1e-9, qPrintable(QString("Residual too large: %1").arg(std::abs(pVal))));
    }
    QCOMPARE(totalMult, 4);

    // Genuinely tiny root (1e-11) must not be snapped to 0 by polishRoot or formatRoot
    // (x - 1)(x + 1)(x - 1e-11) = x^3 - 1e-11 x^2 - x + 1e-11
    auto tinyRootCubic = PolynomialSolver::solve({1.0, -1e-11, -1.0, 1e-11});
    QCOMPARE(tinyRootCubic.realRootCount, 3);
    bool foundTinyRoot = false;
    for (const auto& r : tinyRootCubic.roots) {
        if (std::abs(r.value.real() - 1e-11) < 1e-15) {
            foundTinyRoot = true;
            QVERIFY(r.formatted != QStringLiteral("0.000000"));
            QVERIFY(r.formatted != QStringLiteral("0"));
        }
    }
    QVERIFY(foundTinyRoot);
}

void TestPolynomial::testNonFiniteCoefficients() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    QVERIFY(PolynomialSolver::solve({1.0, nan, 1.0}).roots.isEmpty());
    QVERIFY(PolynomialSolver::solve({1.0, 0.0, inf, 0.0}).roots.isEmpty());
    QVERIFY(PolynomialSolver::solveQuartic(1.0, 0.0, nan, 0.0, 1.0).roots.isEmpty());
}

void TestPolynomial::rootsOfVeryDifferentSize() {
    const auto check = [](const QList<double>& coefficients, const QList<std::complex<double>>& expected) {
        const auto result = PolynomialSolver::solve(coefficients);
        QStringList got;
        int count = 0;
        for (const auto& root : result.roots) { got << root.formatted; count += root.multiplicity; }
        if (!result.reliable || result.degree != coefficients.size() - 1 || count != result.degree
            || result.realRootCount + 2 * result.complexPairCount != count) return "count: " + got.join(", ");
        for (const auto& want : expected) {
            if (std::ranges::none_of(result.roots, [&](const ComplexRoot& root) {
                    return std::abs(root.value - want) <= 1e-6 * std::abs(want) && root.isReal == (want.imag() == 0.0);
                })) return QString("%1 missing in ").arg(want.real()) + got.join(", ");
        }
        return QString();
    };
    using namespace std::complex_literals;
    // A small first coefficient is still there: it stands for a large root.
    for (const double a : {1e-6, 1e-9, 1e-11, 1e-13, 1e-20, 1e-100}) {
        const double large = -1.0 / a;
        QCOMPARE(check({a, 1.0, 0.0, 0.0}, {0.0, large}), QString());
        if (a < 1e-7) QCOMPARE(check({a, 1.0, -3.0, 0.0}, {0.0, 3.0, large}), QString());
        if (a < 1e-7) QCOMPARE(check({a, 1.0, -3.0, 2.0}, {1.0, 2.0, large}), QString());
        QCOMPARE(check({a, 0.0, 1.0, 0.0}, {0.0, 1i * std::sqrt(1.0 / a), -1i * std::sqrt(1.0 / a)}), QString());
        QCOMPARE(check({a, 1.0, 0.0, 0.0, 0.0}, {0.0, large}), QString());
        if (a < 1e-7) QCOMPARE(check({a, 1.0, -6.0, 11.0, -6.0}, {1.0, 2.0, 3.0, large}), QString());
    }
    QCOMPARE(PolynomialSolver::solve({0.0, 1.0, -3.0, 2.0}).degree, 2);
    // Roots spread over many sizes: always found, and the equation is met.
    std::mt19937 random(7);
    std::uniform_real_distribution<double> exponent(-9.0, 9.0), sign(-1.0, 1.0);
    for (int i = 0; i < 4000; ++i) {
        QList<double> coefficients{std::pow(10.0, exponent(random))};
        for (int k = 0; k < 3 + i % 2; ++k) {
            const double root = std::copysign(std::pow(10.0, exponent(random)), sign(random));
            coefficients.append(0.0);
            for (qsizetype j = coefficients.size() - 1; j > 0; --j) coefficients[j] -= root * coefficients[j - 1];
        }
        const auto result = PolynomialSolver::solve(coefficients);
        QVERIFY2(result.reliable && result.realRootCount == result.degree, qPrintable(QString("case %1: %2").arg(i).arg(result.equationString)));
    }
    // Beyond what a double can hold: said, not passed off as an answer.
    const auto beyond = PolynomialSolver::solve({1e-320, 1.0, 0.0, 0.0});
    QVERIFY(!beyond.reliable);
    for (const auto& root : beyond.roots) QVERIFY(std::isfinite(std::abs(root.value)));
}

QTEST_MAIN(TestPolynomial)
#include "TestPolynomial.moc"
