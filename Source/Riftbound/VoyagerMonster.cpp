// Cityfall presentation (D-051): the monster actor, and the gore every machine builds for itself
// from one replicated death cue. Nothing in this file decides anything: health, zones, head
// bursts and kills are the pure core's through the director.
#include "VoyagerCityfall.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "RiftVisual.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarVoyagerGore(TEXT("voyager.Gore"), 2, TEXT("Human and Cityfall impacts: 0 off, 1 reduced, 2 full."), ECVF_Default);

namespace
{
    struct FLook { FLinearColor Skin, Dark, Eye; float Scale, Bulk, Arm; bool bPlates; };
    FLook LookOf(lc::SiegeMonster Kind)
    {
        switch (Kind)
        {
        case lc::SiegeMonster::Stalker: return {FLinearColor(.035f, .035f, .05f), FLinearColor(.01f, .01f, .015f), FLinearColor(.9f, .1f, .05f), 1.08f, .82f, 1.28f, false};
        case lc::SiegeMonster::Breacher: return {FLinearColor(.19f, .17f, .16f), FLinearColor(.07f, .075f, .085f), FLinearColor(1.f, .45f, .05f), 1.62f, 1.5f, 1.05f, true};
        case lc::SiegeMonster::Corroder: return {FLinearColor(.16f, .26f, .07f), FLinearColor(.05f, .10f, .02f), FLinearColor(.55f, 1.f, .1f), 1.12f, 1.45f, .9f, false};
        case lc::SiegeMonster::Screecher: return {FLinearColor(.62f, .58f, .52f), FLinearColor(.22f, .18f, .17f), FLinearColor(1.f, .95f, .6f), 1.22f, .68f, 1.12f, false};
        case lc::SiegeMonster::Tempest: return {FLinearColor(.04f, .07f, .16f), FLinearColor(.01f, .02f, .05f), FLinearColor(.25f, .7f, 1.f), 1.25f, 1.05f, 1.1f, true};
        case lc::SiegeMonster::Colossus: return {FLinearColor(.12f, .09f, .085f), FLinearColor(.04f, .035f, .035f), FLinearColor(1.f, .2f, .05f), 2.7f, 1.6f, 1.15f, true};
        default: return {FLinearColor(.34f, .2f, .17f), FLinearColor(.12f, .06f, .05f), FLinearColor(1.f, .75f, .15f), 1.f, 1.f, 1.f, false};
        }
    }
    USceneComponent* Joint(AActor* Owner, USceneComponent* Parent, const FVector& Position, TArray<TObjectPtr<UActorComponent>>& Parts)
    {
        auto* Component = NewObject<USceneComponent>(Owner);
        Component->SetupAttachment(Parent); Component->SetRelativeLocation(Position); Component->RegisterComponent(); Parts.Add(Component); return Component;
    }
    /** One body part. Materials are shared across a monster's parts: five instances, not one per mesh. */
    UStaticMeshComponent* Part(AActor* Owner, USceneComponent* Parent, const TCHAR* Shape, const FVector& Location, const FVector& Scale, UMaterialInterface* Material, TArray<TObjectPtr<UActorComponent>>& Parts, bool bGlow = false, const FRotator& Rotation = FRotator::ZeroRotator)
    {
        static TMap<FString, TWeakObjectPtr<UStaticMesh>> Shapes;
        TWeakObjectPtr<UStaticMesh>& Cached = Shapes.FindOrAdd(Shape);
        if (!Cached.IsValid()) Cached = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape));
        auto* Mesh = NewObject<UStaticMeshComponent>(Owner);
        Mesh->SetupAttachment(Parent); Mesh->SetStaticMesh(Cached.Get());
        Mesh->SetRelativeLocation(Location); Mesh->SetRelativeScale3D(Scale); Mesh->SetRelativeRotation(Rotation);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); Mesh->SetMaterial(0, Material); Mesh->SetCastShadow(!bGlow); Mesh->SetCanEverAffectNavigation(false);
        Mesh->RegisterComponent(); Parts.Add(Mesh); return Mesh;
    }
    UMaterialInstanceDynamic* Skinned(AActor* Owner, const FLinearColor& Color, float Roughness, bool bGlow = false)
    {
        UMaterialInstanceDynamic* Material = RiftVisual::Material(Owner, Color, bGlow);
        if (Material) Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
        return Material;
    }
}

