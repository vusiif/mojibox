#pragma once

#include <QString>
#include <QStringList>

namespace currency {

struct CurrencyInfo {
    const char* code;
    int decimals; // of its smallest unit, by ISO 4217
    const char* en;
    const char* zhCN;
    const char* zhTW;
};

class CurrencyNames {
public:
    // Null for a code that is not in the table.
    static const CurrencyInfo* find(const QString& code);
    // The name in one of the languages of the app; empty if the code is unknown.
    static QString name(const QString& code, const QString& locale);
    static int decimals(const QString& code);
    // Common currencies first, then by code.
    static QStringList sorted(QStringList codes);
    // Those of the codes whose code, name (in any language) or alias contains every word of
    // the query, the closest first.
    static QStringList search(const QStringList& codes, const QString& query);
};

} // namespace currency
