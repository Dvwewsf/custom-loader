#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace loader::auth::crypto
{

struct SecureRequest
{
    nlohmann::json envelope;
    std::vector<std::uint8_t> clientPrivateKey;
};

std::string randomHex(std::size_t byteCount);
std::string computeChallengeAnswer(std::string_view token,
                                   std::string_view key,
                                   std::string_view hwid,
                                   std::string_view appId);
SecureRequest createRequestEnvelope(std::string_view serverPublicKeyPem,
                                    const nlohmann::json& payload,
                                    std::string_view challengeToken,
                                    std::string_view challengeAnswer,
                                    std::string_view appId);
nlohmann::json decryptResponse(const nlohmann::json& envelope,
                               std::string_view serverPublicKeyPem,
                               const std::vector<std::uint8_t>& clientPrivateKey);

} // namespace loader::auth::crypto
