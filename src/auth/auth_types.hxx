#pragma once

#include "core/secret_string.hxx"

#include <optional>
#include <string>

namespace loader::auth
{

enum class AuthError
{
    InvalidCredentials,
    AccountLocked,
    NetworkUnavailable,
    InvalidLicense,
    UsernameTaken,
};

struct SignInRequest
{
    std::u32string licenseKey;
};

struct RegisterRequest
{
    std::u32string licenseKey;
};

struct ActivationRequest
{
    std::u32string product;
    std::u32string licenseKey;
};

enum class LicenseDuration
{
    OneDay,
    OneWeek,
    Lifetime,
};

struct AuthResult
{
    std::optional<AuthError> error;
    std::optional<LicenseDuration> duration;
    std::optional<std::u32string> customMessage;

    bool success() const { return !error.has_value(); }
    static AuthResult ok() { return {}; }
    static AuthResult failure(AuthError reason, std::optional<std::u32string> msg = std::nullopt)
    {
        return {reason, std::nullopt, std::move(msg)};
    }
    static AuthResult activated(LicenseDuration length, std::optional<std::u32string> msg = std::nullopt)
    {
        return {std::nullopt, length, std::move(msg)};
    }
};


}
