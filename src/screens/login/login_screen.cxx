#include "screens/login/login_screen.hxx"

#include "auth/license_vault.hxx"
#include "auth/validation.hxx"
#include "core/utf.hxx"
#include "screens/messages.hxx"
#include "ui/icons.hxx"
#include "ui/widgets/label.hxx"
#include "ui/widgets/stack.hxx"

namespace loader::screens
{
namespace
{

using ui::layout::Align;
using ui::layout::Axis;

constexpr float kTopSpace = 1.0F;
constexpr float kBottomSpace = 1.5F;

}

LoginScreen::LoginScreen(ui::UiContext& context,
                         const Services& services,
                         std::optional<LoginPrefill> prefill)
    : services_(services)
{
    (void)prefill;
    buildLayout(context);
}

LoginScreen::~LoginScreen()
{
    retainedKey_.wipe();
}

void LoginScreen::buildLayout(ui::UiContext& context)
{
    const ui::theme::Theme& theme = context.theme();

    auto root = std::make_unique<ui::Stack>(context, Axis::Column);

    root->add<ui::Widget>().style().flexGrow = kTopSpace;

    auto& titleBlock = root->add<ui::Stack>(Axis::Column, 4.0F);
    titleBlock.add<ui::Label>(
        ui::Str::LoginTitle, theme.type.title, ui::TextTone::Primary, ui::HorizontalAlign::Center);
    titleBlock.add<ui::Label>(
        ui::Str::LoginSubtitle, theme.type.body, ui::TextTone::Secondary, ui::HorizontalAlign::Center);

    auto& form = root->add<ui::Stack>(Axis::Column, theme.space.m, core::Insets{16.0F, 28.0F, 16.0F, 0.0F});
    key_ = &form.add<ui::TextField>(ui::TextField::Kind::Plain, ui::icons::kKey, std::u32string());
    key_->bindPlaceholder(ui::Str::KeyPrompt);
    key_->setTransform(&keyTransform_);

    message_ = &form.add<ui::InlineMessage>();
    signIn_ = &form.add<ui::Button>(ui::Str::SignIn, ui::Button::Variant::Primary);

    root->add<ui::Widget>().style().flexGrow = kBottomSpace;

    key_->setOnChanged([this] { clearFeedback(); });
    key_->setOnSubmit([this] { submit(); });
    signIn_->setOnClick([this] { submit(); });

    content_ = std::move(root);
}

ui::Widget* LoginScreen::initialFocus()
{
    return key_;
}

void LoginScreen::restoreSavedKey()
{
    if (const std::optional<std::string> saved = auth::LicenseVault::load())
    {
        key_->setText(core::utf::decodeUtf8(*saved));
    }
}

void LoginScreen::onEnter()
{
    restoreSavedKey();
}

void LoginScreen::clearFeedback()
{
    key_->setError(false);
    message_->clear();
}

void LoginScreen::showFieldIssue(ui::TextField& field, ui::Str message)
{
    field.setError(true);
    message_->show(message, ui::TextTone::Danger);
}

void LoginScreen::setBusy(bool busy)
{
    busy_ = busy;
    key_->setReadOnly(busy);
    signIn_->setEnabled(!busy);
    signIn_->setLoading(busy);
}

void LoginScreen::cancelBusy()
{
    if (operation_)
        operation_->cancel();
    operation_.reset();
    retainedKey_.wipe();
    setBusy(false);
}

bool LoginScreen::onUnhandledKey(const core::input::KeyEvent& event)
{
    if (event.key == core::input::Key::Escape && busy_)
    {
        cancelBusy();
        return true;
    }
    return false;
}

void LoginScreen::submit()
{
    if (busy_)
        return;

    clearFeedback();

    const std::u32string normalized = normalizeLicenseKey(key_->text());
    const auth::FieldIssue keyIssue = auth::validateLicenseKey(normalized);
    if (keyIssue != auth::FieldIssue::None)
    {
        showFieldIssue(*key_, describeLicenseIssue(keyIssue));
        return;
    }

    setBusy(true);
    retainedKey_.assign(normalized);

    // Отправляем на сервер сырой ключ с тире (как ожидает UnoAuth API),
    // а не нормализованный без тире.
    auth::SignInRequest request;
    request.licenseKey = key_->text();

    operation_ = services_.auth.signIn(
        std::move(request), [this](const auth::AuthResult& result) { completeSignIn(result); });
}

void LoginScreen::completeSignIn(const auth::AuthResult& result)
{
    operation_.reset();

    if (result.success())
    {
        retainedKey_.wipe();
        key_->clear();
        services_.navigator.showMain(U"user");
        return;
    }

    retainedKey_.wipe();
    setBusy(false);
    key_->setError(true);

    if (result.customMessage.has_value())
        message_->show(*result.customMessage, ui::TextTone::Danger);
    else if (result.error.has_value())
        message_->show(describeAuthError(*result.error), ui::TextTone::Danger);
}

}
