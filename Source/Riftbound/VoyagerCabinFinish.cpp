#include "VoyagerAirframe.h"
#include "Engine/Texture2D.h"

namespace VoyagerDeck::Geometry
{
namespace CabinSurfaces
{
struct FPalette
{
    FLinearColor Ceramic, Dash, Trim, Accent, Hide, Thread, Hardware;
};

// Linear reflectances. Preserve value contrast at the rim of an unlit
// instrument even when a pilot takes off into bright sky.
const FPalette Palette[]={
    // Kestrel, pearl and deep sea green with a warm saddle.
    {{.69f,.71f,.67f},{.048f,.065f,.078f},{.32f,.39f,.42f},{.026f,.225f,.239f},
     {.154f,.072f,.042f},{.58f,.43f,.27f},{.57f,.36f,.165f}},
    // Odyssey, eggshell, clay, warm grey and aged brass.
    {{.74f,.66f,.52f},{.077f,.067f,.058f},{.395f,.36f,.31f},{.52f,.167f,.049f},
     {.218f,.083f,.044f},{.76f,.52f,.305f},{.63f,.345f,.121f}},
    // Swift, cool blue anodised trim and pale thread on navy.
    {{.635f,.708f,.765f},{.045f,.061f,.091f},{.325f,.414f,.526f},{.081f,.174f,.55f},
     {.041f,.085f,.146f},{.35f,.61f,.73f},{.48f,.57f,.66f}},
    // Peregrine, anti-glare charcoal, gunmetal and ochre stitching.
    {{.441f,.495f,.578f},{.034f,.043f,.059f},{.189f,.233f,.278f},{.028f,.108f,.409f},
     {.051f,.058f,.071f},{.604f,.237f,.046f},{.479f,.27f,.121f}}
};
static_assert(UE_ARRAY_COUNT(Palette)==AVoyagerShip::ModelCount);

struct FTile
{
    const TCHAR* Name;
    float WidthCm;
    UTexture2D* Surface=nullptr;
    UTexture2D* Normal=nullptr;

    bool Load()
    {
        auto Map=[this](const TCHAR* Suffix)
        {
            const FString Asset=FString::Printf(TEXT("T_Cabin%s%s"),Name,Suffix);
            return LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/Ships/Cabin/%s.%s"),*Asset,*Asset));
        };
        Surface=Map(TEXT("Surface"));
        Normal=Map(TEXT("NormalMap"));
        return Surface&&Normal;
    }
};
}

// Called once, after the hull and landing gear have consumed their original
// slots. Preserve glazing, emitters, the live display and the bunk fabric.
void DressCabin(AVoyagerShip* Owner,UMaterialInstanceDynamic** Mats)
{
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Ships/Cabin/M_CabinFinish.M_CabinFinish"));
    CabinSurfaces::FTile Ceramic{TEXT("Ceramic"),73.f},Rubber{TEXT("Graphite"),43.f},
        Metal{TEXT("Metal"),60.f},Leather{TEXT("Leather"),76.f};
    if(!Base||!Ceramic.Load()||!Rubber.Load()||!Metal.Load()||!Leather.Load())
    {
        UE_LOG(LogTemp,Warning,TEXT("Voyager cabin finish incomplete for model %d, keeping stock materials."),Owner->Model);
        return;
    }
    const auto& Colors=CabinSurfaces::Palette[Owner->Model<AVoyagerShip::ModelCount?Owner->Model:0];
    auto Dress=[&](EFinish Slot,const CabinSurfaces::FTile& Tile,FLinearColor Tint,float Metallic)
    {
        auto* Mat=UMaterialInstanceDynamic::Create(Base,Owner);
        Mat->SetTextureParameterValue(TEXT("Surface"),Tile.Surface);
        Mat->SetTextureParameterValue(TEXT("NormalMap"),Tile.Normal);
        Mat->SetVectorParameterValue(TEXT("Tint"),Tint);
        Mat->SetVectorParameterValue(TEXT("Thread"),Colors.Thread);
        Mat->SetScalarParameterValue(TEXT("Metallic"),Metallic);
        // FBuilder emits 175 cm per repeat on the local interior projection.
        Mat->SetScalarParameterValue(TEXT("Repeat"),175.f/Tile.WidthCm);
        Mats[Slot]=Mat;
    };
    Dress(Ivory,Ceramic,Colors.Ceramic,.03f);
    Dress(Charcoal,Rubber,Colors.Dash,.02f);
    Dress(Alloy,Metal,Colors.Trim,.79f);
    Dress(Teal,Ceramic,Colors.Accent,.17f);
    Dress(Seat,Leather,Colors.Hide,.01f);
    Dress(Brass,Metal,Colors.Hardware,.84f);
}
}
