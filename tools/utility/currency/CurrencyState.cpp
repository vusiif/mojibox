#include "CurrencyState.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace currency {

namespace {
constexpr qint64 kMaxBytes = 16 * 1024;

bool isCode(const QString& text) {
    static const QRegularExpression code(QStringLiteral("^[A-Z]{3}$"));
    return code.match(text).hasMatch();
}
} // namespace

CurrencyState CurrencyState::defaults(const QString& locale) {
    if (locale == QLatin1String("zh_CN")) return {"USD", "CNY", {"EUR", "JPY", "HKD", "GBP"}};
    if (locale == QLatin1String("zh_TW")) return {"USD", "TWD", {"JPY", "EUR", "HKD", "CNY"}};
    return {"USD", "EUR", {"GBP", "JPY", "CNY"}};
}

CurrencyState CurrencyState::load(const QString& filePath, const QString& locale) {
    CurrencyState state = defaults(locale);
    QFile file(filePath);
    if (filePath.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > kMaxBytes) return state;
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return state;
    const auto root = document.object();
    if (const auto code = root.value("from").toString(); isCode(code)) state.from = code;
    if (const auto code = root.value("to").toString(); isCode(code)) state.to = code;
    if (state.from == state.to) {
        state.from = defaults(locale).from;
        state.to = defaults(locale).to;
    }
    if (const auto list = root.value("favourites"); list.isArray()) {
        state.favourites.clear();
        for (const auto& value : list.toArray())
            if (const auto code = value.toString(); isCode(code) && !state.favourites.contains(code) && state.favourites.size() < MaxFavourites)
                state.favourites << code;
    }
    return state;
}

bool CurrencyState::save(const QString& filePath) const {
    if (filePath.isEmpty() || !QDir().mkpath(QFileInfo(filePath).absolutePath())) return false;
    const QJsonObject root{{"schemaVersion", 1}, {"from", from}, {"to", to}, {"favourites", QJsonArray::fromStringList(favourites)}};
    QSaveFile file(filePath);
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(root).toJson()) > 0 && file.commit();
}

} // namespace currency
