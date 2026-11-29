#include "auth/unoauth_service.hxx"

#include "auth/hwid.hxx"
#include "auth/license_vault.hxx"
#include "auth/unoauth_crypto.hxx"
#include "core/utf.hxx"

#include <nlohmann/json.hpp>
#include <rpc.h>

#include <chrono>

#pragma comment(lib, "rpcrt4.lib")

namespace loader::auth
{
namespace
{

using json = nlohmann::json;

constexpr wchar_t kAppStatusPath[] = L"/api/v1/app-status/app-ecdf7e0d";
constexpr wchar_t kLicenseChallengePath[] = L"/api/v1/license/challenge";
constexpr wchar_t kLicenseActivatePath[] = L"/api/v1/license/activate";
constexpr wchar_t kHeartbeatPath[] = L"/api/v1/security/heartbeat";
constexpr char kAppId[] = "app-ecdf7e0d";
constexpr char kOwnerId[] = "usr-ee960d68";

std::string generateUUID()
{
    UUID uuid;
    UuidCreate(&uuid);
    RPC_CSTR rpcStr = nullptr;
    UuidToStringA(&uuid, &rpcStr);
    std::string result = reinterpret_cast<char*>(rpcStr);
    RpcStringFreeA(&rpcStr);
    return result;
}

std::pair<DWORD, std::string> secureActivate(HttpClient& http, const std::string& key, const std::string& hwid)
{
    try
    {
        const std::string clientNonce = crypto::randomHex(16);
        const json challengeRequest = {{"appId", kAppId}, {"ownerId", kOwnerId}, {"hwid", hwid}, {"nonce", clientNonce}};
        const auto [challengeStatus, challengeBody] = http.post(kLicenseChallengePath, challengeRequest.dump());
        if (challengeStatus != 200)
            return {challengeStatus, challengeBody};

        const json challenge = json::parse(challengeBody);
        const std::string token = challenge.at("challengeToken").get<std::string>();
        const std::string serverPublicKey = challenge.at("serverPubKey").get<std::string>();
        const std::string answer = crypto::computeChallengeAnswer(token, key, hwid, kAppId);
        const json payload = {{"appId", kAppId}, {"appSlug", kAppId}, {"ownerId", kOwnerId},
                              {"key", key}, {"hwid", hwid}, {"os", "Windows 10/11 x64"}};
        crypto::SecureRequest secureRequest = crypto::createRequestEnvelope(
            serverPublicKey, payload, token, answer, kAppId);
        const auto [status, response] = http.post(kLicenseActivatePath, secureRequest.envelope.dump());
        if (status != 200)
            return {status, response};

        const json encryptedResponse = json::parse(response);
        const json verifiedResponse = crypto::decryptResponse(
            encryptedResponse, serverPublicKey, secureRequest.clientPrivateKey);
        return {status, verifiedResponse.dump()};
    }
    catch (const std::exception& error)
    {
        return {500, json{{"success", false}, {"valid", false}, {"error", error.what()}}.dump()};
    }
}

class ThreadOperation final : public PendingOperation
{
public:
    explicit ThreadOperation(std::thread worker) : worker_(std::move(worker)) {}
    ~ThreadOperation() override { cancel(); }

    void cancel() override
    {
        if (worker_.joinable())
            worker_.detach();
    }

private:
    std::thread worker_;
};

} // namespace

UnoAuthService::UnoAuthService(Scheduler& scheduler)
    : scheduler_(scheduler), hwid_(getDeviceHwid())
{
}

UnoAuthService::~UnoAuthService()
{
    stopHeartbeat();
}

void UnoAuthService::startHeartbeat()
{
    stopHeartbeat();
    sessionId_ = generateUUID();
    heartbeatRunning_ = true;

    heartbeatThread_ = std::thread(
        [this]
        {
            while (heartbeatRunning_)
            {
                // Спим 30 секунд короткими интервалами для быстрой отмены
                for (int i = 0; i < 300 && heartbeatRunning_; ++i)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }

                if (!heartbeatRunning_)
                    break;

                try
                {
                    json body;
                    body["appSlug"] = kAppId;
                    body["hwid"] = hwid_;
                    body["os"] = "Windows x64";
                    body["sessionId"] = sessionId_;

                    http_.post(kHeartbeatPath, body.dump());
                }
                catch (...)
                {
                }
            }
        });
}

void UnoAuthService::stopHeartbeat()
{
    heartbeatRunning_ = false;
    if (heartbeatThread_.joinable())
    {
        heartbeatThread_.join();
    }
}

