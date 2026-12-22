// Opt-in field portraits and death / harvest regression on each climate's
// landing clearing. The Wild audit switch selects an isolated expedition.
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerFauna.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerWildlife.h"
#include "VoyagerVegetation.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "Materials/Material.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UnrealClient.h"

namespace VoyagerFaunaAudit
{
    // Read the actual skinned vertices in the same local tangent frame for
    // each phase. This catches a frozen mesh even if state flags change.
    struct FSample
    {
        TArray<FVector> Points;
        FBox Bounds{ForceInit};

        bool Read(AVoyagerAnimal* Animal, const FTransform& Frame)
        {
            auto* Skin = Animal->FindComponentByClass<UProceduralMeshComponent>();
            if (!Skin || !Skin->IsRegistered() || !Skin->IsVisible() || Animal->IsHidden()) return false;
            auto* Section = Skin->GetProcMeshSection(0);
            auto* Surface = Skin->GetMaterial(0);
            if (!Surface || !Surface->GetMaterial() || Surface->GetMaterial()->GetFName() != FName(TEXT("M_FieldCoat")) ||
                !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty() || Section->ProcVertexBuffer.IsEmpty())
                return false;

            const FTransform Relative = Skin->GetComponentTransform().GetRelativeTransform(Frame);
            Points.Reset(Section->ProcVertexBuffer.Num());
            Bounds.Init();
            bool bPigment = false, bMapped = false;
            const auto& First = Section->ProcVertexBuffer[0];
            for (const auto& V : Section->ProcVertexBuffer)
            {
                if (V.Position.ContainsNaN() || V.Normal.ContainsNaN() || V.UV0.ContainsNaN() || V.UV1.ContainsNaN()) return false;
                bPigment |= V.Color != First.Color;
                bMapped |= !V.UV0.Equals(First.UV0);
                const FVector P = Relative.TransformPosition(V.Position);
                if (P.ContainsNaN()) return false;
                Points.Add(P);
                Bounds += P;
            }
            return bPigment && bMapped;
        }

        double MaxMotion(const FSample& Other) const
        {
            if (Points.Num() != Other.Points.Num()) return -1.;
            double Squared = 0.;
            for (int32 I = 0; I < Points.Num(); ++I)
                Squared = FMath::Max(Squared, FVector::DistSquared(Points[I], Other.Points[I]));
            return FMath::Sqrt(Squared);
        }
    };

    enum class EStage : uint8 { Travel, Stream, Frame, Live, Damage, Fall, Rest, Harvest, Botany };

    struct FSurvey
    {
        TWeakObjectPtr<ACameraActor> Camera;
        TWeakObjectPtr<AVoyagerAnimal> Subject;
        TSet<FString> Names;
        FString Folder;
        FSample Live, Fall, Rest;
        FTransform Frame;
        EStage Stage = EStage::Travel;
        double Since = 0.;
        int32 Visit = 0, Planet = INDEX_NONE;
        int32 FloraCount = 0;
        bool bDone = false, bHeadless = false;
        TArray<int32> BeforeHit;