// ---------------------------------------------------------------- the monster
AVoyagerMonster::AVoyagerMonster()
{
    PrimaryActorTick.bCanEverTick = true; bReplicates = true; bAlwaysRelevant = false;
    SetReplicateMovement(false); SetNetUpdateFrequency(12.f); SetMinNetUpdateFrequency(8.f);
    SetNetCullDistanceSquared(FMath::Square(16000.f));
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("MonsterRoot")));
    VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("MonsterVisuals")); VisualRoot->SetupAttachment(GetRootComponent());
    VisualRoot->SetAbsolute(true, true, false);                       // interpolated in world space; scale follows the actor
    Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body")); Body->SetupAttachment(GetRootComponent());
    Body->InitCapsuleSize(36.f, 72.f); Body->SetRelativeLocation(FVector(0, 0, 74));
    Head = CreateDefaultSubobject<USphereComponent>(TEXT("Head")); Head->SetupAttachment(GetRootComponent());
    Head->InitSphereRadius(19.f); Head->SetRelativeLocation(FVector(30, 0, 160));
    for (UPrimitiveComponent* Shape : {static_cast<UPrimitiveComponent*>(Body), static_cast<UPrimitiveComponent*>(Head)})
    {
        Shape->SetCollisionEnabled(ECollisionEnabled::QueryOnly); Shape->SetCollisionObjectType(ECC_Pawn);
        Shape->SetCollisionResponseToAllChannels(ECR_Ignore); Shape->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Shape->SetGenerateOverlapEvents(false); Shape->SetCanEverAffectNavigation(false); Shape->CanCharacterStepUpOn = ECB_No;
    }
    Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);         // a horde is a wall of bodies
    Tags.Add(TEXT("VoyagerMonster"));
}
void AVoyagerMonster::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerMonster, Kind); DOREPLIFETIME(AVoyagerMonster, Squad); DOREPLIFETIME(AVoyagerMonster, VisualSeed);
    DOREPLIFETIME(AVoyagerMonster, Pose); DOREPLIFETIME(AVoyagerMonster, DeathCue); DOREPLIFETIME(AVoyagerMonster, HealthCp);
}
void AVoyagerMonster::InitializeMonster(lc::SiegeMonster InKind, uint32 InSquad, int32 Seed)
{
    Kind = uint8(InKind); Squad = InSquad; VisualSeed = Seed;
    HealthCp = VoyagerSiege::Settings().Director.monsters[FMath::Clamp(int32(Kind), 0, lc::SiegeMonsterCount - 1)].healthCp;
    Pose.Location = GetActorLocation(); Pose.Rotation = GetActorRotation();
    OnRep_Kind();
}
void AVoyagerMonster::BeginPlay() { Super::BeginPlay(); if (VisualSeed != 1 || HasAuthority()) OnRep_Kind(); }
void AVoyagerMonster::OnRep_Kind()
{
    BodyScale = LookOf(MonsterKind()).Scale; SetActorScale3D(FVector(BodyScale));
    if (!bVisualsBuilt && GetNetMode() != NM_DedicatedServer && HasActorBegunPlay()) BuildVisuals();
}
void AVoyagerMonster::OnRep_Pose()
{
    if (HasAuthority()) return;
    SetActorLocationAndRotation(Pose.Location, Pose.Rotation, false);
    if (!bVisualsBuilt) VisualRoot->SetWorldLocationAndRotation(Pose.Location, Pose.Rotation);
}
void AVoyagerMonster::OnRep_DeathCue() { if (DeathCue.bDead && !bDeathPresented) PresentDeath(); }
double AVoyagerMonster::SynchronizedTime() const
{
    if (const auto* State = GetWorld()->GetGameState<AVoyagerState>()) return State->GetServerWorldTimeSeconds();
    return GetWorld()->GetTimeSeconds();
}
FVector AVoyagerMonster::HeadLocation() const { return Head->GetComponentLocation(); }
FVector AVoyagerMonster::TorsoLocation() const { return Body->GetComponentLocation() + GetActorUpVector() * 22.0 * BodyScale; }
bool AVoyagerMonster::IsHeadShown() const { return HeadParts.Num() > 0 && HeadParts[0] && HeadParts[0]->IsVisible(); }
lc::SiegeZone AVoyagerMonster::ZoneOf(const FHitResult& Hit) const
{
    if (Hit.GetComponent() == Head) return lc::SiegeZone::Head;
    const double Height = FVector::DotProduct(FVector(Hit.ImpactPoint) - GetActorLocation(), GetActorUpVector()) / FMath::Max(.1f, BodyScale);
    return Height < 62.0 ? lc::SiegeZone::Limb : lc::SiegeZone::Torso;
}
bool AVoyagerMonster::ApplySiegeHit(int32 DamageCp, lc::SiegeZone Zone, const FVector& Direction, int32 StaggerCp, int32 InSlowPermille, AController* Shooter)
{
    if (!HasAuthority() || DeathCue.bDead || DamageCp <= 0) return false;
    const lc::SiegeMonsterRule& Rule = VoyagerSiege::Settings().Director.monsters[FMath::Clamp(int32(Kind), 0, lc::SiegeMonsterCount - 1)];
    const int32 Before = HealthCp; HealthCp = FMath::Max(0, HealthCp - DamageCp);
    const double Now = GetWorld()->GetTimeSeconds();
    // Armour shrugs a stagger off: the heavier the plate, the harder the push it takes.
    if (StaggerCp > 0 && StaggerCp >= 1500 + Rule.armourPermille * 4) StaggerUntil = Now + .55;
    if (InSlowPermille > 0) { SlowPermille = FMath::Max(SlowPermille, InSlowPermille); SlowUntil = Now + 2.5; }
    if (HealthCp > 0) return false;
    DeathCue.bDead = true; DeathCue.bHeadBurst = lc::SiegeHeadBursts(Zone, DamageCp, Before, Rule.headBurstCp); DeathCue.Zone = uint8(Zone);
    DeathCue.Direction = Direction.GetSafeNormal(UE_SMALL_NUMBER, GetActorForwardVector()); DeathCue.Seed = uint16(uint32(VisualSeed) * 40503u + uint32(Before));
    DeathCue.Time = float(SynchronizedTime());
    Pose.Velocity = FVector::ZeroVector; Pose.State = 0;
    SetActorEnableCollision(false); ForceNetUpdate();
    if (auto* Siege = AVoyagerCityfall::Find(GetWorld())) Siege->OnMonsterKilled(this, Shooter, Zone == lc::SiegeZone::Head);
    if (GetNetMode() != NM_DedicatedServer) PresentDeath();
    UE_LOG(LogTemp, Verbose, TEXT("VOYAGER CITYFALL KILL kind=%s zone=%d head_burst=%d"), VoyagerSiege::MonsterName(MonsterKind()), int32(Zone), DeathCue.bHeadBurst ? 1 : 0);
    return true;
}
float AVoyagerMonster::TakeDamage(float Damage, const FDamageEvent& Event, AController* DamageInstigator, AActor* Causer)
{
    if (!HasAuthority() || !FMath::IsFinite(Damage) || Damage <= 0 || DeathCue.bDead) return 0;
    const FVector From = Causer ? Causer->GetActorLocation() : GetActorLocation() - GetActorForwardVector() * 100.0;
    ApplySiegeHit(FMath::RoundToInt(FMath::Min(Damage, 100000.f) * 100.f), lc::SiegeZone::Torso, (GetActorLocation() - From).GetSafeNormal(), 0, 0, DamageInstigator);
    return Damage;
}
void AVoyagerMonster::BuildVisuals()
{
    if (bVisualsBuilt) return;
    const FLook Look = LookOf(MonsterKind()); FRandomStream Random(VisualSeed);
    const float B = Look.Bulk; const FLinearColor Tone = Look.Skin * Random.FRandRange(.82f, 1.15f);
    UMaterialInstanceDynamic* Skin = Skinned(this, Tone, .62f); UMaterialInstanceDynamic* Shade = Skinned(this, Tone * .8f, .66f);
    UMaterialInstanceDynamic* Dark = Skinned(this, Look.Dark, .5f); UMaterialInstanceDynamic* Eye = Skinned(this, Look.Eye, .3f, true);
    UMaterialInstanceDynamic* Wet = Skinned(this, FLinearColor(.16f, .004f, .006f), .12f);
    BodyRoot = Joint(this, VisualRoot, FVector::ZeroVector, Parts);
    USceneComponent* Torso = Joint(this, BodyRoot, FVector(0, 0, 92), Parts);
    Part(this, BodyRoot, TEXT("Sphere"), FVector(0, 0, 88), FVector(.34f * B, .32f * B, .26f), Dark, Parts);
    Part(this, Torso, TEXT("Sphere"), FVector(2, 0, 32), FVector(.40f * B, .48f * B, .64f), Skin, Parts);
    Part(this, Torso, TEXT("Sphere"), FVector(-9, 0, 44), FVector(.26f * B, .38f * B, .34f), Shade, Parts);                // the hunch
    if (Look.bPlates)
    {
        Part(this, Torso, TEXT("Cube"), FVector(15 * B, 0, 36), FVector(.10f, .46f * B, .44f), Dark, Parts, false, FRotator(-8, 0, 0));
        Part(this, Torso, TEXT("Cube"), FVector(-2, 25 * B, 58), FVector(.26f, .16f, .10f), Dark, Parts); Part(this, Torso, TEXT("Cube"), FVector(-2, -25 * B, 58), FVector(.26f, .16f, .10f), Dark, Parts);
    }
    HeadPivot = Joint(this, Torso, FVector(8, 0, 72), Parts);
    HeadParts.Add(Part(this, HeadPivot, TEXT("Sphere"), FVector(2, 0, 4), FVector(.32f, .29f, .34f), Skin, Parts));
    HeadParts.Add(Part(this, HeadPivot, TEXT("Cube"), FVector(11, 0, -9), FVector(.17f, .19f, .08f), Dark, Parts, false, FRotator(14, 0, 0)));   // the jaw, hanging open
    HeadParts.Add(Part(this, HeadPivot, TEXT("Sphere"), FVector(15, 6.5f, 7), FVector(.055f), Eye, Parts, true));
    HeadParts.Add(Part(this, HeadPivot, TEXT("Sphere"), FVector(15, -6.5f, 7), FVector(.055f), Eye, Parts, true));
    if (MonsterKind() == lc::SiegeMonster::Screecher) HeadParts.Add(Part(this, HeadPivot, TEXT("Cone"), FVector(-4, 0, 26), FVector(.2f, .2f, .42f), Shade, Parts));
    if (MonsterKind() == lc::SiegeMonster::Tempest) HeadParts.Add(Part(this, HeadPivot, TEXT("Sphere"), FVector(0, 0, 24), FVector(.12f), Eye, Parts, true));
    Stump = Part(this, HeadPivot, TEXT("Cylinder"), FVector(0, 0, -11), FVector(.15f, .15f, .07f), Wet, Parts);
    Stump->SetVisibility(false);
    for (int32 Side = -1; Side <= 1; Side += 2)
    {
        USceneComponent* Shoulder = Joint(this, Torso, FVector(4, Side * 25.f * B, 56), Parts); ArmPivots.Add(Shoulder);
        Part(this, Shoulder, TEXT("Cylinder"), FVector(0, 0, -18 * Look.Arm), FVector(.12f * B, .12f * B, .36f * Look.Arm), Skin, Parts);
        USceneComponent* Elbow = Joint(this, Shoulder, FVector(0, 0, -36 * Look.Arm), Parts); ArmPivots.Add(Elbow);
        Part(this, Elbow, TEXT("Cylinder"), FVector(0, 0, -18 * Look.Arm), FVector(.09f * B, .09f * B, .36f * Look.Arm), Shade, Parts);
        for (int32 Claw = -1; Claw <= 1; ++Claw) Part(this, Elbow, TEXT("Cone"), FVector(3, Claw * 4.f, -42 * Look.Arm), FVector(.045f, .045f, .16f), Dark, Parts, false, FRotator(180, 0, 0));
        USceneComponent* Hip = Joint(this, BodyRoot, FVector(0, Side * 11.f * B, 88), Parts); LegPivots.Add(Hip);
        Part(this, Hip, TEXT("Cylinder"), FVector(0, 0, -22), FVector(.15f * B, .15f * B, .44f), Shade, Parts);
        USceneComponent* Knee = Joint(this, Hip, FVector(0, 0, -44), Parts); LegPivots.Add(Knee);
        Part(this, Knee, TEXT("Cylinder"), FVector(0, 0, -21), FVector(.11f * B, .11f * B, .42f), Shade, Parts);
        Part(this, Knee, TEXT("Cube"), FVector(7, 0, -42), FVector(.26f, .12f, .06f), Dark, Parts);
    }
    Torso->SetRelativeRotation(FRotator(-22, 0, 0));
    ArmPivots.Insert(Torso, 0);                                        // [0] the torso, then shoulder/elbow pairs
    VisualRoot->SetWorldLocationAndRotation(GetActorLocation(), GetActorRotation());
    bVisualsBuilt = true;
    if (DeathCue.bDead && !bDeathPresented) PresentDeath();
}
void AVoyagerMonster::PresentDeath()
{
    bDeathPresented = true;
    SetActorEnableCollision(false);
    if (DeathCue.bHeadBurst) { for (UStaticMeshComponent* Piece : HeadParts) if (Piece) Piece->SetVisibility(false); if (Stump) Stump->SetVisibility(true); }
    if (auto* Siege = AVoyagerCityfall::Find(GetWorld())) Siege->PresentGore(this, DeathCue);
}
void AVoyagerMonster::Animate(float D)
{
    if (!bVisualsBuilt || !BodyRoot || ArmPivots.Num() < 5 || LegPivots.Num() < 4) return;
    const double Time = SynchronizedTime(); const float Speed = float(Pose.Velocity.Size());
    const float Extrapolation = FMath::Clamp(float(Time) - Pose.ServerTime, 0.f, .15f);
    const FVector Render = (HasAuthority() ? GetActorLocation() : Pose.Location) + (DeathCue.bDead ? FVector::ZeroVector : Pose.Velocity * Extrapolation);
    if (FVector::DistSquared(VisualRoot->GetComponentLocation(), Render) > FMath::Square(3000.f)) VisualRoot->SetWorldLocation(Render);
    else VisualRoot->SetWorldLocation(FMath::VInterpTo(VisualRoot->GetComponentLocation(), Render, D, 14.f));
    VisualRoot->SetWorldRotation(FQuat::Slerp(VisualRoot->GetComponentQuat(), (HasAuthority() ? GetActorRotation() : Pose.Rotation).Quaternion(), 1.f - FMath::Exp(-D * 12.f)).GetNormalized());
    const float Seed = float(uint32(VisualSeed) % 1000) * .013f;
    if (DeathCue.bDead)
    {
        // Shot from the front it goes over backwards, from behind on its face; the same on every machine.
        const float Fall = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((float(Time) - DeathCue.Time) / .55f, 0.f, 1.f));
        const bool bBackward = FVector::DotProduct(FVector(DeathCue.Direction), VisualRoot->GetForwardVector()) < 0;
        BodyRoot->SetRelativeRotation(FRotator((bBackward ? 84.f : -86.f) * Fall, 0, (float(DeathCue.Seed % 40) - 20.f) * Fall));
        BodyRoot->SetRelativeLocation(FVector(0, 0, 14.f * Fall));
        ArmPivots[1]->SetRelativeRotation(FRotator(-30 * Fall, 0, 35 * Fall)); ArmPivots[3]->SetRelativeRotation(FRotator(20 * Fall, 0, -40 * Fall));
        LegPivots[0]->SetRelativeRotation(FRotator(12 * Fall, 0, 0)); LegPivots[2]->SetRelativeRotation(FRotator(-18 * Fall, 0, 0));
        return;
    }
    const float Phase = (Pose.GaitDistance + Speed * Extrapolation) * (2.f * PI / 150.f) + Seed, Moving = FMath::Clamp(Speed / 140.f, 0.f, 1.f);
    const float Beat = float(Time) * 13.f + Seed * 7.f;
    float Lean = -22.f - 9.f * Moving, ArmL = -14.f, ArmR = -14.f, Elbow = -20.f;
    if (Pose.State == 1) { ArmL = -62.f + FMath::Sin(Phase) * 20.f; ArmR = -62.f - FMath::Sin(Phase) * 20.f; Elbow = -35.f; }
    else if (Pose.State == 2) { Lean = -30.f + FMath::Sin(Beat) * 8.f; ArmL = -95.f + FMath::Sin(Beat) * 48.f; ArmR = -95.f + FMath::Sin(Beat + 2.2f) * 48.f; Elbow = -50.f; }
    else if (Pose.State == 3) { Lean = 16.f; ArmL = 25.f; ArmR = 30.f; Elbow = -10.f; }
    else if (Pose.State == 4) { Lean = -62.f; ArmL = -128.f; ArmR = -128.f; Elbow = -8.f; }          // a pounce: flat out, claws first
    ArmPivots[0]->SetRelativeRotation(FRotator(Lean, FMath::Sin(Phase) * 5.f * Moving, 0));
    ArmPivots[1]->SetRelativeRotation(FRotator(ArmL, 0, -8)); ArmPivots[2]->SetRelativeRotation(FRotator(Elbow, 0, 0));
    ArmPivots[3]->SetRelativeRotation(FRotator(ArmR, 0, 8)); ArmPivots[4]->SetRelativeRotation(FRotator(Elbow, 0, 0));
    LegPivots[0]->SetRelativeRotation(FRotator(FMath::Sin(Phase) * 40.f * Moving, 0, 0)); LegPivots[1]->SetRelativeRotation(FRotator(FMath::Max(0.f, FMath::Cos(Phase)) * 52.f * Moving, 0, 0));
    LegPivots[2]->SetRelativeRotation(FRotator(-FMath::Sin(Phase) * 40.f * Moving, 0, 0)); LegPivots[3]->SetRelativeRotation(FRotator(FMath::Max(0.f, -FMath::Cos(Phase)) * 52.f * Moving, 0, 0));
    BodyRoot->SetRelativeLocation(FVector(0, 0, FMath::Abs(FMath::Sin(Phase)) * 4.f * Moving));
    if (HeadPivot) HeadPivot->SetRelativeRotation(FRotator(18.f + FMath::Sin(Beat * .4f) * 6.f, FMath::Sin(Beat * .23f) * 14.f, 0));
}
void AVoyagerMonster::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetNetMode() != NM_DedicatedServer) Animate(DeltaSeconds);
}