std::unique_ptr<PendingOperation> UnoAuthService::signIn(SignInRequest request, Completion completion)
{
    std::thread worker(
        [this, request = std::move(request), completion = std::move(completion)]() mutable
        {
            if (isDebuggerDetected())
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::AccountLocked,
                            core::utf::decodeUtf8("Обнаружен отладчик. Запуск заблокирован.")));
                    });
                return;
            }

            const std::string keyUtf8 = core::utf::encodeUtf8(request.licenseKey);
            if (keyUtf8.empty())
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::InvalidLicense,
                            core::utf::decodeUtf8("Введите лицензионный ключ.")));
                    });
                return;
            }

            // Pre-flight Killswitch check
            const auto [status, statusBody] = http_.get(kAppStatusPath);
            if (status == 200 && !statusBody.empty())
            {
                try
                {
                    const auto statusData = json::parse(statusBody);
                    if (statusData.value("killswitch", false) || !statusData.value("allowedToRun", true))
                    {
                        std::string msg = "Софт временно заморожен для защиты от детектов (Killswitch).";
                        const std::string motd = statusData.value("motd", "");
                        if (!motd.empty())
                            msg += " Объявление: " + motd;

                        scheduler_.post(
                            std::chrono::milliseconds(0),
                            [completion = std::move(completion), msg]
                            {
                                completion(AuthResult::failure(
                                    AuthError::AccountLocked, core::utf::decodeUtf8(msg)));
                            });
                        return;
                    }
                }
                catch (...) {}
            }

            const auto [resStatus, resBody] = secureActivate(http_, keyUtf8, hwid_);

            if (resStatus == 0)
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::NetworkUnavailable,
                            core::utf::decodeUtf8("Не удалось подключиться к серверу UnoAuth.")));
                    });
                return;
            }

            try
            {
                const auto resJson = json::parse(resBody);
                const bool isValid = resJson.value("valid", false);

                if (isValid)
                {
                    LicenseVault::save(keyUtf8);
                    startHeartbeat();

                    const json userData = resJson.contains("user_data") && resJson["user_data"].is_object()
                        ? resJson["user_data"] : json::object();
                    const int daysLeft = resJson.value("daysLeft", userData.value("daysLeft", 30));
                    const std::string plan = resJson.value("plan", userData.value("plan", "Developer Pro"));

                    LicenseDuration duration = LicenseDuration::Lifetime;
                    if (daysLeft <= 1)
                        duration = LicenseDuration::OneDay;
                    else if (daysLeft <= 7)
                        duration = LicenseDuration::OneWeek;

                    std::string msg = "Активировано! Тариф: " + plan + ", дней: " + std::to_string(daysLeft);

                    scheduler_.post(
                        std::chrono::milliseconds(0),
                        [completion = std::move(completion), duration, msg]
                        {
                            completion(AuthResult::activated(
                                duration, core::utf::decodeUtf8(msg)));
                        });
                }
                else
                {
                    const std::string fallbackError = resStatus == 200
                        ? "Лицензионный ключ недействителен"
                        : "Ошибка UnoAuth (HTTP " + std::to_string(resStatus) + ")";
                    std::string errorMsg = resJson.value("error", fallbackError);
                    const std::string errorCode = resJson.value("code", "");
                    if (!errorCode.empty())
                        errorMsg += " [" + errorCode + "]";
                    scheduler_.post(
                        std::chrono::milliseconds(0),
                        [completion = std::move(completion), errorMsg]
                        {
                            completion(AuthResult::failure(
                                AuthError::InvalidLicense, core::utf::decodeUtf8(errorMsg)));
                        });
                }
            }
            catch (const std::exception& e)
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion), err = std::string(e.what())]
                    {
                        completion(AuthResult::failure(
                            AuthError::InvalidLicense,
                            core::utf::decodeUtf8("Ошибка ответа сервера: " + err)));
                    });
            }
        });

    return std::make_unique<ThreadOperation>(std::move(worker));
}

std::unique_ptr<PendingOperation> UnoAuthService::registerAccount(RegisterRequest /*request*/,
                                                                  Completion completion)
{
    // Регистрация отключена — вход только по ключу через UnoAuth.
    scheduler_.post(
        std::chrono::milliseconds(0),
        [completion = std::move(completion)]
        {
            completion(AuthResult::failure(
                AuthError::InvalidLicense,
                core::utf::decodeUtf8("Регистрация отключена. Войдите по лицензионному ключу.")));
        });

    return std::make_unique<ThreadOperation>(std::thread([] {}));
}

