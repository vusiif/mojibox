#include "NoteCalcRates.h"
#include "NoteCalcUnits.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimeZone>
#include <QTimer>
#include <cmath>

namespace notecalc {

namespace {

bool isIsoCurrencyCode(const QString& key) {
    if (key.size() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        const QChar c = key.at(i);
        if (c < QLatin1Char('A') || c > QLatin1Char('Z')) return false;
    }
    return true;
}

// Built-in rates fill in for currencies the reply lacks and are listed in builtInCodes.
bool extractRatesObject(const QJsonObject& ratesObj, ExchangeRateCache* out) {
    if (ratesObj.isEmpty()) return false;
    QHash<QString, double> merged = UnitRegistry::defaultCurrencyUnitsPerUsd();
    QSet<QString> builtIn(merged.keyBegin(), merged.keyEnd());
    int validCount = 0;
    for (auto it = ratesObj.constBegin(); it != ratesObj.constEnd(); ++it) {
        const QString code = it.key().trimmed().toUpper();
        if (!isIsoCurrencyCode(code)) continue;
        const double v = it.value().toDouble(0.0);
        if (std::isfinite(v) && v > 0.0) {
            merged.insert(code, v);
            builtIn.remove(code);
            ++validCount;
        }
    }
    if (validCount < 5) return false;
    // Every rate is a number of units per dollar, so the dollar itself is never out of date.
    merged.insert(QStringLiteral("USD"), 1.0);
    builtIn.remove(QStringLiteral("USD"));
    out->unitsPerUsd = std::move(merged);
    out->builtInCodes = std::move(builtIn);
    return true;
}

} // namespace

QUrl NoteCalcRates::defaultPrimaryUrl() {
    return QUrl(QStringLiteral("https://open.er-api.com/v6/latest/USD"));
}

QUrl NoteCalcRates::defaultFallbackUrl() {
    // Reference rates of the European Central Bank for about 30 currencies.
    return QUrl(QStringLiteral("https://api.frankfurter.dev/v1/latest?base=USD"));
}

NoteCalcRates::Source NoteCalcRates::sourceOf(const ExchangeRateCache& cache) {
    if (cache.source.contains(QLatin1String("er-api.com")))
        return {QStringLiteral("Rates By Exchange Rate API"), QStringLiteral("https://www.exchangerate-api.com")};
    if (cache.source.contains(QLatin1String("frankfurter")))
        return {QStringLiteral("Frankfurter (ECB)"), QStringLiteral("https://frankfurter.dev")};
    return {cache.source, {}};
}

QString NoteCalcRates::sourceLink(const ExchangeRateCache& cache, const QString& color) {
    const auto source = sourceOf(cache);
    if (source.page.isEmpty()) return source.name.toHtmlEscaped();
    return QStringLiteral("<a href=\"%1\" style=\"color:%2\">%3</a>").arg(source.page, color, source.name);
}

bool NoteCalcRates::isAllowedEndpointUrl(const QUrl& url) {
    if (!url.isValid()) return false;
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("https")) return !url.host().isEmpty();
    if (scheme == QLatin1String("http")) {
        const QString host = url.host().toLower();
        if (host == QLatin1String("localhost")) return true;
        QHostAddress addr;
        return addr.setAddress(host) && addr.isLoopback();
    }
    return false;
}

bool NoteCalcRates::parseOpenErApiJson(const QByteArray& payload, ExchangeRateCache* out, QString* error) {
    if (payload.isEmpty() || payload.size() > MaxPayloadBytes) {
        if (error) *error = QStringLiteral("Invalid or oversized exchange rate payload");
        return false;
    }
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("Invalid JSON response");
        return false;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("result")).toString() != QLatin1String("success")) {
        if (error) *error = QStringLiteral("Exchange rate API did not report success");
        return false;
    }
    if (root.value(QStringLiteral("base_code")).toString().toUpper() != QLatin1String("USD")) {
        if (error) *error = QStringLiteral("Unexpected base currency");
        return false;
    }
    ExchangeRateCache parsed;
    if (!extractRatesObject(root.value(QStringLiteral("rates")).toObject(), &parsed)) {
        if (error) *error = QStringLiteral("No valid rates in API payload");
        return false;
    }
    if (out) {
        *out = std::move(parsed);
        out->source = QStringLiteral("open.er-api.com");
        const auto updated = static_cast<qint64>(root.value(QStringLiteral("time_last_update_unix")).toDouble(0.0));
        if (updated > 0) out->ratesDate = QDateTime::fromSecsSinceEpoch(updated, QTimeZone::UTC).date();
        out->updatedAtIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        out->isLive = true;
    }
    return true;
}

