#pragma once

#include <QString>
#include <QStringList>

namespace currency {

// The currencies the user chose last.
struct CurrencyState {
    static constexpr int MaxFavourites = 12;

    QString from;
    QString to;
    QStringList favourites;

    static CurrencyState defaults(const QString& locale);
    // The defaults take the place of anything that is missing or damaged.
    static CurrencyState load(const QString& filePath, const QString& locale);
    bool save(const QString& filePath) const;
};

} // namespace currency
