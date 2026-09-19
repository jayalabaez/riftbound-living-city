#include "VoyagerCityfall.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerWorld.h"
#include "EngineUtils.h"
#include "RiftVisual.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Engine/World.h"

// Cityfall CF3 (D-051): the weather a survivor sees. The pure core decides the weather, how far
// anyone can see in it, what it does to a shield and where lightning lands; this file only shows
// it, on each machine, from the replicated weather byte and one unreliable strike cue.
//
// Voyager's worlds are spheres, so there is no "height" for height fog to fall off along. The
// mist is an exponential fog with the smallest falloff the engine takes, carried with the local
// camera: over a street's length it is uniform, and its density is set so that what stands at the
// weather's visibility distance keeps about a twentieth of its contrast.
namespace
{
    // The sun is a fixed directional light in Voyager (VoyagerWorld.cpp); mist is lit by what day there is.
    const FVector SunTravel = FRotator(-32.f, -47.f, 0.f).Vector();
    float Daylight(const FVector& Up) { return FMath::Clamp(float(FVector::DotProduct(Up, -SunTravel)) * 2.2f + .35f, .06f, 1.f); }
    struct FWeatherLook { FLinearColor Mist; float Rain; FLinearColor Streak; float Dim; };   // Dim: the share of daylight the weather takes
    FWeatherLook LookOf(uint8 Weather)
    {
        switch (lc::SiegeWeather(Weather))
        {
        case lc::SiegeWeather::Rain: return {FLinearColor(.30f, .34f, .39f), .7f, FLinearColor(.075f, .088f, .105f), .45f};
        case lc::SiegeWeather::Fog: return {FLinearColor(.56f, .59f, .61f), 0.f, FLinearColor(.10f, .115f, .135f), .3f};
        case lc::SiegeWeather::Storm: return {FLinearColor(.10f, .115f, .145f), 1.f, FLinearColor(.07f, .082f, .10f), .9f};
        case lc::SiegeWeather::AcidRain: return {FLinearColor(.27f, .36f, .10f), .8f, FLinearColor(.045f, .095f, .016f), .6f};
        default: return {FLinearColor(.45f, .5f, .56f), 0.f, FLinearColor(.10f, .115f, .135f), 0.f};
        }
    }
}

