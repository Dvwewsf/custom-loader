#pragma once

#include "auth/auth_service.hxx"
#include "auth/http_client.hxx"
#include "auth/scheduler.hxx"

#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace loader::auth
{

class UnoAuthService final : public AuthService
{
public:
    explicit UnoAuthService(Scheduler& scheduler);
    ~UnoAuthService() override;

    UnoAuthService(const UnoAuthService&) = delete;
    UnoAuthService& operator=(const UnoAuthService&) = delete;

    std::unique_ptr<PendingOperation> signIn(SignInRequest request, Completion completion) override;
    std::unique_ptr<PendingOperation> registerAccount(RegisterRequest request,
                                                      Completion completion) override;
    std::unique_ptr<PendingOperation> activateProduct(ActivationRequest request,
                                                      Completion completion) override;

    void startHeartbeat();
    void stopHeartbeat();

private:
    Scheduler& scheduler_;
    HttpClient http_;
    std::string hwid_;

    std::thread heartbeatThread_;
    std::atomic<bool> heartbeatRunning_{false};
    std::string sessionId_;
};

} // namespace loader::auth
