#pragma once

#include <QString>
#include <optional>

namespace currency {

class CurrencyMath {
public:
    static constexpr double MaxAmount = 1e12;

    // Reads "1,234.5" and full-width digits. A comma only counts between thousands, so
    // that "1,5" is refused instead of read as 15.
    static std::optional<double> parseAmount(const QString& text);
    // With the decimals of the currency; amounts below 1 keep four significant digits.
    static QString formatAmount(double amount, const QString& code);
    // Six significant digits, never in exponent form.
    static QString formatRate(double rate);
};

} // namespace currency
