#include "ui/theme/theme.hxx"

namespace loader::ui::theme
{
namespace
{

using core::Color;
using text::FontFamily;
using text::TextStyle;

Color white(float alpha)
{
    return Color::fromHex(0xFFFFFF, alpha);
}

}

Theme makeDarkGlassTheme()
{
    Theme theme;

    theme.colors = {
        .panelBorder = Color::fromHex(0x444444, 0.35F),
        .shadow = Color::fromHex(0x000000, 0.75F),
        .glassTint = Color::fromHex(0x111111, 0.60F),
        .glassTintHover = Color::fromHex(0x1A1A1A, 0.65F),
        .glassTintPressed = Color::fromHex(0x0A0A0A, 0.55F),
        .fieldTint = Color::fromHex(0x111111, 0.75F),
        .fieldTintHover = Color::fromHex(0x161616, 0.80F),
        .glassRim = Color::fromHex(0x777777, 0.45F),
        .glassRimFocus = Color::fromHex(0xAAAAAA, 0.85F),
        .primaryTint = Color::fromHex(0x333333, 0.28F),
        .primaryTintHover = Color::fromHex(0x333333, 0.42F),
        .primaryTintPressed = Color::fromHex(0x333333, 0.20F),
        .textPrimary = Color::fromHex(0xE5E5E5),
        .textSecondary = Color::fromHex(0xB3B3B3),
        .textTertiary = Color::fromHex(0x808080),
        .textDisabled = Color::fromHex(0x555555),
        .danger = Color::fromHex(0xFF6369),
        .success = Color::fromHex(0x4CC38A),
        .heroTint = Color::fromHex(0xFFFFFF),
    };

    theme.type = {
        .headerTitle = TextStyle{FontFamily::Inter, 14.0F, 600.0F, 44.0F, 0.0F},
        .brand = TextStyle{FontFamily::Inter, 15.0F, 700.0F, 22.0F, -0.1F},
        .display = TextStyle{FontFamily::Inter, 34.0F, 700.0F, 42.0F, -0.7F},
        .heading = TextStyle{FontFamily::Inter, 15.0F, 600.0F, 22.0F, 0.0F},
        .cardTitle = TextStyle{FontFamily::Inter, 19.0F, 700.0F, 24.0F, -0.3F},
        .tag = TextStyle{FontFamily::Inter, 10.5F, 600.0F, 14.0F, 0.6F},
        .title = TextStyle{FontFamily::Inter, 20.0F, 600.0F, 28.0F, -0.2F},
        .body = TextStyle{FontFamily::Inter, 14.0F, 400.0F, 20.0F, 0.0F},
        .label = TextStyle{FontFamily::Inter, 13.0F, 500.0F, 20.0F, 0.0F},
        .button = TextStyle{FontFamily::Inter, 14.0F, 500.0F, 20.0F, 0.0F},
        .caption = TextStyle{FontFamily::Inter, 12.0F, 400.0F, 16.0F, 0.0F},
        .icon = TextStyle{FontFamily::Icons, 16.0F, 400.0F, 24.0F, 0.0F},
        .iconSmall = TextStyle{FontFamily::Icons, 14.0F, 400.0F, 20.0F, 0.0F},
    };

    return theme;
}

}
