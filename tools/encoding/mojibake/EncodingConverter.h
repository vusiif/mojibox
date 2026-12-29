#pragma once
#include <QByteArray>
#include <QString>
#include <QList>
#include <optional>

namespace mojibake {
// Append new encodings at the end only: FilenameRecovery serializes enum values in group keys.
enum class Encoding { Utf8, Latin1, Windows1252, Gbk, Gb18030, Big5, ShiftJis, EucKr,
                      Utf16LE, Utf16BE, Utf32LE, Utf32BE,
                      EucJp, Windows1251, Koi8R, Cp866, Cp437 };
class EncodingConverter {
public:
    static QString name(Encoding encoding);
    static bool isExtended(Encoding encoding);
    static QList<Encoding> supported(bool includeWideUnicode = true);
    // Success means exact round-trip: no replacement, best-fit or dropped bytes.
    static std::optional<QByteArray> encode(const QString& text, Encoding encoding);
    static std::optional<QString> decode(const QByteArray& bytes, Encoding encoding);
};
}