std::unique_ptr<PendingOperation> UnoAuthService::activateProduct(ActivationRequest request,
                                                                 Completion completion)
{
    std::thread worker(
        [this, request = std::move(request), completion = std::move(completion)]() mutable
        {
            if (isDebuggerDetected())
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::AccountLocked,
                            core::utf::decodeUtf8("Обнаружен отладчик. Активация прервана.")));
                    });
                return;
            }

            std::string keyUtf8 = core::utf::encodeUtf8(request.licenseKey);

            if (keyUtf8.empty())
            {
                if (const auto saved = LicenseVault::load())
                {
                    keyUtf8 = *saved;
                }
            }

            if (keyUtf8.empty())
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::InvalidLicense,
                            core::utf::decodeUtf8("Введите лицензионный ключ.")));
                    });
                return;
            }

            // Pre-flight Killswitch check
            const auto [status, statusBody] = http_.get(kAppStatusPath);
            if (status == 200 && !statusBody.empty())
            {
                try
                {
                    const auto statusData = json::parse(statusBody);
                    if (statusData.value("killswitch", false) || !statusData.value("allowedToRun", true))
                    {
                        scheduler_.post(
                            std::chrono::milliseconds(0),
                            [completion = std::move(completion)]
                            {
                                completion(AuthResult::failure(
                                    AuthError::AccountLocked,
                                    core::utf::decodeUtf8("Софт на обновлении для защиты от детектов (Killswitch).")));
                            });
                        return;
                    }
                }
                catch (...)
                {
                }
            }

            const auto [resStatus, resBody] = secureActivate(http_, keyUtf8, hwid_);

            if (resStatus == 0)
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion)]
                    {
                        completion(AuthResult::failure(
                            AuthError::NetworkUnavailable,
                            core::utf::decodeUtf8("Не удалось подключиться к серверу UnoAuth.")));
                    });
                return;
            }

            try
            {
                const auto resJson = json::parse(resBody);
                const bool isValid = resJson.value("valid", false);

                if (isValid)
                {
                    // Сохраняем в защищенное хранилище DPAPI
                    LicenseVault::save(keyUtf8);

                    // Запускаем фоновый Heartbeat
                    startHeartbeat();

                    const json userData = resJson.contains("user_data") && resJson["user_data"].is_object()
                        ? resJson["user_data"] : json::object();
                    const int daysLeft = resJson.value("daysLeft", userData.value("daysLeft", 30));
                    const std::string plan = resJson.value("plan", userData.value("plan", "Developer Pro"));

                    LicenseDuration duration = LicenseDuration::Lifetime;
                    if (daysLeft <= 1)
                        duration = LicenseDuration::OneDay;
                    else if (daysLeft <= 7)
                        duration = LicenseDuration::OneWeek;

                    std::string msg = "Активировано! Тариф: " + plan + ", дней: " + std::to_string(daysLeft);

                    scheduler_.post(
                        std::chrono::milliseconds(0),
                        [completion = std::move(completion), duration, msg]
                        {
                            completion(AuthResult::activated(
                                duration, core::utf::decodeUtf8(msg)));
                        });
                }
                else
                {
                    const std::string fallbackError = resStatus == 200
                        ? "Лицензионный ключ недействителен"
                        : "Ошибка UnoAuth (HTTP " + std::to_string(resStatus) + ")";
                    std::string errorMsg = resJson.value("error", fallbackError);
                    const std::string errorCode = resJson.value("code", "");
                    if (!errorCode.empty())
                        errorMsg += " [" + errorCode + "]";
                    scheduler_.post(
                        std::chrono::milliseconds(0),
                        [completion = std::move(completion), errorMsg]
                        {
                            completion(AuthResult::failure(
                                AuthError::InvalidLicense, core::utf::decodeUtf8(errorMsg)));
                        });
                }
            }
            catch (const std::exception& e)
            {
                scheduler_.post(
                    std::chrono::milliseconds(0),
                    [completion = std::move(completion), err = std::string(e.what())]
                    {
                        completion(AuthResult::failure(
                            AuthError::InvalidLicense,
                            core::utf::decodeUtf8("Ошибка ответа сервера: " + err)));
                    });
            }
        });

    return std::make_unique<ThreadOperation>(std::move(worker));
}

} // namespace loader::auth
