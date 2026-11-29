#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace loader::auth
{

class LicenseVault
{
public:
    static bool save(std::string_view licenseKey);
    static std::optional<std::string> load();
    static void remove();
    static void wipe(void* ptr, std::size_t size);
};

} // namespace loader::auth