        int32 Species() const { return Visit / 2 + (Visit % 2) * Voyager::PlanetCount; }
        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp, Error, TEXT("VOYAGER FAUNA FAIL species=%d planet=%d stage=%d reason=%s"),
                Species(), Planet, int32(Stage), Reason);
            bDone = true;
            FPlatformMisc::RequestExit(false);
        }
        void Advance(EStage Next, double Now) { Stage = Next; Since = Now; }
        void Capture(const TCHAR* Phase) const
        {
            if (!bHeadless)
                FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("Species%02d_%s.png"), Species(), Phase), false, false);
        }
        void Aim(double Height, double Distance)
        {
            // Sun azimuth is 133 degrees at these poles. Keep it over the
            // photographer's shoulder with the pad behind the lens.
            const FVector Focus = Frame.GetLocation() + FVector(0., 0., Height);
            const FVector Eye = Frame.GetLocation() + FVector(-.84 * Distance, .54 * Distance, Height + 72.);
            Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
        }
        void Start(UWorld* W, AVoyagerController* PC, AVoyagerCharacter* Player)
        {
            bHeadless = FParse::Param(FCommandLine::Get(), TEXT("NullRHI"));
            if (!FParse::Value(FCommandLine::Get(), TEXT("WildOutput="), Folder)) return Fail(TEXT("OUTPUT_DIRECTORY"));
            Camera = W->SpawnActor<ACameraActor>();
            if (!Camera.IsValid()) return Fail(TEXT("CAMERA"));
            Camera->GetCameraComponent()->SetFieldOfView(46.f);
            PC->SetViewTarget(Camera.Get());
            if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
            Player->DisableInput(PC);
            Player->GetCharacterMovement()->StopMovementImmediately();
            Player->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
            Player->SetActorHiddenInGame(true);
            // Isolate only this stand-alone test. The wilderness survey covers
            // normal population and habitat logic, including the manager cap.
            for (TActorIterator<AVoyagerWildlifeManager> It(W); It; ++It)
            {
                It->SetActorTickEnabled(false);
                It->SetActorHiddenInGame(true);
            }
            for (TActorIterator<AVoyagerAnimal> It(W); It; ++It) It->Destroy();
            for (TActorIterator<AVoyagerShip> It(W); It; ++It) It->SetActorHiddenInGame(true);
        }

        void Observe(UWorld* W, AVoyagerState* State, AVoyagerController* PC, AVoyagerCharacter* Player, AVoyagerPlayerState* PS)
        {
            if (!Camera.IsValid() || PC->GetViewTarget() != Camera.Get()) return Fail(TEXT("VIEW_CHANGED"));
            const int32 System = State->SystemSeed;
            const double Now = State->GetServerWorldTimeSeconds();
            const double Elapsed = Now - Since;
            if (Stage != EStage::Travel && Elapsed > 9.) return Fail(TEXT("TIMEOUT"));
            AVoyagerAnimal* Animal = Subject.Get();
            if (Stage != EStage::Travel && Stage != EStage::Stream && Stage != EStage::Botany && !Animal) return Fail(TEXT("MISSING_SUBJECT"));
            switch (Stage)
            {
            case EStage::Travel:
            {
                if (Visit == VoyagerFauna::SpeciesCount)
                {
                    bDone = true;
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER FAUNA COMPLETE seed=%d species=%d headless=%d"), System, Names.Num(), int32(bHeadless));
                    FPlatformMisc::RequestExit(false);
                    return;
                }
                const int32 Family = Visit / 2;
                Planet = INDEX_NONE;
                for (int32 P = 0; P < Voyager::PlanetCount; ++P)
                    if (Voyager::Biome(System, P) == Family) Planet = P;
                if (Planet == INDEX_NONE || Voyager::IsCityPlanet(System, Planet)) return Fail(TEXT("WILD_SYSTEM_REQUIRED"));
                const FVector Up = FVector(-170., -1075., Voyager::PlanetRadius(System, Planet)).GetSafeNormal();
                Frame = FTransform(Voyager::TangentRotation(Up, FVector(.18, .98, 0.)), Voyager::SurfacePoint(System, Planet, Up, 3.));
                Player->SetActorLocation(Frame.GetLocation() + FVector(-2400., 1560., 180.), false, nullptr, ETeleportType::TeleportPhysics);
                Aim(130., 820.);
                Advance(EStage::Stream, Now);
                return;
            }
            case EStage::Stream:
            {
                if (Elapsed < (Visit % 2 ? .3 : 6.)) return;
                // Only present a native specimen reachable by the game's
                // habitat selector. A family that never spawns must fail.
                const FVector Up = Frame.GetUnitAxis(EAxis::Z);
                uint32 Seed = Voyager::Hash(uint32(Voyager::PlanetSeed(System, Planet)) ^ (uint32(Species() + 1) * 7919u));
                for (int32 Attempt = 0; ; ++Attempt, ++Seed)
                {
                    if (Attempt == 128) return Fail(TEXT("NATIVE_SELECTION"));
                    if (VoyagerFauna::NativeSpecies(System, Planet, Up, Seed) == Species()) break;
                }
                Animal = W->SpawnActorDeferred<AVoyagerAnimal>(AVoyagerAnimal::StaticClass(), Frame, nullptr, nullptr,
                    ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
                if (!Animal) return Fail(TEXT("SPAWN"));
                Animal->InitializeAnimal(System, Planet, Species(), int32(Seed & 0x7fffffffu));
                Animal->FinishSpawning(Frame);
                Subject = Animal;
                if (Animal->SpeciesIndex() != Species() || Animal->PlanetIndex() != Planet ||
                    Animal->SpeciesName().IsEmpty() || Names.Contains(Animal->SpeciesName())) return Fail(TEXT("IDENTITY"));
                Names.Add(Animal->SpeciesName());
                Advance(EStage::Frame, Now);
                return;
            }
            case EStage::Frame:
            {
                if (Elapsed < .2) return;
                if (!Live.Read(Animal, Frame)) return Fail(TEXT("SKIN_OR_MATERIAL"));
                // The same camera is held through impact, fall and rest.
                const FVector Size = Live.Bounds.GetSize();
                const double Width = FMath::Max3(Size.X * 1.45, Size.Z * 2.45, 390.);
                Aim(Size.Z * .48, Width / (2. * FMath::Tan(FMath::DegreesToRadians(23.))));
                Advance(EStage::Live, Now);
                return;
            }
            case EStage::Live:
                if (Elapsed < .5) return;
                if (!Animal->IsAlive() || !Live.Read(Animal, Frame)) return Fail(TEXT("LIVE"));
                BeforeHit = PS->Items;
                Capture(TEXT("Live"));
                Advance(EStage::Damage, Now);
                return;
            case EStage::Damage:
            {
                const float Health = Animal->Health;
                if (Animal->TakeDamage(Health, FDamageEvent(), PC, Player) != Health || !Animal->IsDead() ||
                    !Animal->GetVelocity().IsNearlyZero() || Animal->Harvest(PC)) return Fail(TEXT("LETHAL_HIT"));
                if (Visit % 2)
                {
                    // Exercise an immediate harvest before the next pose update.
                    Player->SetActorLocation(Frame.GetLocation() + FVector(-260., 150., 110.), false, nullptr, ETeleportType::TeleportPhysics);
                    if (!Animal->Harvest(PC)) return Fail(TEXT("EARLY_HARVEST"));
                }
                Advance(EStage::Fall, Now);
                return;
            }
            case EStage::Fall:
                if (Elapsed < .56) return;
                if (Animal->IsDeathSettled() || !Fall.Read(Animal, Frame) || Fall.MaxMotion(Live) < 5.)
                    return Fail(TEXT("NO_FALL"));
                Capture(TEXT("Fall"));
                Advance(EStage::Rest, Now);
                return;
            case EStage::Rest:
                if (!Animal->IsDeathSettled()) return;
                if (!Rest.Read(Animal, Frame) || Rest.MaxMotion(Fall) < 5. || FMath::Abs(Rest.Bounds.Min.Z) > 15.)
                    return Fail(TEXT("REST_OR_GROUND_CONTACT"));
                Capture(TEXT("Rest"));
                Advance(EStage::Harvest, Now);
                return;
            case EStage::Harvest:
            {
                if (Elapsed < .25) return;
                FSample Check;
                if (!Animal->IsDeathSettled() || !Check.Read(Animal, Frame))
                    return Fail(TEXT("UNSTABLE_REST"));
                const double Drift = Check.MaxMotion(Rest);
                if (Drift < 0. || Drift > .5)
                    return Fail(TEXT("UNSTABLE_REST"));
                Player->SetActorLocation(Frame.GetLocation() + FVector(-260., 150., 110.), false, nullptr, ETeleportType::TeleportPhysics);
                const auto& Catalog = VoyagerFauna::Species(Species());
                TArray<int32> Expected = BeforeHit;
                if (Expected.Num() != int32(EVoyagerItem::Count)) return Fail(TEXT("INVENTORY_SIZE"));
                Expected[int32(EVoyagerItem::RawMeat)] += Catalog.Meat;
                Expected[int32(EVoyagerItem::Hide)] += Catalog.Hide;
                Expected[int32(EVoyagerItem::Bone)] += Catalog.Bone;
                if ((Visit % 2 == 0 && !Animal->Harvest(PC)) || !Animal->bHarvested || Animal->CanHarvest() || PS->Items != Expected)
                    return Fail(TEXT("HARVEST"));
                if (Animal->Harvest(PC) || PS->Items != Expected) return Fail(TEXT("DUPLICATE_GRANT"));
                UE_LOG(LogTemp, Display, TEXT("VOYAGER FAUNA PASS species=%d planet=%d vertices=%d fall_cm=%.2f rest_cm=%.2f ground_cm=%.2f meat=%d name=%s"),
                    Species(), Planet, Live.Points.Num(), Fall.MaxMotion(Live), Rest.MaxMotion(Fall), Rest.Bounds.Min.Z,
                    Catalog.Meat, *Animal->SpeciesName());
                Animal->Destroy();
                if (Visit % 2 && !bHeadless)
                {
                    Advance(EStage::Botany, Now);
                    FloraCount = 0;
                    return;
                }
                ++Visit;
                Advance(EStage::Travel, Now);
                return;
            }
            case EStage::Botany:
            {
                // Portrait an actual streamed instance. Ignore distant cells
                // from the previous planet or vegetation hidden by a scorch.
                static const TCHAR* const Models[] = { TEXT("SM_Sunrose"), TEXT("SM_SpireAloe"),
                    TEXT("SM_SnowTuft"), TEXT("SM_EmberPod"), TEXT("SM_VioletParasol") };
                static_assert(UE_ARRAY_COUNT(Models)==Voyager::PlanetCount);
                const TCHAR* Model = Models[Visit/2];
                if (!FloraCount)
                {
                    double Best = FMath::Square(6000.);
                    FVector Focus;
                    double Radius = 0.;
                    for (TActorIterator<AVoyagerVegetation> It(W); It; ++It)
                    {
                        TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Cells(*It);
                        for (const auto* Cell : Cells)
                        {
                            const UStaticMesh* Asset = Cell->GetStaticMesh();
                            if (!Asset || !Cell->IsVisible() || !Cell->IsRegistered() || Asset->GetName()!=Model) continue;
                            const FBoxSphereBounds Bounds = Asset->GetBounds();
                            for (int32 I=0; I<Cell->GetInstanceCount(); ++I)
                            {
                                FTransform T;
                                if (!Cell->GetInstanceTransform(I,T,true) || T.GetScale3D().GetMin()<.01) continue;
                                const double Distance = FVector::DistSquared(Frame.GetLocation(),T.GetLocation());
                                if (Distance>FMath::Square(6000.)) continue;
                                ++FloraCount;
                                if (Distance>=Best && Radius>0.)continue;
                                Best = Distance;
                                Radius = Bounds.SphereRadius*T.GetScale3D().GetMax();
                                Focus = T.TransformPosition(Bounds.Origin);
                            }
                        }
                    }
                    if (Radius<=0.)return Fail(TEXT("NATIVE_FLORA"));
                    const FVector Eye = Focus + FVector(-3.65,2.3,2.56)*Radius;
                    Camera->SetActorLocationAndRotation(Eye,(Focus-Eye).Rotation());
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER FLORA PASS planet=%d mesh=%s instances=%d"), Planet, Model, FloraCount);
                    Since = Now;
                    return;
                }
                if (Elapsed < .6)return;
                FScreenshotRequest::RequestScreenshot(Folder / (FString(Model)+TEXT(".png")), false, false);
                ++Visit;
                Advance(EStage::Travel, Now);
                return;
            }
            }
        }
    };

    void Tick(UWorld* W, ELevelTick, float)
    {
        static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("VoyagerFaunaAudit")) &&
            FParse::Param(FCommandLine::Get(), TEXT("VoyagerWildAudit"));
        if (!bEnabled || !W || !W->IsGameWorld() || W->GetNetMode() != NM_Standalone || W->GetTimeSeconds() < 5.) return;
        static TUniquePtr<FSurvey> Run;
        if ((Run && Run->bDone) || FScreenshotRequest::IsScreenshotRequested()) return;
        auto* PC = Cast<AVoyagerController>(W->GetFirstPlayerController());
        auto* Player = PC ? Cast<AVoyagerCharacter>(PC->GetPawn()) : nullptr;
        auto* PS = PC ? PC->GetPlayerState<AVoyagerPlayerState>() : nullptr;
        auto* State = W->GetGameState<AVoyagerState>();
        if (!Player || !PS || !State) return;
        if (!Run)
        {
            Run = MakeUnique<FSurvey>();
            Run->Start(W, PC, Player);
            return;
        }
        Run->Observe(W, State, PC, Player, PS);
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration() { Handle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick); }
        ~FRegistration() { FWorldDelegates::OnWorldPostActorTick.Remove(Handle); }
    } Registration;
}
