#include "auth/license_vault.hxx"

#include <windows.h>
#include <wincrypt.h>
#include <shlobj.h>

#include <filesystem>
#include <fstream>
#include <vector>

namespace loader::auth
{
namespace
{

constexpr char kEntropy[] = "UnoBeta/License/v1";

std::filesystem::path getLicenseFilePath()
{
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &raw)))
    {
        std::filesystem::path path(raw);
        CoTaskMemFree(raw);
        return path / "UnoBeta" / "license.dat";
    }
    return {};
}

DATA_BLOB entropyBlob()
{
    return {static_cast<DWORD>(sizeof(kEntropy) - 1), reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
}

} // namespace

void LicenseVault::wipe(void* ptr, std::size_t size)
{
    if (ptr && size > 0)
    {
        SecureZeroMemory(ptr, size);
    }
}

bool LicenseVault::save(std::string_view licenseKey)
{
    const std::filesystem::path filePath = getLicenseFilePath();
    if (filePath.empty())
        return false;

    std::error_code ec;
    std::filesystem::create_directories(filePath.parent_path(), ec);

    DATA_BLOB input{static_cast<DWORD>(licenseKey.size()),
                    reinterpret_cast<BYTE*>(const_cast<char*>(licenseKey.data()))};
    DATA_BLOB entropy = entropyBlob();
    DATA_BLOB output{};

    if (!CryptProtectData(&input, L"UnoBeta License", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return false;

    std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        LocalFree(output.pbData);
        return false;
    }

    file.write(reinterpret_cast<const char*>(output.pbData), output.cbData);
    LocalFree(output.pbData);
    return true;
}

std::optional<std::string> LicenseVault::load()
{
    const std::filesystem::path filePath = getLicenseFilePath();
    if (filePath.empty() || !std::filesystem::exists(filePath))
        return std::nullopt;

    std::ifstream file(filePath, std::ios::binary | std::ios::ate);
    if (!file)
        return std::nullopt;

    const std::streamsize size = file.tellg();
    if (size <= 0)
        return std::nullopt;

    file.seekg(0, std::ios::beg);
    std::vector<BYTE> encrypted(static_cast<std::size_t>(size));
    if (!file.read(reinterpret_cast<char*>(encrypted.data()), size))
        return std::nullopt;

    DATA_BLOB input{static_cast<DWORD>(encrypted.size()), encrypted.data()};
    DATA_BLOB entropy = entropyBlob();
    DATA_BLOB output{};

    if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return std::nullopt;

    std::string result(reinterpret_cast<char*>(output.pbData), output.cbData);
    wipe(output.pbData, output.cbData);
    LocalFree(output.pbData);

    return result;
}

void LicenseVault::remove()
{
    const std::filesystem::path filePath = getLicenseFilePath();
    if (!filePath.empty())
    {
        std::error_code ec;
        std::filesystem::remove(filePath, ec);
    }
}

} // namespace loader::auth