// ---------------------------------------------------------------- gore, local to each machine
void AVoyagerCityfall::BuildGorePools()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    auto Pool = [this](const TCHAR* Shape, const FLinearColor& Color, float Roughness, int32 Count, bool bGlow)
    {
        auto* Mesh = NewObject<UInstancedStaticMeshComponent>(this);
        Mesh->SetupAttachment(GetRootComponent()); Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape)));
        UMaterialInstanceDynamic* Material = RiftVisual::Material(this, Color, bGlow);
        if (Material) Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
        Mesh->SetMaterial(0, Material); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); Mesh->SetCastShadow(false); Mesh->SetCanEverAffectNavigation(false);
        Mesh->RegisterComponent();
        const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
        for (int32 I = 0; I < Count; ++I) Mesh->AddInstance(Hidden, false);
        return Mesh;
    };
    Droplets = Pool(TEXT("Sphere"), FLinearColor(.2f, .004f, .006f), .1f, S.MaxDroplets, false);
    Fragments = Pool(TEXT("Cube"), FLinearColor(.62f, .56f, .47f), .7f, S.MaxFragments, false);
    Splats = Pool(TEXT("Cylinder"), FLinearColor(.13f, .003f, .005f), .08f, S.MaxSplats, false);
    // Acid: a dark, wet slick with a dim sickly core. Two discs a pool, never a lamp on the ground.
    AcidDiscs = Pool(TEXT("Cylinder"), FLinearColor(.035f, .11f, .012f), .04f, S.MaxPools, false);
    AcidCores = Pool(TEXT("Cylinder"), FLinearColor(.014f, .05f, .006f), .1f, S.MaxPools, true);
    Particles.SetNum(S.MaxDroplets + S.MaxFragments);
}
int32 AVoyagerCityfall::SplatCount() const { return FMath::Min(SplatsLaid, VoyagerSiege::Settings().MaxSplats); }
int32 AVoyagerCityfall::LiveDropletCount() const { int32 Count = 0; for (const FParticle& P : Particles) if (P.Life > 0) ++Count; return Count; }
void AVoyagerCityfall::LaySplat(const FVector& At, const FVector& Normal, float Radius)
{
    const int32 Max = VoyagerSiege::Settings().MaxSplats; if (!Splats || Max <= 0) return;
    const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    FRandomStream Random(int32(SplatsLaid * 2654435761u));
    const FQuat Spin(N, Random.FRandRange(0.f, 2.f * PI));
    const FTransform Transform(Spin * FRotationMatrix::MakeFromZ(N).ToQuat(), At + N * .9, FVector(Radius / 50.f, Radius / 50.f * Random.FRandRange(.62f, 1.f), .006f));
    Splats->UpdateInstanceTransform(SplatCursor, Transform, true, true, true);
    SplatCursor = (SplatCursor + 1) % Max; ++SplatsLaid;                        // the oldest stain is the one that goes
}
void AVoyagerCityfall::Burst(const FVector& At, const FVector& Direction, int32 Drops, int32 Bits, float Speed, FRandomStream& Random)
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    // The ground under the burst, once: every particle of it lands at that radius.
    const FVector Centre = Voyager::PlanetCenter(System, Planet);
    const double FloorRadius = (GroundAt(At, 0.0) - Centre).Size();
    auto Emit = [&](int32 First, int32 Count, int32 Wanted, bool bFragment)
    {
        int32 Made = 0;
        for (int32 I = 0; I < Count && Made < Wanted; ++I)
        {
            // Take a free slot, or the one with the least life left.
            int32 Slot = INDEX_NONE; float Least = 1.0e9f;
            for (int32 Probe = 0; Probe < Count; ++Probe) { const FParticle& P = Particles[First + Probe]; if (P.Life <= 0) { Slot = First + Probe; break; } if (P.Life < Least) { Least = P.Life; Slot = First + Probe; } }
            if (Slot == INDEX_NONE) return;
            FParticle& P = Particles[Slot]; P.bFragment = bFragment; P.Position = At + Random.VRand() * 6.0; P.FloorRadius = FloorRadius;
            P.Velocity = Random.VRandCone(Direction, bFragment ? 1.1f : .85f) * Speed * Random.FRandRange(.25f, 1.f) + FVector(Random.VRand()) * Speed * .12f;
            P.Life = Random.FRandRange(1.2f, 2.6f); P.Size = bFragment ? Random.FRandRange(.025f, .06f) : Random.FRandRange(.018f, .05f); ++Made;
        }
    };
    Emit(0, S.MaxDroplets, Drops, false); Emit(S.MaxDroplets, S.MaxFragments, Bits, true);
}
void AVoyagerCityfall::TickGore(float DeltaSeconds)
{
    PresentPools();
    if (!Droplets || !Fragments || Particles.IsEmpty()) return;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const FVector Origin = FrameOrigin.IsZero() ? GetActorLocation() : FrameOrigin;
    bool bDrops = false, bBits = false;
    for (int32 I = 0; I < Particles.Num(); ++I)
    {
        FParticle& P = Particles[I]; if (P.Life <= 0) continue;
        const bool bFragment = I >= S.MaxDroplets; UInstancedStaticMeshComponent* Mesh = bFragment ? Fragments : Droplets; const int32 Index = bFragment ? I - S.MaxDroplets : I;
        const FVector Centre = Voyager::PlanetCenter(System ? System : Voyager::HomeSystem, Planet);
        const FVector Up = (P.Position - Centre).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
        P.Velocity -= Up * 980.0 * DeltaSeconds; P.Velocity *= FMath::Pow(.35f, DeltaSeconds);
        const FVector Next = P.Position + P.Velocity * DeltaSeconds;
        P.Life -= DeltaSeconds;
        // A droplet that reaches the ground is a stain; fragments come to rest and stay a while.
        const bool bLanded = (Next - Centre).Size() <= P.FloorRadius + 1.0;
        const FVector Ground = Centre + (Next - Centre).GetSafeNormal() * P.FloorRadius;
        if (bLanded || P.Life <= 0)
        {
            if (bLanded && !bFragment && (I % 3) == 0) LaySplat(Ground, Up, P.Size * 420.f);
            if (bLanded && bFragment) { P.Velocity = FVector::ZeroVector; P.Position = Ground + Up * 1.5; P.Life = FMath::Min(P.Life, 6.f); if (P.Life > 0) { Mesh->UpdateInstanceTransform(Index, FTransform(FQuat(Up, float(I)), P.Position, FVector(P.Size)), true, false, true); bBits = true; continue; } }
            P.Life = 0; Mesh->UpdateInstanceTransform(Index, FTransform(FQuat::Identity, Origin, FVector::ZeroVector), true, false, true);
            (bFragment ? bBits : bDrops) = true; continue;
        }
        P.Position = Next;
        const float Stretch = bFragment ? 1.f : FMath::Clamp(float(P.Velocity.Size()) / 260.f, 1.f, 3.2f);      // a drop in flight is a streak
        const FQuat Facing = bFragment ? FQuat(Up, P.Life * 9.f) : FRotationMatrix::MakeFromZ(P.Velocity.GetSafeNormal(UE_SMALL_NUMBER, Up)).ToQuat();
        Mesh->UpdateInstanceTransform(Index, FTransform(Facing, P.Position, FVector(P.Size, P.Size, P.Size * Stretch)), true, false, true);
        (bFragment ? bBits : bDrops) = true;
    }
    if (bDrops) Droplets->MarkRenderStateDirty();
    if (bBits) Fragments->MarkRenderStateDirty();
}
void AVoyagerCityfall::PresentGore(const AVoyagerMonster* Monster, const FVoyagerSiegeDeathCue& Cue)
{
    const int32 Level = CVarVoyagerGore.GetValueOnGameThread();
    if (!Monster || !Droplets || Level <= 0) return;
    if (System == 0) if (const auto* State = GetWorld()->GetGameState<AVoyagerState>()) { System = State->SystemSeed; Planet = State->PlanetIndex; }
    FRandomStream Random(int32(Cue.Seed) * 7919 + 13);
    const FVector Along = FVector(Cue.Direction), Up = Monster->GetActorUpVector();
    const float Amount = Level >= 2 ? 1.f : .4f;
    if (Cue.bHeadBurst)
    {
        const FVector At = Monster->HeadLocation();
        Burst(At, (Along + Up * .55).GetSafeNormal(), FMath::RoundToInt(70 * Amount), FMath::RoundToInt(14 * Amount), 560.f, Random);     // the burst itself
        Burst(At - Up * 12.0, Up, FMath::RoundToInt(26 * Amount), 0, 330.f, Random);                                                        // and the neck after it
        // The wall behind the head takes the rest.
        FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerGoreWall), false, Monster);
        if (GetWorld()->LineTraceSingleByChannel(Hit, At, At + Along * 420.0, ECC_Visibility, Query) && FVector::DotProduct(Hit.ImpactNormal, Up) < .6)
        {
            LaySplat(Hit.ImpactPoint, Hit.ImpactNormal, Random.FRandRange(34.f, 52.f));
            const FVector Tangent = FVector::CrossProduct(Hit.ImpactNormal, Up).GetSafeNormal();
            for (int32 I = 0; I < FMath::RoundToInt(5 * Amount); ++I) LaySplat(Hit.ImpactPoint + Tangent * Random.FRandRange(-60.f, 60.f) - Up * Random.FRandRange(-10.f, 85.f), Hit.ImpactNormal, Random.FRandRange(6.f, 18.f));
        }
    }
    else Burst(Cue.Zone == uint8(lc::SiegeZone::Limb) ? Monster->GetActorLocation() + Up * 45.0 : Monster->TorsoLocation(), (Along + Up * .25).GetSafeNormal(), FMath::RoundToInt(24 * Amount), 0, 380.f, Random);
    // The body bleeds out where it falls.
    LaySplat(GroundAt(Monster->GetActorLocation(), 0.0), Up, Random.FRandRange(42.f, 68.f) * (Level >= 2 ? 1.f : .6f));
}
void AVoyagerCityfall::MulticastHit_Implementation(FVector_NetQuantize At, FVector_NetQuantizeNormal Direction, uint8 Flags)
{
    if (GetNetMode() == NM_DedicatedServer || !Droplets || CVarVoyagerGore.GetValueOnGameThread() <= 0 || (Flags & 2)) return;     // a kill has its own cue
    if (System == 0) if (const auto* State = GetWorld()->GetGameState<AVoyagerState>()) { System = State->SystemSeed; Planet = State->PlanetIndex; }
    FRandomStream Random(int32(FVector(At).X * 3.0 + FVector(At).Z));
    Burst(FVector(At), -FVector(Direction), (Flags & 1) ? 9 : 5, 0, 260.f, Random);
}
void AVoyagerCityfall::MulticastShot_Implementation(FVector_NetQuantize From, FVector_NetQuantize To, uint8 WeaponId)
{
    if (GetNetMode() == NM_DedicatedServer) return;
    // A tracer is one stretched droplet-pool fragment that lives a few frames: no actor, no spawn.
    if (!Fragments || Particles.IsEmpty()) return;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings(); if (S.MaxFragments <= 0) return;
    const FVector Delta = FVector(To) - FVector(From); const double Length = Delta.Size(); if (Length < 50.0) return;
    const int32 Slot = S.MaxDroplets + int32(WeaponId + uint32(From.X)) % S.MaxFragments;
    FParticle& P = Particles[Slot]; P.Life = 0;
    Fragments->UpdateInstanceTransform(Slot - S.MaxDroplets, FTransform(FRotationMatrix::MakeFromZ(Delta / Length).ToQuat(), FVector(From) + Delta * .5, FVector(.012f, .012f, float(Length / 100.0))), true, true, true);
    FTimerHandle Handle; TWeakObjectPtr<AVoyagerCityfall> Self(this); const int32 Index = Slot - S.MaxDroplets;
    GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Self, Index]()
    {
        if (Self.IsValid() && Self->Fragments && Self->Particles.IsValidIndex(VoyagerSiege::Settings().MaxDroplets + Index) && Self->Particles[VoyagerSiege::Settings().MaxDroplets + Index].Life <= 0)
            Self->Fragments->UpdateInstanceTransform(Index, FTransform(FQuat::Identity, Self->FrameOrigin, FVector::ZeroVector), true, true, true);
    }), .07f, false);
}