bool NoteCalcRates::parseFrankfurterJson(const QByteArray& payload, ExchangeRateCache* out, QString* error) {
    if (payload.isEmpty() || payload.size() > MaxPayloadBytes) {
        if (error) *error = QStringLiteral("Invalid or oversized exchange rate payload");
        return false;
    }
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("Invalid JSON response");
        return false;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("base")).toString().toUpper() != QLatin1String("USD")) {
        if (error) *error = QStringLiteral("Unexpected base currency");
        return false;
    }
    ExchangeRateCache parsed;
    if (!extractRatesObject(root.value(QStringLiteral("rates")).toObject(), &parsed)) {
        if (error) *error = QStringLiteral("No valid rates in API payload");
        return false;
    }
    if (out) {
        *out = std::move(parsed);
        out->source = QStringLiteral("frankfurter.dev");
        out->ratesDate = QDate::fromString(root.value(QStringLiteral("date")).toString(), Qt::ISODate);
        out->updatedAtIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        out->isLive = true;
    }
    return true;
}

bool NoteCalcRates::parseRatesResponse(const QByteArray& payload,
                                       const QString& sourceHint,
                                       ExchangeRateCache* out,
                                       QString* error) {
    QString err1;
    if (parseOpenErApiJson(payload, out, &err1)) {
        if (out && !sourceHint.isEmpty()) out->source = sourceHint;
        return true;
    }
    QString err2;
    if (parseFrankfurterJson(payload, out, &err2)) {
        if (out && !sourceHint.isEmpty()) out->source = sourceHint;
        return true;
    }
    if (error) *error = err1.isEmpty() ? err2 : err1;
    return false;
}

ExchangeRateCache NoteCalcRates::loadCacheFromFile(const QString& filePath) {
    ExchangeRateCache cache;
    cache.unitsPerUsd = UnitRegistry::defaultCurrencyUnitsPerUsd();
    cache.source = QStringLiteral("offline");
    cache.isLive = false;

    QFile file(filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return cache;
    }
    const QByteArray raw = file.read(MaxPayloadBytes + 1);
    if (raw.size() > MaxPayloadBytes) {
        return cache;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return cache;
    }
    const QJsonObject root = doc.object();
    auto ratesObj = root.value(QStringLiteral("rates")).toObject();
    if (root.value(QStringLiteral("schemaVersion")).toInt() < 2
        && root.value(QStringLiteral("source")).toString().contains(QLatin1String("frankfurter"))) {
        // Earlier versions saved the built-in rates among those of this service, which has fewer currencies.
        const auto builtIn = UnitRegistry::defaultCurrencyUnitsPerUsd();
        for (auto it = builtIn.constBegin(); it != builtIn.constEnd(); ++it)
            if (it.key() != QLatin1String("USD") && ratesObj.value(it.key()).toDouble() == it.value()) ratesObj.remove(it.key());
    }
    if (!extractRatesObject(ratesObj, &cache)) {
        return cache;
    }
    cache.ratesDate = QDate::fromString(root.value(QStringLiteral("ratesDate")).toString(), Qt::ISODate);
    cache.source = root.value(QStringLiteral("source")).toString(QStringLiteral("cached"));
    cache.updatedAtIso = root.value(QStringLiteral("updatedAtIso")).toString();
    cache.isLive = true;
    return cache;
}

bool NoteCalcRates::saveCacheToFile(const QString& filePath, const ExchangeRateCache& cache, QString* error) {
    const QFileInfo fi(filePath);
    if (!fi.dir().exists() && !QDir().mkpath(fi.absolutePath())) {
        if (error) *error = QStringLiteral("Failed to create cache directory");
        return false;
    }
    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), 2);
    root.insert(QStringLiteral("source"), cache.source);
    if (cache.ratesDate.isValid()) root.insert(QStringLiteral("ratesDate"), cache.ratesDate.toString(Qt::ISODate));
    root.insert(QStringLiteral("updatedAtIso"), cache.updatedAtIso);

    QJsonObject ratesObj;
    for (auto it = cache.unitsPerUsd.constBegin(); it != cache.unitsPerUsd.constEnd(); ++it) {
        if (!cache.builtInCodes.contains(it.key()) && isIsoCurrencyCode(it.key()) && std::isfinite(it.value()) && it.value() > 0.0) {
            ratesObj.insert(it.key(), it.value());
        }
    }
    root.insert(QStringLiteral("rates"), ratesObj);

    QSaveFile save(filePath);
    if (!save.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = save.errorString();
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (save.write(bytes) != bytes.size() || !save.commit()) {
        save.cancelWriting();
        if (error) *error = save.errorString();
        return false;
    }
    return true;
}

