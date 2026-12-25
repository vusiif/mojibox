#pragma once
#include <QByteArray>
// Encrypts data for the current Windows account (DPAPI). Elsewhere both return an
// empty array: nothing falls back to plain text.
namespace protection {
bool available();
QByteArray protect(const QByteArray& data, const QString& description);
QByteArray unprotect(const QByteArray& encrypted);
}