float AVoyagerCityfall::MistTarget(uint8 WeatherKind)
{
    if (WeatherKind == 0 || WeatherKind >= lc::SiegeWeatherCount) return 0.f;
    // Transmittance e^-3 at the visibility distance; the engine takes density in thousandths per centimetre.
    return 3000.f / FMath::Max(500.f, float(VoyagerSiege::Settings().Weather.visibilityCm[WeatherKind]));
}
void AVoyagerCityfall::BuildWeather()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    Mist = NewObject<UExponentialHeightFogComponent>(this);
    Mist->SetupAttachment(GetRootComponent()); Mist->SetMobility(EComponentMobility::Movable);
    Mist->SetFogDensity(0.f); Mist->SetFogHeightFalloff(.001f); Mist->SetFogMaxOpacity(1.f); Mist->SetStartDistance(0.f);
    Mist->SetDirectionalInscatteringColor(FLinearColor::Black); Mist->SetVolumetricFog(false); Mist->SetVisibility(false);
    Mist->RegisterComponent();

    RainStreaks = NewObject<UInstancedStaticMeshComponent>(this);
    RainStreaks->SetupAttachment(GetRootComponent()); RainStreaks->SetMobility(EComponentMobility::Movable);
    RainStreaks->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
    // A streak is lit a little from within: opaque grey rain under a dimmed sky reads as black, and thin fast streaks
    // vanish under temporal anti-aliasing, so they are a few centimetres wide and longer than a frame of fall.
    RainMaterial = RiftVisual::Material(this, LookOf(1).Streak, true);
    RainStreaks->SetMaterial(0, RainMaterial); RainStreaks->SetCollisionEnabled(ECollisionEnabled::NoCollision); RainStreaks->SetCastShadow(false); RainStreaks->SetCanEverAffectNavigation(false);
    RainStreaks->RegisterComponent();
    const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
    FRandomStream Random(7331);
    Rain.SetNum(S.RainStreaks);
    for (FRainDrop& Drop : Rain)
    {
        RainStreaks->AddInstance(Hidden, false);
        Drop.X = Random.FRandRange(-1.f, 1.f) * S.RainRadiusCm; Drop.Y = Random.FRandRange(-1.f, 1.f) * S.RainRadiusCm; Drop.Height = Random.FRandRange(0.f, S.RainHeightCm); Drop.Speed = Random.FRandRange(1700.f, 2500.f);
    }

    Flash = NewObject<UPointLightComponent>(this);
    Flash->SetupAttachment(GetRootComponent()); Flash->SetMobility(EComponentMobility::Movable);
    Flash->SetIntensityUnits(ELightUnits::Candelas); Flash->SetIntensity(0.f); Flash->SetAttenuationRadius(90000.f); Flash->SetLightColor(FLinearColor(.78f, .86f, 1.f));
    Flash->SetCastShadows(false); Flash->SetVisibility(false); Flash->RegisterComponent();

    Bolt = NewObject<UInstancedStaticMeshComponent>(this);
    Bolt->SetupAttachment(GetRootComponent()); Bolt->SetMobility(EComponentMobility::Movable);
    Bolt->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    Bolt->SetMaterial(0, RiftVisual::Material(this, FLinearColor(.8f, .88f, 1.f), true)); Bolt->SetCollisionEnabled(ECollisionEnabled::NoCollision); Bolt->SetCastShadow(false);
    Bolt->RegisterComponent();
    for (int32 I = 0; I < BoltSegments; ++I) Bolt->AddInstance(Hidden, false);
}
void AVoyagerCityfall::TickWeather(float DeltaSeconds)
{
    if (!Mist || !RainStreaks) return;
    const double Started = FPlatformTime::Seconds();
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const APlayerController* PC = GetWorld()->GetFirstPlayerController();
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!PC || !PC->PlayerCameraManager || !Pawn) return;
    const FVector Eye = PC->PlayerCameraManager->GetCameraLocation(), Up = Pawn->GetActorUpVector();
    const auto* State = GetWorld()->GetGameState<AVoyagerState>();
    const bool bRoof = State && AVoyagerSettlement::FindBuildingAt(State->SystemSeed, State->PlanetIndex, 0, Eye) != INDEX_NONE;
    const FWeatherLook Look = LookOf(Weather);

    // Mist: toward the weather's density, thinner under a roof, lit by the day.
    const float Target = MistTarget(Weather) * (bRoof ? .3f : 1.f);
    MistNow = FMath::FInterpTo(MistNow, Target, DeltaSeconds, 1.f / FMath::Max(.2f, S.MistSeconds));
    if (FMath::Abs(MistNow - Target) < .002f) MistNow = Target;
    DimNow = FMath::FInterpTo(DimNow, Look.Dim * (bRoof ? .5f : 1.f), DeltaSeconds, 1.f / FMath::Max(.2f, S.MistSeconds));
    if (FMath::Abs(DimNow - DimApplied) > .004f || (DimNow < .004f && DimApplied != 0.f))
    {
        DimApplied = DimNow < .004f ? 0.f : DimNow;
        if (!SkyOwner.IsValid()) for (TActorIterator<AVoyagerWorld> It(GetWorld()); It; ++It) { SkyOwner = *It; break; }
        if (SkyOwner.IsValid()) SkyOwner->SetSkyDimming(DimApplied);
    }
    MistColour = FMath::CInterpTo(MistColour, Look.Mist * Daylight(Up) * (1.f - .55f * DimNow), DeltaSeconds, 1.f / FMath::Max(.2f, S.MistSeconds));
    const bool bMist = MistNow > .004f;
    if (Mist->IsVisible() != bMist) Mist->SetVisibility(bMist);
    if (bMist) { Mist->SetWorldLocation(Eye); Mist->SetFogDensity(MistNow); Mist->SetFogInscatteringColor(MistColour); }

    // Rain: a pool of streaks falling through a fixed column around the eye; none under a roof.
    const float RainTarget = bRoof ? 0.f : Look.Rain;
    RainNow = FMath::FInterpTo(RainNow, RainTarget, DeltaSeconds, bRoof ? 8.f : .8f);
    if (RainMaterial && StreakWeather != Weather && Look.Rain > 0) { StreakWeather = Weather; RainMaterial->SetVectorParameterValue(TEXT("Tint"), Look.Streak); RainMaterial->SetVectorParameterValue(TEXT("Color"), Look.Streak); }
    const int32 Active = FMath::Clamp(FMath::RoundToInt(RainNow * Rain.Num()), 0, Rain.Num());
    if (Active > 0 || RainShownNow > 0)
    {
        const FVector Forward = FVector::VectorPlaneProject(FrameForward, Up).GetSafeNormal(UE_SMALL_NUMBER, FVector::VectorPlaneProject(FVector::ForwardVector, Up).GetSafeNormal());
        const FVector Right = FVector::CrossProduct(Up, Forward), Base = Eye - Up * (S.RainHeightCm * .35f);
        const FVector Fall = (-Up + Forward * .12f).GetSafeNormal(); const FQuat Along = FRotationMatrix::MakeFromZ(-Fall).ToQuat();
        const int32 Touch = FMath::Max(Active, RainShownNow);
        for (int32 I = 0; I < Touch; ++I)
        {
            FRainDrop& Drop = Rain[I];
            Drop.Height -= Drop.Speed * DeltaSeconds;
            if (Drop.Height < 0)
            {
                Drop.Height += S.RainHeightCm; Drop.X = FMath::FRandRange(-1.f, 1.f) * S.RainRadiusCm; Drop.Y = FMath::FRandRange(-1.f, 1.f) * S.RainRadiusCm;
                if (FMath::Abs(Drop.X) < 140.f && FMath::Abs(Drop.Y) < 140.f) Drop.X += Drop.X < 0 ? -140.f : 140.f;      // never a streak against the lens
            }
            const bool bShown = I < Active;
            RainStreaks->UpdateInstanceTransform(I, FTransform(Along, Base + Forward * Drop.X + Right * Drop.Y - Fall * Drop.Height, bShown ? FVector(.019f, .019f, 1.6f) : FVector::ZeroVector), true, I == Touch - 1, true);
        }
        RainShownNow = Active;
    }

    // Lightning: a flash that flickers out and a bolt that is gone before it.
    if (FlashLeft > 0)
    {
        FlashLeft = FMath::Max(0.f, FlashLeft - DeltaSeconds);
        const float Life = FlashLeft / FMath::Max(.05f, S.FlashSeconds), Flicker = .55f + .45f * FMath::Sin(FlashLeft * 95.f);
        Flash->SetIntensity(FlashPeak * Life * Life * Flicker);
        if (FlashLeft <= 0) { Flash->SetIntensity(0.f); Flash->SetVisibility(false); }
        if (bBoltShown && Life < .45f)
        {
            bBoltShown = false; const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
            for (int32 I = 0; I < BoltSegments; ++I) Bolt->UpdateInstanceTransform(I, Hidden, true, I == BoltSegments - 1, true);
        }
    }
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0; Cost.WeatherMs += Ms; Cost.WorstWeatherMs = FMath::Max(Cost.WorstWeatherMs, Ms); ++Cost.WeatherFrames;
}
void AVoyagerCityfall::MulticastStrike_Implementation(FVector_NetQuantize At, bool bBuilding)
{
    ++StrikesPresented;
    if (GetNetMode() == NM_DedicatedServer || !Flash || !Bolt) return;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const FVector Ground = FVector(At); FVector Up = FVector::UpVector;
    if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) if (const APawn* Pawn = PC->GetPawn()) Up = Pawn->GetActorUpVector();
    // The flash: a cold light above the strike, strong enough to read through the storm's mist.
    Flash->SetWorldLocation(Ground + Up * 2600.0); Flash->SetVisibility(true); FlashPeak = S.FlashIntensity; FlashLeft = S.FlashSeconds; Flash->SetIntensity(FlashPeak);
    // The bolt: a jagged run of lit segments from the cloud base to the ground, the same on every machine.
    FRandomStream Random(int32(uint32(FMath::RoundToInt(Ground.X * .1)) * 73856093u ^ uint32(FMath::RoundToInt(Ground.Y * .1)) * 19349663u));
    const FVector Across = FVector::CrossProduct(Up, FVector::VectorPlaneProject(FrameForward, Up).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector)).GetSafeNormal();
    const FVector Ahead = FVector::CrossProduct(Across, Up);
    const double Top = 32000.0; FVector From = Ground + Up * Top + Across * Random.FRandRange(-5000.f, 5000.f) + Ahead * Random.FRandRange(-5000.f, 5000.f);
    for (int32 I = 0; I < BoltSegments; ++I)
    {
        const double Share = double(I + 1) / BoltSegments;
        FVector To = Ground + Up * (Top * (1.0 - Share)) + (I == BoltSegments - 1 ? FVector::ZeroVector : (Across * Random.FRandRange(-1.f, 1.f) + Ahead * Random.FRandRange(-1.f, 1.f)) * (2200.0 * (1.0 - Share) + 300.0));
        const FVector Run = To - From; const double Length = Run.Size();
        Bolt->UpdateInstanceTransform(I, FTransform(FRotationMatrix::MakeFromZ(Run.GetSafeNormal()).ToQuat(), (From + To) * .5, FVector(.5f, .5f, float(Length / 100.0))), true, I == BoltSegments - 1, true);
        From = To;
    }
    bBoltShown = true;
    // Thunder arrives when sound would: a third of a kilometre a second.
    if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/S_Explosion.S_Explosion")))
    {
        FVector Ear = Ground; if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) if (PC->PlayerCameraManager) Ear = PC->PlayerCameraManager->GetCameraLocation();
        const float Metres = float(FVector::Dist(Ear, Ground) / 100.0), Delay = FMath::Clamp(Metres / 343.f, .02f, 6.f), Volume = FMath::Clamp(1.4f - Metres / 500.f, .25f, 1.2f);
        FTimerHandle Handle; TWeakObjectPtr<AVoyagerCityfall> Self(this);
        GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Self, Sound, Ground, Volume, bBuilding]()
        {
            if (Self.IsValid()) UGameplayStatics::PlaySoundAtLocation(Self.Get(), Sound, Ground, Volume, bBuilding ? .5f : .42f);
        }), Delay, false);
    }
}
void AVoyagerCityfall::DebugSetWeather(lc::SiegeWeather Kind, int32 Seconds, bool bNaturalStrikes)
{
    if (!HasAuthority()) return;
    WeatherState.kind = Kind; WeatherState.ticksLeft = FMath::Max(1, Seconds) * lc::SiegeTicksPerSecond;
    WeatherState.strikeTicks = bNaturalStrikes ? VoyagerSiege::Settings().Weather.strikeMinTicks : MAX_int32 / 2;
    Weather = uint8(Kind); ForceNetUpdate();
    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL WEATHER forced %s for %d s"), VoyagerSiege::WeatherName(Kind), Seconds);
}
bool AVoyagerCityfall::DebugStrike(const FVector& World)
{
    int32 X = 0, Y = 0; if (!HasAuthority() || !WorldToCell(World, X, Y)) return false;
    lc::SiegeStrike Strike; Strike.x = X; Strike.y = Y; Strike.onBuilding = !IsCellOpen(X, Y);
    ApplyStrike(Strike); return true;
}
