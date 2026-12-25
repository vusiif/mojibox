#include "CurrencyMath.h"
#include "CurrencyNames.h"

#include <QLocale>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace currency {

namespace {

// Rounds to at most the given decimals and drops zeros at the end beyond the least ones.
QString rounded(const double value, const int decimals, const int least) {
    static const QLocale format(QLocale::English, QLocale::UnitedStates);
    QString text = format.toString(value, 'f', decimals);
    for (int extra = decimals - least; extra > 0 && text.endsWith(QLatin1Char('0')); --extra) text.chop(1);
    if (text.endsWith(QLatin1Char('.'))) text.chop(1);
    return text;
}

// The decimals that show this many significant digits.
int decimalsFor(const double value, const int digits) {
    return std::clamp(digits - 1 - static_cast<int>(std::floor(std::log10(std::abs(value)))), 0, 14);
}

} // namespace

std::optional<double> CurrencyMath::parseAmount(const QString& text) {
    // Compatibility composition turns full-width digits, commas and points into plain ones.
    QString plain = text.normalized(QString::NormalizationForm_KC);
    plain.remove(QLatin1Char(' ')).remove(QLatin1Char('_'));
    static const QRegularExpression number(QStringLiteral("^[+-]?(?:[0-9]+|[0-9]{1,3}(?:,[0-9]{3})+)?(?:\\.[0-9]*)?$"));
    if (!number.match(plain).hasMatch()) return std::nullopt;
    bool ok = false;
    const double value = plain.remove(QLatin1Char(',')).toDouble(&ok);
    if (!ok || std::abs(value) > MaxAmount) return std::nullopt;
    return value;
}

QString CurrencyMath::formatAmount(const double amount, const QString& code) {
    const int least = CurrencyNames::decimals(code);
    if (amount == 0.0 || std::abs(amount) >= 1.0) return rounded(amount, least, least);
    return rounded(amount, std::max(least, decimalsFor(amount, 4)), least);
}

QString CurrencyMath::formatRate(const double rate) {
    if (!(rate > 0.0) || !std::isfinite(rate)) return {};
    return rounded(rate, decimalsFor(rate, 6), 0);
}

} // namespace currency
