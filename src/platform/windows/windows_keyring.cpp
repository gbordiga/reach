#include "windows_keyring.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincred.h>

#include <string>

namespace {

bool isValidKeyringId(const QString &connectionId) {
    return !connectionId.isEmpty() && !connectionId.startsWith(QLatin1Char('-'));
}

QString win32ErrorText(DWORD code, const QString &fallback) {
    if (code == 0)
        return fallback;
    LPWSTR buffer = nullptr;
    const DWORD size = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    QString text = fallback;
    if (size > 0 && buffer)
        text = QString::fromWCharArray(buffer, static_cast<int>(size)).trimmed();
    if (buffer)
        LocalFree(buffer);
    return text.isEmpty() ? fallback : text;
}

} // namespace

WindowsKeyring::WindowsKeyring(QObject *parent) : Keyring(parent) {}

QString WindowsKeyring::targetName(const QString &connectionId) {
    return QStringLiteral("uplink/") + connectionId;
}

void WindowsKeyring::store(const QString &connectionId, const QString &label,
                           const QString &secret, ResultCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, tr("Invalid keyring entry ID."));
        return;
    }

    QByteArray payload = secret.toUtf8();
    if (payload.size() > static_cast<qsizetype>(CRED_MAX_CREDENTIAL_BLOB_SIZE)) {
        SecureZeroMemory(payload.data(), static_cast<SIZE_T>(payload.size()));
        if (callback)
            callback(false, tr("Could not store password in keyring."));
        return;
    }

    const std::wstring target = targetName(connectionId).toStdWString();
    const std::wstring user = L"uplink";
    const QString commentText = label.isEmpty() ? tr("Uplink connection") : tr("Uplink: %1").arg(label);
    const std::wstring comment = commentText.toStdWString();

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.Comment = const_cast<LPWSTR>(comment.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(payload.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(payload.data());
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = const_cast<LPWSTR>(user.c_str());

    const BOOL ok = CredWriteW(&cred, 0);
    const DWORD err = ok ? 0 : GetLastError();
    SecureZeroMemory(payload.data(), static_cast<SIZE_T>(payload.size()));

    if (callback) {
        if (ok)
            callback(true, {});
        else
            callback(false, win32ErrorText(err, tr("Could not store password in keyring.")));
    }
}

void WindowsKeyring::lookup(const QString &connectionId, LookupCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, {}, tr("Invalid keyring entry ID."));
        return;
    }

    const std::wstring target = targetName(connectionId).toStdWString();
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) || !cred) {
        const DWORD err = GetLastError();
        if (callback) {
            if (err == ERROR_NOT_FOUND)
                callback(false, {}, tr("No password found in keyring."));
            else
                callback(false, {}, win32ErrorText(err, tr("No password found in keyring.")));
        }
        return;
    }

    QString secretText;
    if (cred->CredentialBlob && cred->CredentialBlobSize > 0) {
        secretText = QString::fromUtf8(reinterpret_cast<const char *>(cred->CredentialBlob),
                                       static_cast<qsizetype>(cred->CredentialBlobSize));
        SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    }
    CredFree(cred);
    if (callback)
        callback(true, secretText, {});
}

void WindowsKeyring::remove(const QString &connectionId, ResultCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, tr("Invalid keyring entry ID."));
        return;
    }

    const std::wstring target = targetName(connectionId).toStdWString();
    const BOOL ok = CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0);
    const DWORD err = ok ? 0 : GetLastError();
    if (callback) {
        if (ok || err == ERROR_NOT_FOUND)
            callback(true, {});
        else
            callback(false, win32ErrorText(err, tr("Could not remove password from keyring.")));
    }
}

void WindowsKeyring::removeSync(const QString &connectionId) {
    remove(connectionId, {});
}