// --- ExchangeRateFetcher ---

ExchangeRateFetcher::ExchangeRateFetcher(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)) {}

void ExchangeRateFetcher::fetchLatest(const QUrl& primaryUrl, const QUrl& fallbackUrl, int timeoutMs) {
    if (m_fetching) return;
    if (!NoteCalcRates::isAllowedEndpointUrl(primaryUrl)) {
        emit finished(false, {}, QStringLiteral("Blocked non-HTTPS exchange rate endpoint"));
        return;
    }
    m_fetching = true;
    startRequest(primaryUrl, fallbackUrl, timeoutMs);
}

void ExchangeRateFetcher::startRequest(const QUrl& url, const QUrl& fallbackUrl, int timeoutMs) {
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("User-Agent", "Mojibox-NoteCalc/1.0");

    QNetworkReply* reply = m_nam->get(req);
    auto* timer = new QTimer(reply);
    timer->setSingleShot(true);
    timer->setInterval(std::clamp(timeoutMs, 1000, 30000));

    auto timedOut = std::make_shared<bool>(false);
    connect(timer, &QTimer::timeout, reply, [reply, timedOut] {
        *timedOut = true;
        reply->abort();
    });
    timer->start();

    auto buffer = std::make_shared<QByteArray>();
    auto oversized = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, reply, [reply, buffer, oversized] {
        if (*oversized) return;
        *buffer += reply->read(NoteCalcRates::MaxPayloadBytes - buffer->size() + 1);
        if (buffer->size() > NoteCalcRates::MaxPayloadBytes) {
            *oversized = true;
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, timer, timedOut, buffer, oversized, url, fallbackUrl, timeoutMs] {
        timer->stop();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        QString errMsg;
        if (*timedOut) {
            errMsg = QStringLiteral("Exchange rate request timed out");
        } else if (*oversized) {
            errMsg = QStringLiteral("Exchange rate response exceeded 512 KiB limit");
        } else if (httpStatus >= 300 && httpStatus < 400) {
            errMsg = QStringLiteral("Redirects are disabled for exchange rate requests");
        } else if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            errMsg = httpStatus > 0
                ? QStringLiteral("HTTP %1").arg(httpStatus)
                : netErrStr;
        } else {
            ExchangeRateCache parsed;
            if (NoteCalcRates::parseRatesResponse(*buffer, url.host(), &parsed, &errMsg)) {
                m_fetching = false;
                emit finished(true, parsed, {});
                return;
            }
        }

        if (fallbackUrl.isValid() && NoteCalcRates::isAllowedEndpointUrl(fallbackUrl)) {
            startRequest(fallbackUrl, {}, timeoutMs);
            return;
        }

        m_fetching = false;
        emit finished(false, {}, errMsg);
    });
}

// --- ExchangeRateStore ---

std::shared_ptr<ExchangeRateStore> ExchangeRateStore::forFile(const QString& filePath) {
    static QHash<QString, std::weak_ptr<ExchangeRateStore>> stores;
    if (const auto known = stores.value(filePath).lock(); known && !filePath.isEmpty()) return known;
    const std::shared_ptr<ExchangeRateStore> store(new ExchangeRateStore(filePath));
    if (!filePath.isEmpty()) stores.insert(filePath, store);
    return store;
}

ExchangeRateStore::ExchangeRateStore(const QString& filePath)
    : m_filePath(filePath), m_rates(NoteCalcRates::loadCacheFromFile(filePath)), m_fetcher(new ExchangeRateFetcher(this)) {
    connect(m_fetcher, &ExchangeRateFetcher::finished, this,
            [this](const bool ok, const ExchangeRateCache& cache, const QString& error) {
                if (ok) {
                    m_rates = cache;
                    if (!m_filePath.isEmpty()) NoteCalcRates::saveCacheToFile(m_filePath, cache);
                }
                emit refreshFinished(ok, error);
            });
}

void ExchangeRateStore::refresh() {
    if (isRefreshing()) return;
    m_fetcher->fetchLatest(m_primaryUrl, m_fallbackUrl);
    if (isRefreshing()) emit refreshStarted();
}

void ExchangeRateStore::setEndpoints(const QUrl& primaryUrl, const QUrl& fallbackUrl) {
    m_primaryUrl = primaryUrl;
    m_fallbackUrl = fallbackUrl;
}

} // namespace notecalc
