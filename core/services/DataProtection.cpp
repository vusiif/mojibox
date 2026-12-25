#include "DataProtection.h"
#include <QString>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dpapi.h>
#endif
namespace protection {
#ifdef Q_OS_WIN
namespace {
DATA_BLOB blob(const QByteArray& data) {
    return {.cbData = static_cast<DWORD>(data.size()), .pbData = reinterpret_cast<BYTE*>(const_cast<char*>(data.constData()))};
}
QByteArray take(const DATA_BLOB& output) {
    QByteArray data(reinterpret_cast<const char*>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return data;
}
}
bool available() { return true; }
QByteArray protect(const QByteArray& data, const QString& description) {
    if (data.isEmpty()) return {};
    auto input = blob(data);
    DATA_BLOB output{};
    if (!CryptProtectData(&input, reinterpret_cast<const wchar_t*>(description.utf16()), nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return {};
    return take(output);
}
QByteArray unprotect(const QByteArray& encrypted) {
    if (encrypted.isEmpty()) return {};
    auto input = blob(encrypted);
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return {};
    return take(output);
}
#else
bool available() { return false; }
QByteArray protect(const QByteArray&, const QString&) { return {}; }
QByteArray unprotect(const QByteArray&) { return {}; }
#endif
}
