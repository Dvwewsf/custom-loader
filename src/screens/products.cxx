#include "screens/products.hxx"

#include <array>

namespace loader::screens
{
namespace
{

constexpr std::array<ProductInfo, 10> kProducts = {{
    {U"Rob Run", render::ArtImage::Pubg, ui::Str::DescPubg, InjectionType::External, false},
    {U"Counter-Strike 2",
     render::ArtImage::CounterStrike2,
     ui::Str::DescCounterStrike2,
     InjectionType::Internal,
     true},
    {U"Escape from Tarkov",
     render::ArtImage::EscapeFromTarkov,
     ui::Str::DescEscapeFromTarkov,
     InjectionType::External,
     true},
    {U"Apex Legends", render::ArtImage::ApexLegends, ui::Str::DescApexLegends, InjectionType::Internal, true},
    {U"DayZ", render::ArtImage::DayZ, ui::Str::DescDayZ, InjectionType::External, true},
    {U"Rust", render::ArtImage::Rust, ui::Str::DescRust, InjectionType::External, true},
    {U"PUBG: Battlegrounds", render::ArtImage::Fortnite, ui::Str::DescFortnite, InjectionType::External, true},
    {U"Rainbow Six Siege",
     render::ArtImage::RainbowSixSiege,
     ui::Str::DescRainbowSix,
     InjectionType::Internal,
     true},
    {U"Call of Duty", render::ArtImage::CallOfDuty, ui::Str::DescCallOfDuty, InjectionType::External, true},
    {U"Grand Theft Auto V", render::ArtImage::GrandTheftAutoV, ui::Str::DescGtaV, InjectionType::Internal, true},
}};

}

std::span<const ProductInfo> products()
{
    return kProducts;
}

}
