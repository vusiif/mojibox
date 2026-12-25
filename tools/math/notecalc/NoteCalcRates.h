#pragma once

#include "NoteCalcTypes.h"
#include <QObject>
#include <QUrl>
#include <memory>

class QNetworkAccessManager;

namespace notecalc {

class NoteCalcRates {
public:
    static constexpr qint64 MaxPayloadBytes = 512 * 1024;
    static constexpr int DefaultTimeoutMs = 12000;

    static QUrl defaultPrimaryUrl();
    static QUrl defaultFallbackUrl();

    // The service that made the rates, as it wants to be named, and its page.
    struct Source {
        QString name;
        QString page;
    };
    static Source sourceOf(const ExchangeRateCache& cache);
    // The same as a link for a label. ExchangeRate-API allows free use only with this link.
    static QString sourceLink(const ExchangeRateCache& cache, const QString& color);
    // The day of the download; for rates saved before their own date was kept.
    static QString downloadDay(const ExchangeRateCache& cache) { return cache.updatedAtIso.left(10); }

    static bool isAllowedEndpointUrl(const QUrl& url);

    static bool parseOpenErApiJson(const QByteArray& payload, ExchangeRateCache* out, QString* error = nullptr);
    static bool parseFrankfurterJson(const QByteArray& payload, ExchangeRateCache* out, QString* error = nullptr);
    static bool parseRatesResponse(const QByteArray& payload,
                                   const QString& sourceHint,
                                   ExchangeRateCache* out,
                                   QString* error = nullptr);

    static ExchangeRateCache loadCacheFromFile(const QString& filePath);
    static bool saveCacheToFile(const QString& filePath, const ExchangeRateCache& cache, QString* error = nullptr);
};

class ExchangeRateFetcher : public QObject {
    Q_OBJECT

public:
    explicit ExchangeRateFetcher(QObject* parent = nullptr);

    bool isFetching() const { return m_fetching; }
    void fetchLatest(const QUrl& primaryUrl = NoteCalcRates::defaultPrimaryUrl(),
                     const QUrl& fallbackUrl = NoteCalcRates::defaultFallbackUrl(),
                     int timeoutMs = NoteCalcRates::DefaultTimeoutMs);

signals:
    void finished(bool ok, const ExchangeRateCache& cache, const QString& error);

private:
    void startRequest(const QUrl& url, const QUrl& fallbackUrl, int timeoutMs);

    QNetworkAccessManager* m_nam = nullptr;
    bool m_fetching = false;
};

// The rates kept in one file. Every page that uses the file shares them, so that one
// refresh serves all. Goes online only in refresh().
class ExchangeRateStore : public QObject {
    Q_OBJECT

public:
    // Without a path the rates are not kept and not shared.
    static std::shared_ptr<ExchangeRateStore> forFile(const QString& filePath);

    const ExchangeRateCache& rates() const { return m_rates; }
    bool isRefreshing() const { return m_fetcher->isFetching(); }
    void refresh();
    void setEndpoints(const QUrl& primaryUrl, const QUrl& fallbackUrl);

signals:
    void refreshStarted();
    void refreshFinished(bool ok, const QString& error);

private:
    explicit ExchangeRateStore(const QString& filePath);

    QString m_filePath;
    ExchangeRateCache m_rates;
    ExchangeRateFetcher* m_fetcher;
    QUrl m_primaryUrl = NoteCalcRates::defaultPrimaryUrl();
    QUrl m_fallbackUrl = NoteCalcRates::defaultFallbackUrl();
};

} // namespace notecalc
