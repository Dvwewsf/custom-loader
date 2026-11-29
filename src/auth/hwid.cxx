#include "auth/hwid.hxx"

#include <windows.h>
#include <wincrypt.h>

#include <iomanip>
#include <sstream>

namespace loader::auth
{

std::string getVolumeSerial()
{
    DWORD serialNumber = 0;
    if (GetVolumeInformationW(L"C:\\", nullptr, 0, &serialNumber, nullptr, nullptr, nullptr, 0))
    {
        std::stringstream ss;
        ss << std::hex << std::uppercase << serialNumber;
        return ss.str();
    }
    return "DEFAULT_VOL_SERIAL";
}

std::string getMachineGuid()
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS)
    {
        return "DEFAULT_MACHINE_GUID";
    }

    WCHAR buffer[128] = {0};
    DWORD bufferSize = sizeof(buffer);
    DWORD type = REG_SZ;

    const LONG res = RegQueryValueExW(hKey, L"MachineGuid", nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &bufferSize);
    RegCloseKey(hKey);

    if (res == ERROR_SUCCESS)
    {
        const int len = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
        if (len > 0)
        {
            std::string str(len - 1, 0);
            WideCharToMultiByte(CP_UTF8, 0, buffer, -1, str.data(), len, nullptr, nullptr);
            return str;
        }
    }
    return "DEFAULT_MACHINE_GUID";
}

static std::string sha256Hex(const std::string& input)
{
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;

    if (!CryptAcquireContextW(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
        return "";

    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash))
    {
        CryptReleaseContext(hProv, 0);
        return "";
    }

    if (!CryptHashData(hHash, reinterpret_cast<const BYTE*>(input.data()), static_cast<DWORD>(input.size()), 0))
    {
        CryptDestroyHash(hHash);
        CryptReleaseContext(hProv, 0);
        return "";
    }

    BYTE hashBuffer[32] = {0};
    DWORD hashLen = sizeof(hashBuffer);

    if (!CryptGetHashParam(hHash, HP_HASHVAL, hashBuffer, &hashLen, 0))
    {
        CryptDestroyHash(hHash);
        CryptReleaseContext(hProv, 0);
        return "";
    }

    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);

    std::stringstream ss;
    for (DWORD i = 0; i < hashLen; ++i)
    {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(hashBuffer[i]);
    }
    return ss.str();
}

std::string getDeviceHwid()
{
    const std::string raw = getVolumeSerial() + ":" + getMachineGuid();
    std::string hash = sha256Hex(raw);
    if (hash.empty())
        hash = "0000000000000000000000000000000000000000000000000000000000000000";
    return hash;
}

bool isDebuggerDetected()
{
    if (IsDebuggerPresent())
        return true;

    BOOL isRemote = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &isRemote) && isRemote)
        return true;

    return false;
}

} // namespace loader::auth
