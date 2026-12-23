#include "VoyagerSettlement.h"
#include "VoyagerBastion.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerLifts.h"
#include "VoyagerResidential.h"
#include "VoyagerMetropolis.h"
#include "VoyagerArchitecture.h"
#include "livingcity/sim/PlanetaryCity.h"
#include "VoyagerData.h"
#include "VoyagerCityPlan.h"
#include "VoyagerCharacter.h"
#include "VoyagerCitizen.h"
#include "VoyagerPolice.h"
#include "VoyagerGameMode.h"
#include "VoyagerDestruction.h"
#include "VoyagerRuinGround.h"
#include "VoyagerFurnitureLayout.h"
#include "VoyagerFurnitureValidation.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "livingcity/destruct/BuildingStructure.h"
#include "livingcity/world/Breakage.h"

namespace
{
    /** Cube components whose pieces breaches may open: walls, glass, frames, trim and slabs. */
    const FName BreakableTag(TEXT("VoyagerBreakable"));
    FVoyagerSettlementRecord* CapturedCity=nullptr;
    int32 CapturedBuilding=INDEX_NONE;
    struct FPieceCapture
    {
        FPieceCapture(FVoyagerSettlementRecord& City,int32 Building){CapturedCity=&City;CapturedBuilding=Building;City.DamageRevision=0;}
        ~FPieceCapture(){CapturedCity=nullptr;CapturedBuilding=INDEX_NONE;}
    };
    constexpr int32 MaxCities = 6;
    // On the home world the outer plot corners lie about 295 m from the centre.
    // Stage Chaos components on approach. Finish immediately inside the safety
    // margin (including spawn, respawn and teleports) before movement resumes.
    constexpr double HomePhysicsEnter = 59000., HomePhysicsExit = 85000.;
    constexpr double HomePhysicsRequired = 44000.;
    constexpr double HomeDetailEnter = 39500., HomeDetailExit = 49000.;
    // Keep one fully populated pad beneath a vertical flight. Use surface
    // distance so orbit changes neither the footprint nor the body transforms.
    constexpr double ReturnFootprint = 65000.;
    constexpr double ReturnHeight = 2.5 * Voyager::AtmosphereHeight;
    constexpr double ApproachHeight = 2900000.;
    constexpr double ApproachDetailHeight = 2000000.;
    constexpr double CollisionSliceSeconds = .0013;
    constexpr double ApproachFootprint = 52500.;
    constexpr int32 CollisionBatchSize = 400;

    bool HasLiveCollision(const FVoyagerSettlementRecord& City)
    {
        return City.Colliders.ContainsByPredicate([](const UPrimitiveComponent* C)
        {return IsValid(C) && C->GetCollisionEnabled()!=ECollisionEnabled::NoCollision;});
    }

    bool StreamCollision(FVoyagerSettlementRecord& City, bool Immediate)
    {
        const auto Mode = City.bCollisionActive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision;
        const double Started=FPlatformTime::Seconds();
        bool Changed = false;
        for (UPrimitiveComponent* Collider : City.Colliders)
        {
            if (!IsValid(Collider) || Collider->GetCollisionEnabled() == Mode) continue;
            Collider->SetCollisionEnabled(Mode);
            Changed = true;
            // Several empty or small components fit into the same slice.
            if (!Immediate && FPlatformTime::Seconds()-Started>=CollisionSliceSeconds) break;
        }
        return Changed;
    }
    constexpr double CoreEnter = 3000000.0;
    constexpr double CoreExit = 3600000.0;
    constexpr double DetailEnter = 180000.0;
    constexpr double DetailExit = 240000.0;
    constexpr double CollisionEnter = 110000.0;
    constexpr double CollisionExit = 150000.0;
    // Grid extent and room height come from the shared plan so the layout rules and this
    // presenter cannot drift apart. Road widths are per class and live in the plan form.
    constexpr double CityHalfWidth = VoyagerCityPlan::CityHalfWidthCm;
    constexpr double PlotSpacing = VoyagerCityPlan::PlotSpacingCm;
    constexpr double RoomHeight = VoyagerCityPlan::RoomHeightCm;
    /** Slack above a ruin's top slab. That slab's centre sits ten centimetres under the ceiling
     * it caps and is twenty thick, so this band keeps the slab and drops what stood on it. */
    constexpr double RuinCapBandCm = 14.0;
    constexpr double DoorWidth = 420.0;
    constexpr double DoorHeight = 340.0;
    constexpr double StairRun = 540.0, StairLanding = 200.0;

    FString BuildingName(int32 Index, int32 Role, VoyagerCityPlan::EDistrict District)
    {
        return FString::Printf(TEXT("%s  %02d"),Role==0&&Index%2==0?TEXT("HORIZON SOCIAL BAR"):VoyagerCityPlan::RoleName(Role,District),Index + 1);
    }
    /** The site's single random stream, unchanged from the original settlement seed. */
    uint32 SiteSeed(int32 System, int32 Planet, int32 Site)
    {
        return Voyager::CitySeed(System,Planet,Site);
    }
    /** Reviewed road and district dimensions. Values outside the built-in bounds are
     * clamped; an unreadable file leaves the reviewed defaults in place and says so. */
    const VoyagerCityPlan::FCityForm& CityForm()
    {
        static const VoyagerCityPlan::FCityForm Value = []
        {
            VoyagerCityPlan::FCityForm Form = VoyagerCityPlan::DefaultForm();
            FString Text; TSharedPtr<FJsonObject> Json;
            if (!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/city_form.json"))) ||
                !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json) || !Json.IsValid())
            {
                UE_LOG(LogTemp,Warning,TEXT("VOYAGER CITY FORM using reviewed defaults: city_form.json unavailable"));
                return Form;
            }
            auto Read=[&](const FString& Key,double& V,double Low,double High)
            {double N;if(Json->TryGetNumberField(Key,N)&&FMath::IsFinite(N))V=FMath::Clamp(N,Low,High);};
            auto Road=[&](const FString& Prefix,VoyagerCityPlan::FRoadForm& R)
            {
                Read(Prefix+TEXT("_carriageway_cm"),R.CarriagewayCm,420.0,1600.0);
                Read(Prefix+TEXT("_sidewalk_cm"),R.SidewalkCm,80.0,400.0);
                Read(Prefix+TEXT("_curb_cm"),R.CurbHeightCm,0.0,30.0);
            };
            Road(TEXT("road_primary"),Form.Roads[0]);
            Road(TEXT("road_secondary"),Form.Roads[1]);
            Road(TEXT("road_local"),Form.Roads[2]);
            auto District=[&](const FString& Prefix,VoyagerCityPlan::FDistrictForm& D)
            {
                Read(Prefix+TEXT("_min_width_cm"),D.MinWidthCm,1400.0,3400.0);
                Read(Prefix+TEXT("_max_width_cm"),D.MaxWidthCm,1400.0,3400.0);
                Read(Prefix+TEXT("_min_depth_cm"),D.MinDepthCm,1400.0,3400.0);
                Read(Prefix+TEXT("_max_depth_cm"),D.MaxDepthCm,1400.0,3400.0);
                Read(Prefix+TEXT("_min_height_cm"),D.MinHeightCm,1050.0,8640.0);
                Read(Prefix+TEXT("_max_height_cm"),D.MaxHeightCm,1050.0,8640.0);
                Read(Prefix+TEXT("_setback_cm"),D.SetbackCm,0.0,900.0);
                // A reversed band is a data mistake, not a licence to generate nothing.
                D.MaxWidthCm=FMath::Max(D.MinWidthCm,D.MaxWidthCm);
                D.MaxDepthCm=FMath::Max(D.MinDepthCm,D.MaxDepthCm);
                D.MaxHeightCm=FMath::Max(D.MinHeightCm,D.MaxHeightCm);
            };
            District(TEXT("civic"),Form.Districts[0]);
            District(TEXT("commercial"),Form.Districts[1]);
            District(TEXT("mixeduse"),Form.Districts[2]);
            District(TEXT("residential"),Form.Districts[3]);
            District(TEXT("industrial"),Form.Districts[4]);
            // The right of way must leave a buildable plot between two bounding streets.
            for (VoyagerCityPlan::FRoadForm& R : Form.Roads)
            {
                const double Budget = VoyagerCityPlan::HalfCellCm - VoyagerCityPlan::PlotMarginCm
                    - VoyagerCityPlan::DoorApronCm - 700.0;
                if (R.HalfFootprintCm() <= Budget) continue;
                const double Scale = Budget / R.HalfFootprintCm();
                R.CarriagewayCm *= Scale; R.SidewalkCm *= Scale;
                UE_LOG(LogTemp,Warning,TEXT("VOYAGER CITY FORM road right of way clamped to the block budget"));
            }
            return Form;
        }();
        return Value;
    }

    struct FCityPalette
    {
        FLinearColor Wall, Secondary, Base, Road, Glow, Roof;
    };
    FCityPalette Palette(int32 Biome)
    {
        static const FCityPalette Values[] = {
            {FLinearColor(.57f,.64f,.56f),FLinearColor(.22f,.40f,.31f),FLinearColor(.18f,.24f,.21f),FLinearColor(.055f,.078f,.065f),FLinearColor(.21f,.95f,.65f),FLinearColor(.13f,.31f,.17f)},
            {FLinearColor(.68f,.49f,.29f),FLinearColor(.32f,.24f,.19f),FLinearColor(.28f,.19f,.12f),FLinearColor(.095f,.075f,.055f),FLinearColor(.25f,.78f,1.f),FLinearColor(.35f,.29f,.22f)},
            {FLinearColor(.56f,.66f,.74f),FLinearColor(.24f,.37f,.48f),FLinearColor(.18f,.25f,.32f),FLinearColor(.05f,.075f,.10f),FLinearColor(.17f,.83f,1.f),FLinearColor(.31f,.43f,.52f)},
            {FLinearColor(.37f,.36f,.35f),FLinearColor(.19f,.23f,.26f),FLinearColor(.16f,.14f,.13f),FLinearColor(.055f,.044f,.04f),FLinearColor(1.f,.39f,.12f),FLinearColor(.23f,.24f,.26f)},
            {FLinearColor(.56f,.49f,.65f),FLinearColor(.29f,.21f,.39f),FLinearColor(.19f,.16f,.24f),FLinearColor(.062f,.045f,.085f),FLinearColor(.83f,.32f,1.f),FLinearColor(.37f,.26f,.46f)}
        };
        return Values[FMath::Clamp(Biome,0,4)];
    }

    struct FCityFrame
    {
        int32 System = 1, Planet = 0;
        double Radius = 1;
        FVector Up, Forward, Right, Origin;
        FVector Direction(double X, double Y) const
        {
            return (Up + (Forward * X + Right * Y) / Radius).GetSafeNormal();
        }
        FVector Ground(double X, double Y, double Height = 0) const
        {
            return Voyager::SurfacePoint(System, Planet, Direction(X,Y), Height);
        }
        FQuat Rotation(double X, double Y) const
        {
            return Voyager::TangentRotation(Direction(X,Y), Forward).Quaternion();
        }
    };
    FCityFrame CityFrame(int32 System, int32 Planet, int32 Site)
    {
        FCityFrame Frame;
        Frame.System = System; Frame.Planet = Planet;
        Frame.Radius = Voyager::PlanetRadius(System,Planet);
        Frame.Up = AVoyagerSettlement::SiteDirection(System,Planet,Site);
        const FQuat Rotation = Voyager::TangentRotation(Frame.Up).Quaternion();
        Frame.Forward = Rotation.GetAxisX(); Frame.Right = Rotation.GetAxisY();
        Frame.Origin = Voyager::SurfacePoint(System,Planet,Frame.Up);
        return Frame;
    }

    struct FBuilding
    {
        double X, Y, Width, Depth, Height;
        int32 Style, Column, Row;
        int32 Role = 0, Storeys = VoyagerCityPlan::MinStoreys;
        double Yaw = 0, Approach = 300, Kerb = 600;
        VoyagerCityPlan::EDistrict District = VoyagerCityPlan::EDistrict::Civic;
        VoyagerCityPlan::EFacade Facade = VoyagerCityPlan::EFacade::Civic;
        int32 WallFinish = 0;
    };
    /** Linear wall colours for the plan's finish indices. Muted on purpose: the room
     * material multiplies these by its own plaster variation, and interiors share them. */
    FLinearColor WallFinishColour(int32 Finish)
    {
        static const FLinearColor Colours[VoyagerCityPlan::WallFinishCount] = {
            FLinearColor(.70f,.66f,.58f),   // limestone
            FLinearColor(.60f,.61f,.60f),   // pale concrete
            FLinearColor(.50f,.33f,.26f),   // clay brick
            FLinearColor(.70f,.57f,.40f),   // ochre render
            FLinearColor(.48f,.54f,.60f),   // blue-grey render
            FLinearColor(.80f,.79f,.75f)    // off-white
        };
        return Colours[FMath::Clamp(Finish,0,VoyagerCityPlan::WallFinishCount - 1)];
    }
    int32 Storeys(const FBuilding& B) { return B.Storeys; }
    FBuilding FromPlot(const VoyagerCityPlan::FPlot& P)
    {
        FBuilding B{};
        B.X = P.CentreXCm; B.Y = P.CentreYCm;
        B.Width = P.WidthCm; B.Depth = P.DepthCm; B.Height = P.HeightCm;
        B.Style = P.Style; B.Column = P.Column; B.Row = P.Row;
        B.Role = P.Role; B.Storeys = P.Storeys;
        B.Yaw = P.YawRadians; B.Approach = P.ApproachCm; B.Kerb = P.KerbCm;
        B.District = P.District; B.Facade = P.Facade; B.WallFinish = P.WallFinish;
        return B;
    }
    void FitTerrace(FBuilding& B,int32 Index,int32 Site)
    {
        const int32 Band=VoyagerTerraces::Band(Index);
        const double A=VoyagerTerraces::PlotAngle(Index,Site);
        const double Radius=VoyagerTerraces::Radius(Band,A,Site);
        if(B.Role==4)
        {
            B.Width=Band==0?3030.:3170.;B.Depth=3220.;
            B.Storeys=VoyagerResidential::Floors;B.Height=B.Storeys*RoomHeight;
        }
        // The inner corner of the apron is the tightest point of a wedge.
        const double Setback=Band==0?1380.:Band==1?1320.:1570.;
        const double Face=Radius+Setback+(.5+.5*FMath::Sin(Index*93.+Site))*FMath::Min(Band==2?820.:490.,(Band==2?3840.:3320.)-B.Depth);
        const auto P=VoyagerTerraces::Radial(A)*(Face+B.Depth*.5);
        B.X=P.X;B.Y=P.Y;B.Yaw=A-UE_PI*.5;
        B.Kerb=Face-Radius-VoyagerTerraces::HalfRoad;
        B.Approach=B.Kerb-115.;
    }
    void SettlementRoles(int32 System,int32 Planet,int32 Site,uint32 Seed,int32* Roles)
    {
        // Existing city archives hash building kinds. Keep their role/index contract;
        // apply the new zoning only to the additive, reserved home destination.
        if(Voyager::IsCityPlanet(System,Voyager::CitySourcePlanet(System,Planet,Site)))VoyagerCityPlan::AssignRoles(Seed,Roles);
        else for(int32 Index=0;Index<VoyagerCityPlan::PlotCount;++Index)Roles[Index]=Index%6;
    }
    /** One plot without building the whole site. Used on the hot lookup paths. */
    bool SinglePlot(int32 System, int32 Planet, int32 Site, int32 Index, FBuilding& Out)
    {
        const uint32 Seed = SiteSeed(System,Planet,Site);
        int32 Roles[VoyagerCityPlan::PlotCount];
        SettlementRoles(System,Planet,Site,Seed,Roles);
        VoyagerCityPlan::FPlot Plot;
        if (!VoyagerCityPlan::BuildPlot(Index,Seed,CityForm(),Roles,Plot)) return false;
        Out = FromPlot(Plot);
        if(Voyager::IsCityPlanet(System,Planet))FitTerrace(Out,Index,Site);
        return true;
    }
    /** Top of a raised sidewalk strip above the sampled ground: the strip is centred at
     * 10 cm plus the curb and is 16 cm plus twice the curb thick. An approach extended onto
     * the sidewalk lands on its surface. */
    double SidewalkTop(double CurbHeightCm) { return 18.0 + CurbHeightCm * 2.0; }
    double SidewalkTop(const VoyagerCityPlan::FRoadForm& Road) { return SidewalkTop(Road.CurbHeightCm); }
    double StairMinX(const FBuilding& B) { return B.Width * .5 - 600; }
    double StairMaxX(const FBuilding& B) { return B.Width * .5 - 60; }
    // Leave a full capsule-width cross aisle behind the 182 cm open door leaves.
    double StairStartY(const FBuilding& B) { return -B.Depth * .5 + 360; }
    double StairEndY(const FBuilding& B) { return StairStartY(B) + StairRun + StairLanding; }
    /** Districts, roles, footprints and massing all come from the shared plan. Index order
     * is unchanged — building indices are save data for persisted structural damage. */
    TArray<FBuilding> BuildingPlan(int32 System, int32 Planet, int32 Site)
    {
        TArray<FBuilding> Result;
        Result.Reserve(VoyagerCityPlan::PlotCount);
        const uint32 Seed = SiteSeed(System,Planet,Site);
        const VoyagerCityPlan::FCityForm& Form = CityForm();
        int32 Roles[VoyagerCityPlan::PlotCount];
        SettlementRoles(System,Planet,Site,Seed,Roles);
        for (int32 Index = 0; Index < VoyagerCityPlan::PlotCount; ++Index)
        {
            VoyagerCityPlan::FPlot Plot;
            if (VoyagerCityPlan::BuildPlot(Index,Seed,Form,Roles,Plot)){auto B=FromPlot(Plot);if(Voyager::IsCityPlanet(System,Planet))FitTerrace(B,Index,Site);Result.Add(B);}
        }
        return Result;
    }
    struct FBuildingBase
    {
        FVector Ground, Up;
        FQuat Rotation;
        double Top = 32, Bottom = -450;
        FVector Floor() const { return Ground + Up * Top; }
    };
    FBuildingBase Foundation(const FCityFrame& Frame, const FBuilding& B)
    {
        FBuildingBase Base;
        Base.Up = Frame.Direction(B.X,B.Y);
        Base.Ground = Frame.Ground(B.X,B.Y);
        // The plot yaw is applied in the building's own tangent frame, so a facade can
        // step off the street line without leaving its grid cell.
        Base.Rotation = Frame.Rotation(B.X,B.Y) * FQuat(FVector::UpVector,B.Yaw);
        double Low = 0, High = 0;
        for (int32 Corner = 0; Corner < 4; ++Corner)
        {
            const FVector Offset=Base.Rotation.RotateVector(FVector((Corner & 1 ? 1 : -1) * (B.Width + 450) * .5,
                (Corner & 2 ? 1 : -1) * (B.Depth + 450) * .5,0));
            const FVector Ground=Voyager::IsCityPlanet(Frame.System,Frame.Planet)?
                Voyager::SurfacePoint(Frame.System,Frame.Planet,Base.Up+Offset/Frame.Radius):
                Frame.Ground(B.X+(Corner&1?1:-1)*(B.Width+450)*.5,B.Y+(Corner&2?1:-1)*(B.Depth+450)*.5);
            const double Elevation = FVector::DotProduct(Ground - Base.Ground, Base.Up);
            Low = FMath::Min(Low,Elevation); High = FMath::Max(High,Elevation);
        }
        Base.Bottom = Low - 450;
        Base.Top = High + 32;
        return Base;
    }

    void DisposeComponent(AActor* Owner, UActorComponent* Component)
    {
        if (!IsValid(Component)) return;
        Owner->RemoveInstanceComponent(Component);
        Component->DestroyComponent();
        Component->SetFlags(RF_Transient);
        const FName Retired = MakeUniqueObjectName(GetTransientPackage(), Component->GetClass(), TEXT("RetiredSettlement"));
        Component->Rename(*Retired.ToString(),GetTransientPackage(),
            REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty | REN_SkipComponentRegWork);
    }
    void Dispose(AActor* Owner, TArray<TObjectPtr<UActorComponent>>& Components)
    {
        for (UActorComponent* Component : Components) DisposeComponent(Owner,Component);
        Components.Empty();
    }

    // A passenger may still have a furnished district with thousands of Chaos
    // bodies. Release them behind the shared crossing, in whole ISM batches.
    // Only the owning component lists survive, so damage callbacks and lifts
    // cannot find stale piece indices while a district is partially retired.
    void RetireDeparture(AActor* Owner, int32 System, TMap<int32,FVoyagerSettlementRecord>& Districts)
    {
        if (Districts.IsEmpty()) return;
        constexpr double SliceSeconds = .002;
        constexpr int32 MaxComponents = 48;
        const double Started = FPlatformTime::Seconds();
        int32 Removed = 0;
        for (auto It=Districts.CreateIterator(); It; ++It)
        {
            auto& City = It.Value();
            if (City.Buildings > 0)
            {
                auto Core = MoveTemp(City.Core);
                auto Details = MoveTemp(City.Details);
                City = FVoyagerSettlementRecord{};
                City.Core = MoveTemp(Core);
                City.Details = MoveTemp(Details);
            }
            while ((!City.Details.IsEmpty() || !City.Core.IsEmpty()) &&
                Removed < MaxComponents && FPlatformTime::Seconds()-Started < SliceSeconds)
            {
                auto& Remaining = City.Details.IsEmpty() ? City.Core : City.Details;
                DisposeComponent(Owner,Remaining.Pop(EAllowShrinking::No).Get());
                ++Removed;
            }
            if (!City.Details.IsEmpty() || !City.Core.IsEmpty()) break;
            It.RemoveCurrent();
            if (Removed >= MaxComponents || FPlatformTime::Seconds()-Started >= SliceSeconds) break;
        }
        if (FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosAudit")))
            UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY DEPARTURE system=%d removed=%d remaining_districts=%d slice_ms=%.3f"),
                System,Removed,Districts.Num(),(FPlatformTime::Seconds()-Started)*1000.);
    }
    UInstancedStaticMeshComponent* Instances(AActor* Owner, FVoyagerSettlementRecord& Record,
        bool bDetail, const FString& Name, const TCHAR* Shape, FVector Origin,
        FLinearColor Tint, bool bGlow = false, bool bArchitecture = false, bool bCollision = false,
        int32 SurfaceType = INDEX_NONE, bool bMovable = false)
    {
        auto* Mesh = NewObject<UInstancedStaticMeshComponent>(Owner,FName(Name));
        Mesh->SetNetAddressable();
        Owner->AddInstanceComponent(Mesh);
        Mesh->SetupAttachment(Owner->GetRootComponent());
        Mesh->SetRelativeLocation(Origin);
        const bool Asset=Shape[0]=='/';
        const FString Path=Asset?FString(Shape):FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"),Shape,Shape);
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,*Path));
        UMaterialInstanceDynamic* Material = nullptr;
        if (SurfaceType != INDEX_NONE)
            if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior")))
            {
                Material = UMaterialInstanceDynamic::Create(Base,Owner);
                Material->SetVectorParameterValue(TEXT("Tint"),Tint);
                Material->SetScalarParameterValue(TEXT("SurfaceType"),float(SurfaceType));
                Material->SetScalarParameterValue(TEXT("BumpStrength"),.10f);
            }
        if(!Material && bArchitecture)
            if(const auto* State=Owner->GetWorld()->GetGameState<AVoyagerState>();State&&State->SystemSeed==Voyager::HomeSystem)
                if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_AsterionConcrete.M_AsterionConcrete")))
                {Material=UMaterialInstanceDynamic::Create(Base,Owner);Material->SetVectorParameterValue(TEXT("Tint"),Tint);}
        if (!Material && bArchitecture)
            if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerArchitecture.M_VoyagerArchitecture")))
            {
                Material = UMaterialInstanceDynamic::Create(Base,Owner);
                Material->SetVectorParameterValue(TEXT("Tint"),Tint);
                Material->SetScalarParameterValue(TEXT("WindowGlow"),0.f);
            }
        if (!Material) Material = RiftVisual::Material(Owner,Tint,bGlow);
        if(!Asset)Mesh->SetMaterial(0,Material);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->SetCollisionEnabled(bCollision && Record.bCollisionActive && !bDetail ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        // Retained static collision must not keep the whole city in the orbital pass.
        if (bDetail) Mesh->SetCullDistances(48000,85000);
        else Mesh->SetCullDistances(250000,650000);
        Mesh->SetCastShadow(!bGlow);
        Mesh->SetMobility(bMovable ? EComponentMobility::Movable : EComponentMobility::Static);
        Mesh->RegisterComponent();
        (bDetail ? Record.Details : Record.Core).Add(Mesh);
        if (bCollision) Record.Colliders.Add(Mesh);
        return Mesh;
    }
    // Chaos creates or releases every body in an ISM together. Split large
    // colliders only between buildings so geometry, hit indices and damage
    // capture all use the same component. Share the original material.
    void NextBatch(AActor* Owner,FVoyagerSettlementRecord& City,UInstancedStaticMeshComponent*& Mesh,
                   int32 Building,bool Detail)
    {
        if(!Mesh || Mesh->GetInstanceCount()<CollisionBatchSize)return;
        FString Prefix=Mesh->GetName();
        const int32 Suffix=Prefix.Find(TEXT("_Batch"));
        if(Suffix!=INDEX_NONE)Prefix.LeftInline(Suffix);
        auto* Batch=NewObject<UInstancedStaticMeshComponent>(Owner,
            FName(*FString::Printf(TEXT("%s_Batch%d"),*Prefix,Building)));
        Batch->SetNetAddressable();
        Owner->AddInstanceComponent(Batch);
        Batch->SetupAttachment(Owner->GetRootComponent());
        Batch->SetRelativeTransform(Mesh->GetRelativeTransform());
        Batch->SetStaticMesh(Mesh->GetStaticMesh());
        Batch->SetMaterial(0,Mesh->GetMaterial(0));
        Batch->SetCollisionProfileName(TEXT("BlockAll"));
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetCullDistances(Mesh->InstanceStartCullDistance,Mesh->InstanceEndCullDistance);
        Batch->SetCastShadow(Mesh->CastShadow);
        Batch->SetVisibility(Mesh->GetVisibleFlag());
        Batch->SetMobility(Mesh->Mobility);
        Batch->ComponentTags=Mesh->ComponentTags;
        Batch->RegisterComponent();
        (Detail?City.Details:City.Core).Add(Batch);
        City.Colliders.Add(Batch);
        Mesh=Batch;
    }
    int32 Add(UInstancedStaticMeshComponent* Mesh, FVector WorldPosition, FVector DimensionsCm,
        FQuat Rotation = FQuat::Identity)
    {
        const FTransform Transform(Rotation,WorldPosition-Mesh->GetComponentLocation(),DimensionsCm/100.0);
        const int32 Instance=Mesh->AddInstance(Transform);
        if(CapturedCity&&CapturedCity->BuildingInfo.IsValidIndex(CapturedBuilding))
        {
            const auto& Building=CapturedCity->BuildingInfo[CapturedBuilding];
            FVoyagerBuildingPiece Piece;Piece.Mesh=Mesh;Piece.Instance=Instance;Piece.Building=CapturedBuilding;
            Piece.Original=Transform;Piece.Height=float(FVector::DotProduct(WorldPosition-Building.Floor,Building.Up));
            // The box's own reach along the building's up axis, from its oriented half extents.
            const FVector Half=DimensionsCm.GetAbs()*.5;
            Piece.HalfUp=float(FMath::Abs(FVector::DotProduct(Rotation.GetAxisX(),Building.Up))*Half.X+
                FMath::Abs(FVector::DotProduct(Rotation.GetAxisY(),Building.Up))*Half.Y+
                FMath::Abs(FVector::DotProduct(Rotation.GetAxisZ(),Building.Up))*Half.Z);
            Piece.bBreakable=Mesh->ComponentHasTag(BreakableTag);
            CapturedCity->Pieces.Add(Piece);
        }
        return Instance;
    }
    /** A flat box laid on sampled ground. Its plane passes through the ground at the
     * midpoints of all four edges instead of sitting tangent to the sphere at its centre,
     * so a block-long segment on a hillside follows the grade rather than floating off one
     * end and burying the other, and neighbours sharing an edge meet at the same height.
     * Across one block the terrain field is linear to well under a centimetre. */
    void GroundStrip(UInstancedStaticMeshComponent* Mesh, const FCityFrame& Frame,
        double X, double Y, double Length, double Width, double Height, bool bAlongY,
        double Thickness = 16)
    {
        const double SizeX = bAlongY ? Width : Length, SizeY = bAlongY ? Length : Width;
        const FVector West = Frame.Ground(X - SizeX * .5,Y), East = Frame.Ground(X + SizeX * .5,Y);
        const FVector South = Frame.Ground(X,Y - SizeY * .5), North = Frame.Ground(X,Y + SizeY * .5);
        const FVector Up = Frame.Direction(X,Y);
        FVector Normal = FVector::CrossProduct(East - West,North - South).GetSafeNormal();
        if (FVector::DotProduct(Normal,Up) < .7) Normal = Up;
        const FMatrix Basis = FRotationMatrix::MakeFromZX(Normal,East - West);
        Add(Mesh,(West + East + South + North) * .25 + Normal * Height,
            FVector(FMath::Abs(FVector::DotProduct(East - West,Basis.GetUnitAxis(EAxis::X))),
                FMath::Abs(FVector::DotProduct(North - South,Basis.GetUnitAxis(EAxis::Y))),Thickness),
            Basis.ToQuat());
    }
    UTextRenderComponent* Label(AActor* Owner, FVoyagerSettlementRecord& Record, const FString& Name,
        const FString& Message, FVector Position, FQuat Rotation, float Size, FColor Color)
    {
        auto* Text = NewObject<UTextRenderComponent>(Owner,FName(Name));
        Owner->AddInstanceComponent(Text);
        Text->SetupAttachment(Owner->GetRootComponent());
        Text->SetRelativeLocationAndRotation(Position,Rotation);
        Text->SetText(FText::FromString(Message));
        if(CapturedCity)Text->ComponentTags.Add(FName(*FString::Printf(TEXT("Building_%d"),CapturedBuilding)));
        Text->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
        Text->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
        Text->SetWorldSize(Size);
        Text->SetTextRenderColor(Color);
        Text->SetCastShadow(false);
        Text->SetCullDistance(14000.f);
        Text->SetMobility(EComponentMobility::Static);
        Text->RegisterComponent();
        Record.Details.Add(Text);
        return Text;
    }
    /** The heap of boxes a building's fallen storeys leave, in world space, the same on every
     * machine: seeded by the building and how much of it fell. Volume follows the walls and slabs
     * that came down, bulked as rubble.
     *
     * Every box is dropped on to what is already there (D-066): the top of the storeys still
     * standing, the foundation apron, the ground beyond it or boxes placed before it, sampled on a
     * height field over the heap. It rests on the highest of those under it, a little sunk in, so no
     * box stands on air, on a slope or on a partial ruin. Of three seeded places each box goes where
     * the heap is furthest below a mound's profile, which makes the heap highest in the middle.
     * Record is the building's damage: its openings hole the floors the heap would lie on. */
    void RubbleBoxes(int32 System,int32 Planet,int32 Site,int32 Building,const FVoyagerBuildingInfo& Info,int32 FallenFloors,
        const FVoyagerBuildingDamage* Record,TArray<FTransform>& Out)
    {
        const double PerimeterM=(Info.Width+Info.Depth)*2.0/100.0,AreaM2=Info.Width*Info.Depth/10000.0,StoreyM=Info.FloorHeight/100.0;
        const double VolumeM3=FallenFloors*(PerimeterM*StoreyM*.36+AreaM2*.24)*1.6;
        const int32 Count=FMath::Clamp(FMath::RoundToInt(VolumeM3/1.4),12,AVoyagerDestruction::RubbleMaxBoxes());
        const double Spill=FMath::Min(250.0+FallenFloors*60.0,800.0);
        const double HalfW=Info.Width*.5+Spill,HalfD=Info.Depth*.5+Spill;
        const double PileHeight=FMath::Min(90.0+FallenFloors*55.0,600.0);
        FVoyagerRuinGround Ground;
        Ground.Init(System,Planet,Info.Floor,Info.Rotation,Info.Width*.5,Info.Depth*.5,Info.FloorHeight,FMath::Max(0,Info.FloorCount-FallenFloors),Spill+300.0);
        // The height field. Boxes are at least 60 cm a side, and a 60 cm square however it is
        // turned covers a point of any grid finer than 42 cm, so every box has a cell under it.
        const double Cell=FMath::Max(40.0,FMath::Max(HalfW,HalfD)*2.0/256.0);
        const int32 NX=FMath::CeilToInt(2.0*HalfW/Cell)+1,NY=FMath::CeilToInt(2.0*HalfD/Cell)+1;
        TArray<double> Height;Height.SetNumUninitialized(NX*NY);
        // An opening through the floor the heap would lie on - a shot slab, a blasted foundation -
        // leaves a hole: what lies there is the storey floor below it, or under the ground floor
        // the ground itself. Glass openings are panes, not floors.
        TArray<lc::StructureBreach,TInlineAllocator<32>> Holes;
        if(Record)for(int32 Field=0;Field+lc::StructureBreachFields<=Record->Breaches.Num();Field+=lc::StructureBreachFields)
        {
            const lc::StructureBreach Breach=lc::UnpackBreach(&Record->Breaches[Field]);
            if(Breach.kind!=lc::BreachKind::Glass)Holes.Add(Breach);
        }
        auto Open=[&Holes](double X,double Y,double Z)
        {
            for(const lc::StructureBreach& Hole:Holes)
                if(FMath::Square(X-Hole.x)+FMath::Square(Y-Hole.y)+FMath::Square(Z-Hole.z)<FMath::Square(double(Hole.radius)))return true;
            return false;
        };
        for(int32 IX=0;IX<NX;++IX)for(int32 IY=0;IY<NY;++IY)
        {
            const double X=-HalfW+IX*Cell,Y=-HalfD+IY*Cell;double Z=Ground.Below(X,Y,1.e9);
            if(Ground.IsOnApron(X,Y))while(Open(X,Y,Z))
            {
                if(Z>.5){Z=FMath::Max(0.,Z-Info.FloorHeight);continue;}
                Z=FMath::Min(0.,Ground.Ground(X,Y));break;
            }
            Height[IX*NY+IY]=Z;
        }
        // A cell under a box's top face, and how far that face stands above the box's centre there.
        struct FTop{int32 Cell;double Rise;};
        TArray<FTop> Top,BestTop;
        FRandomStream Random(int32(Voyager::Hash(uint32(Voyager::PlanetSeed(System,Planet))^uint32(Site*7717+Building*104729+FallenFloors*31)^0x2b7e1516u)));
        for(int32 Index=0;Index<Count;++Index)
        {
            double BestRoom=-TNumericLimits<double>::Max(),BestZ=0,BestX=0,BestY=0;FVector BestSize(100.);FQuat BestTurn=FQuat::Identity;
            for(int32 Candidate=0;Candidate<3;++Candidate)
            {
                const double R=FMath::Sqrt(Random.FRand()),A=Random.FRandRange(0.f,float(UE_TWO_PI));
                const double X=R*HalfW*FMath::Cos(A),Y=R*HalfD*FMath::Sin(A);
                const FVector Size(Random.FRandRange(60.f,240.f),Random.FRandRange(60.f,240.f),Random.FRandRange(40.f,140.f));
                const float Yaw=Random.FRandRange(0.f,360.f),Pitch=Random.FRandRange(-10.f,10.f),Roll=Random.FRandRange(-10.f,10.f);
                const FQuat Turn=FQuat(FVector::UpVector,FMath::DegreesToRadians(Yaw))*FRotator(Pitch,0.f,Roll).Quaternion();
                const FVector N=Turn.GetAxisZ(),AX=Turn.GetAxisX(),AY=Turn.GetAxisY();
                // Where a cell centre falls on the bottom (Side -1) or top (+1) face, in that face's
                // own coordinates: a tilted box's faces sit to either side of its centre.
                const double Det=AX.X*AY.Y-AY.X*AX.Y;
                auto OnFace=[&](double QX,double QY,double Side,double& Along,double& Across)
                {
                    const double FX=QX-(X+N.X*Size.Z*.5*Side),FY=QY-(Y+N.Y*Size.Z*.5*Side);
                    Along=(FX*AY.Y-FY*AY.X)/Det;Across=(AX.X*FY-AX.Y*FX)/Det;
                    return FMath::Abs(Along)<=Size.X*.5&&FMath::Abs(Across)<=Size.Y*.5;
                };
                const double ExtX=FMath::Abs(AX.X)*Size.X*.5+FMath::Abs(AY.X)*Size.Y*.5+FMath::Abs(N.X)*Size.Z*.5;
                const double ExtY=FMath::Abs(AX.Y)*Size.X*.5+FMath::Abs(AY.Y)*Size.Y*.5+FMath::Abs(N.Y)*Size.Z*.5;
                const int32 I0=FMath::Max(0,FMath::FloorToInt((X-ExtX+HalfW)/Cell)),I1=FMath::Min(NX-1,FMath::CeilToInt((X+ExtX+HalfW)/Cell));
                const int32 J0=FMath::Max(0,FMath::FloorToInt((Y-ExtY+HalfD)/Cell)),J1=FMath::Min(NY-1,FMath::CeilToInt((Y+ExtY+HalfD)/Cell));
                // The lowest centre height at which its underside clears every cell under it, and
                // the cells its top face will cover.
                Top.Reset();double Need=-TNumericLimits<double>::Max();
                for(int32 IX=I0;IX<=I1;++IX)for(int32 IY=J0;IY<=J1;++IY)
                {
                    const double QX=-HalfW+IX*Cell,QY=-HalfD+IY*Cell;double Along=0,Across=0;
                    if(OnFace(QX,QY,-1.,Along,Across))Need=FMath::Max(Need,Height[IX*NY+IY]+N.Z*Size.Z*.5-AX.Z*Along-AY.Z*Across);
                    if(OnFace(QX,QY,1.,Along,Across))Top.Add({IX*NY+IY,N.Z*Size.Z*.5+AX.Z*Along+AY.Z*Across});
                }
                if(Need<=-TNumericLimits<double>::Max())
                {
                    // Too small to cover a cell centre: it stands on the cell its centre is in.
                    const int32 IX=FMath::Clamp(FMath::RoundToInt((X+HalfW)/Cell),0,NX-1),IY=FMath::Clamp(FMath::RoundToInt((Y+HalfD)/Cell),0,NY-1);
                    Need=Height[IX*NY+IY]+Size.Z*.5;Top.Reset();Top.Add({IX*NY+IY,Size.Z*.5});
                }
                const double Room=PileHeight*(1.0-R*R)+Ground.Below(X,Y,1.e9)-(Need-Size.Z*.5);
                if(Room<=BestRoom)continue;
                BestRoom=Room;BestZ=Need;BestX=X;BestY=Y;BestSize=Size;BestTurn=Turn;BestTop=Top;
            }
            // Settled a little into what it lies on, then the heap is higher under its top face.
            const double Z=BestZ-FMath::Min(12.0,BestSize.Z*.12);
            for(const FTop& T:BestTop)Height[T.Cell]=FMath::Max(Height[T.Cell],Z+T.Rise);
            Out.Add(FTransform(Info.Rotation*BestTurn,Info.Floor+Info.Rotation.RotateVector(FVector(BestX,BestY,Z)),BestSize/100.0));
        }
    }
}

AVoyagerSettlement::AVoyagerSettlement()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetReplicateMovement(false);
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("SettlementRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}
void AVoyagerSettlement::BeginPlay()
{
    Super::BeginPlay();
    // Doors animate every rendered frame; a dedicated server draws nothing and keeps the
    // original quarter-second streaming cadence.
    if (GetNetMode() == NM_DedicatedServer) SetActorTickInterval(.25f);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if (State && State->bWormholeTransit) BuiltSystem=State->SystemSeed;
    else Refresh();
}
void AVoyagerSettlement::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (const auto* State=GetWorld()->GetGameState<AVoyagerState>())
    {
        // Also catch late replicas which missed transit. Their local pawn may
        // still be on the old surface when the new orbital seed first arrives.
        const bool OrbitalArrival = BuiltSystem!=INDEX_NONE && BuiltSystem!=State->SystemSeed && State->Mode==1;
        if (State->bWormholeTransit || OrbitalArrival)
        {
            if (GetActorTickInterval()>0.f) SetActorTickInterval(0.f);
            RetireDeparture(this,BuiltSystem,Cities);
            if (OrbitalArrival && Cities.IsEmpty())
            {
                if(GetNetMode()==NM_DedicatedServer)SetActorTickInterval(.25f);
                BuiltSystem=State->SystemSeed;
                SlowUpdateIn=.25f;
            }
            return;
        }
    }
    SlowUpdateIn -= DeltaSeconds;
    if (SlowUpdateIn <= 0)
    {
        SlowUpdateIn = .25f;
        Refresh(); ApplyDestruction(); PresentRubble(GetWorld()->GetTimeSeconds()); UpdateInteriorLights(); SelectActiveDoors();
    }
    // A single shared budget for all approaching districts. Dedicated servers
    // use the synchronous path in Refresh because they can tick at 4 Hz.
    if (GetNetMode() != NM_DedicatedServer)
        for (auto& Pair : Cities)
            if (StreamCollision(Pair.Value,false)) break;
    AnimateDoors(DeltaSeconds);
    // Deferred fragment rebuilds: 2 ms a frame. A dedicated server's collision decides traces and
    // movement, so it ticks every frame with a larger slice until the queue is empty.
    const bool bDedicated = GetNetMode() == NM_DedicatedServer;
    ProcessPendingRebuilds(bDedicated ? 4.0 : 2.0);
    if (bDedicated)
    {
        const float Interval = PendingRebuildCount() > 0 ? 0.f : .25f;
        if (GetActorTickInterval() != Interval) SetActorTickInterval(Interval);
    }
}
void AVoyagerSettlement::EndPlay(const EEndPlayReason::Type Reason) { ClearAll(); Super::EndPlay(Reason); }

bool AVoyagerSettlement::ResolveBuildingHit(const FHitResult& Hit,int32& System,int32& Planet,int32& Site,int32& Building) const
{
    const auto* Mesh=Cast<UInstancedStaticMeshComponent>(Hit.GetComponent());
    if(!Mesh||Hit.Item==INDEX_NONE)return false;
    for(const auto& Pair:Cities)for(const auto& Fragments:Pair.Value.FragmentMeshes)
        if(Fragments.Mesh.Get()==Mesh&&Pair.Value.BuildingInfo.IsValidIndex(Fragments.Building))
        {System=BuiltSystem;Planet=Voyager::CityPlanet(BuiltSystem,Pair.Key);Site=Voyager::CitySite(BuiltSystem,Pair.Key);Building=Fragments.Building;return true;}
    for(const auto& Pair:Cities)for(const auto& Piece:Pair.Value.Pieces)
        if(Piece.Mesh.Get()==Mesh&&Piece.Instance==Hit.Item&&!Piece.bHidden)
        {System=BuiltSystem;Planet=Voyager::CityPlanet(BuiltSystem,Pair.Key);Site=Voyager::CitySite(BuiltSystem,Pair.Key);Building=Piece.Building;return true;}
    return false;
}
uint8 AVoyagerSettlement::ResolveHomeUse(const FHitResult& Hit,const FVector& Feet,int32& Site,int32& Building,int32& Apartment,uint8& Place) const
{
    if(BuiltSystem!=Voyager::HomeSystem || Hit.Item<0 || Hit.GetActor()!=this)return 0;
    for(const auto& Pair:Cities)
    {
        const auto& City=Pair.Value;
        const auto* Items=City.HomeUses.Find(Hit.GetComponent());
        const auto* Use=Items?Items->Find(Hit.Item):nullptr;
        if(!Use||!City.Pieces.IsValidIndex(Use->Piece))continue;
        const auto& Piece=City.Pieces[Use->Piece];
        if(Piece.bHidden||Piece.bCollapsed||!City.BuildingInfo.IsValidIndex(Piece.Building))return 0;
        const auto& B=City.BuildingInfo[Piece.Building];
        const FVector Local=B.Rotation.UnrotateVector(Feet-B.Floor);
        if(FMath::FloorToInt(Local.Z/B.FloorHeight)!=Use->Apartment/8||
            VoyagerResidential::UnitAt(B.Width,B.Depth,Local)!=Use->Apartment%8)return 0;
        Site=Pair.Key;Building=Piece.Building;Apartment=Use->Apartment;Place=Use->Place;
        return Use->Kind;
    }
    return 0;
}
int32 AVoyagerSettlement::VisiblePieceCount(int32 Planet,int32 Site,int32 Building) const
{
    int32 Count=0;
    if(const auto* City=Cities.Find(Planet*SitesPerPlanet+Site))
        for(const auto& Piece:City->Pieces)if(Piece.Building==Building&&Piece.Mesh.IsValid()&&!Piece.bHidden)++Count;
    return Count;
}
int32 AVoyagerSettlement::FragmentCount(int32 Planet,int32 Site,int32 Building) const
{
    int32 Count=0;
    if(const auto* City=Cities.Find(Planet*SitesPerPlanet+Site))
        for(const auto& Pair:City->Fragments)
            if(City->Pieces.IsValidIndex(Pair.Key)&&City->Pieces[Pair.Key].Building==Building&&Pair.Value.Mesh.IsValid())Count+=Pair.Value.Visible;
    return Count;
}
bool AVoyagerSettlement::GetBuildingSurfaces(int32 System,int32 Planet,int32 Site,int32 Index,FLinearColor& Wall,FLinearColor& Slab)
{
    if(Planet<0||Planet>=Voyager::PlanetCount||Site<0||Site>=Voyager::CitySiteCount(System,Planet)||Index<0||Index>=BuildingCount())return false;
    FBuilding B;if(!SinglePlot(System,Planet,Site,Index,B))return false;
    // A fallen slab shows its concrete body, not the dark tiled finish of the room above it.
    Wall=WallFinishColour(B.WallFinish);Slab=FLinearColor(.52f,.52f,.49f);
    return true;
}
namespace
{
    /** Hides an instance without changing any instance index. At a near-zero scale the engine
     * releases the instance's collision body (and recreates it when shown), which costs a fraction
     * of moving the body away and rebuilding its shape at a tiny scale. The instance stays in place,
     * so the component's bounds do not stretch underground. */
    FTransform HiddenInstance(const FTransform& Relative)
    {
        FTransform Transform=Relative;Transform.SetScale3D(FVector(1.e-6));
        return Transform;
    }
    // Instance edits mark only the changed render instances dirty; no call here rebuilds a
    // component's whole scene proxy, which for a city-wide wall component costs far more.
    void HideFragments(FVoyagerPieceFragments& Fragments)
    {
        auto* Mesh=Fragments.Mesh.Get();if(!Mesh||Fragments.Visible<=0){Fragments.Visible=0;return;}
        // Contiguous slot runs move in one batched call each.
        TArray<int32,TInlineAllocator<64>> Slots(Fragments.Slots.GetData(),Fragments.Visible);Slots.Sort();
        const FTransform Hidden=HiddenInstance(FTransform::Identity);
        for(int32 Start=0;Start<Slots.Num();)
        {
            int32 Run=1;while(Start+Run<Slots.Num()&&Slots[Start+Run]==Slots[Start]+Run)++Run;
            Mesh->BatchUpdateInstancesTransform(Slots[Start],Run,Hidden,false,false,true);
            Start+=Run;
        }
        Fragments.Visible=0;
    }
    uint32 DamageKey(const FVoyagerBuildingDamage* Record,int32 Standing)
    {
        if(!Record)return 0;
        uint32 Key=FCrc::MemCrc32(Record->Breaches.GetData(),int32(Record->Breaches.Num()*sizeof(uint16)),uint32(Standing)*2654435761u^Record->BrokenGlassFloors);
        return Key|1u;
    }
    /** Two-sided cell jitter keeps an opening's rim ragged, identically on every machine. */
    double RimJitter(uint32 Seed,int32 A,int32 C)
    {
        return .80+.32*double(Voyager::Hash(Seed^uint32(A)*73856093u^uint32(C)*19349663u))/double(MAX_uint32);
    }
    /** Storeys -1 to 22 as bucket indices; openings and pieces are matched bucket by bucket. */
    constexpr int32 BreachLevelBuckets=VoyagerCityPlan::MaxStoreys+6;
    int32 LevelBucket(double Height,double FloorHeight)
    {
        return FMath::Clamp(FMath::FloorToInt(Height/FMath::Max(FloorHeight,1.0)),-1,BreachLevelBuckets-2)+1;
    }
    void SourceAppearance(const UInstancedStaticMeshComponent* Source,FLinearColor& Tint,uint8& Surface)
    {
        Tint=FLinearColor(.35f,.34f,.31f);Surface=255;
        if(const auto* Material=Cast<UMaterialInstanceDynamic>(Source->GetMaterial(0)))
        {
            FLinearColor Value;float Type=0;
            if(Material->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Tint")),Value))Tint=Value;
            if(Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("SurfaceType")),Type))Surface=uint8(FMath::Clamp(FMath::RoundToInt(Type),0,254));
        }
    }
}
void AVoyagerSettlement::ApplyDestruction(FVoyagerChunkRequest* Request)
{
    const auto* Damage=AVoyagerDestruction::Find(GetWorld());if(!Damage)return;
    static const FName GlassTag(TEXT("VoyagerGlass"));
    PresentStats=FPresentStats();
    for(auto& Pair:Cities)
    {
        auto& City=Pair.Value;if(!City.Buildings||City.DamageRevision==Damage->Revision())continue;
        const int32 Planet=Voyager::CityPlanet(BuiltSystem,Pair.Key),Site=Voyager::CitySite(BuiltSystem,Pair.Key),Count=City.BuildingInfo.Num();
        // One record lookup per building. Standing floors, glass and openings all feed the damage
        // key, so only buildings whose key changed need their pieces visited at all.
        TArray<const FVoyagerBuildingDamage*,TInlineAllocator<64>> Records;TArray<int32,TInlineAllocator<64>> Standing;
        TArray<uint32,TInlineAllocator<64>> Keys;TArray<int32,TInlineAllocator<64>> Changed;
        Records.SetNum(Count);Standing.SetNum(Count);Keys.SetNum(Count);City.PresentedDamage.SetNumZeroed(Count);
        for(int32 Building=0;Building<Count;++Building)
        {
            Records[Building]=Damage->FindDamage(BuiltSystem,Planet,Site,Building);
            Standing[Building]=AVoyagerDestruction::SurvivingFloors(Records[Building],City.BuildingInfo[Building].FloorCount);
            Keys[Building]=DamageKey(Records[Building],Standing[Building]);
            if(Keys[Building]!=City.PresentedDamage[Building])Changed.Add(Building);
        }
        if(Changed.IsEmpty()){City.DamageRevision=Damage->Revision();continue;}
        if(City.BuildingPiecesFor!=City.Pieces.Num())
        {
            City.BuildingPieces.SetNum(Count);for(auto& List:City.BuildingPieces)List.Reset();
            for(int32 Index=0;Index<City.Pieces.Num();++Index)
                if(City.BuildingPieces.IsValidIndex(City.Pieces[Index].Building))City.BuildingPieces[City.Pieces[Index].Building].Add(Index);
            City.BuildingPiecesFor=City.Pieces.Num();
        }
        const double LoopStarted=FPlatformTime::Seconds();
        for(const int32 Building:Changed)for(const int32 Index:City.BuildingPieces[Building])
        {
            auto& Piece=City.Pieces[Index];
            const auto* Mesh=Piece.Mesh.Get();if(!Mesh)continue;
            const auto& Info=City.BuildingInfo[Building];
            const auto* State=Records[Building];const int32 Floors=Standing[Building];
            const int32 Level=FMath::Clamp(FMath::FloorToInt(Piece.Height/Info.FloorHeight),0,31);
            // A ruin keeps the ceiling slab of its highest standing storey, so what survives is
            // a closed floor instead of a room open to the sky, and loses everything whose own
            // extent reaches above that slab. Judging by extent rather than by centre height is
            // what stops a piece that straddles the line being left hanging over the ruin.
            const double Cap=Floors*Info.FloorHeight+RuinCapBandCm;
            Piece.bCollapsed=(Floors<Info.FloorCount&&Piece.Height>20&&
                    double(Piece.Height)+Piece.HalfUp>Cap)||
                (State&&State->BrokenGlassFloors&&Mesh->ComponentHasTag(GlassTag)&&(State->BrokenGlassFloors&(1u<<Level)));
        }
        PresentStats.PieceLoopMs+=(FPlatformTime::Seconds()-LoopStarted)*1000.0;
        const double BreachStarted=FPlatformTime::Seconds();
        const double Now=GetWorld()->GetTimeSeconds();
        // The first pass after a build records every building's standing storeys, so damage that
        // was already there counts as old and only a later fall counts as fresh.
        if(City.PresentedStanding.Num()!=Count){City.PresentedStanding.SetNum(Count);for(int32 Building=0;Building<Count;++Building)City.PresentedStanding[Building]=Standing[Building];}
        for(const int32 Building:Changed)
        {
            PresentBreaches(City,Pair.Key,Building,Records[Building],Request);
            City.PresentedDamage[Building]=Keys[Building];++PresentStats.Buildings;
            // A storey that fell just now leaves rubble once its sections have landed; one that
            // was already down when this city was built, or restored, leaves it at once.
            const int32 Fallen=City.BuildingInfo[Building].FloorCount-Standing[Building];
            const int32 Previous=City.PresentedStanding[Building];
            FVoyagerRubblePile* Pile=City.Rubble.Find(Building);
            if(!Pile&&Fallen>0)Pile=&City.Rubble.Add(Building);
            if(Pile&&Pile->Wanted!=Fallen)
            {
                // The old heap lay on storeys that have just fallen from under it, or covers storeys a
                // restore stood back up (D-066). It goes now, not when the new one is due; a fresh
                // fall's sections stand in for it while they land.
                if(auto* Mesh=City.RubbleMesh.Get();Mesh&&!Pile->Instances.IsEmpty())
                {
                    const FTransform Hidden=HiddenInstance(FTransform::Identity);
                    for(const int32 Instance:Pile->Instances)Mesh->UpdateInstanceTransform(Instance,Hidden,false,false,true);
                    Mesh->MarkRenderStateDirty();Pile->Instances.Reset();
                }
                Pile->Wanted=Fallen;Pile->FallenFloors=0;
                Pile->Due=Previous>Standing[Building]?Now+AVoyagerDestruction::RubbleDelaySeconds():Now;
            }
            City.PresentedStanding[Building]=Standing[Building];
        }
        PresentStats.BreachMs+=(FPlatformTime::Seconds()-BreachStarted)*1000.0;
        const double HideStarted=FPlatformTime::Seconds();
        for(const int32 Building:Changed)for(const int32 Index:City.BuildingPieces[Building])
        {
            auto& Piece=City.Pieces[Index];
            auto* Mesh=Piece.Mesh.Get();if(!Mesh)continue;
            const bool Hidden=Piece.bCollapsed||Piece.bFragmented;
            if(Hidden==Piece.bHidden)continue;
            // Keep instance IDs stable for replicated damage and hit resolution.
            // Removed sections shrink away and give up their collision bodies.
            const FTransform Transform=Hidden?HiddenInstance(Piece.Original):Piece.Original;
            Mesh->UpdateInstanceTransform(Piece.Instance,Transform,false,false,true);Piece.bHidden=Hidden;
        }
        PresentStats.PieceLoopMs+=(FPlatformTime::Seconds()-HideStarted)*1000.0;
        for(UActorComponent* Component:City.Details)if(auto* Label=Cast<UTextRenderComponent>(Component))
            for(const FName& Tag:Label->ComponentTags)
            {
                int32 Building=INDEX_NONE;const FString Text=Tag.ToString();
                if(!Text.StartsWith(TEXT("Building_"))||!LexTryParseString(Building,*Text.RightChop(9))||!City.BuildingInfo.IsValidIndex(Building))continue;
                const auto& Info=City.BuildingInfo[Building];
                Label->SetVisibility(Standing[Building]>0&&FVector::DotProduct(Label->GetComponentLocation()-Info.Floor,Info.Up)<Standing[Building]*Info.FloorHeight);
                break;
            }
        City.DamageRevision=Damage->Revision();
    }
    if(Request&&Request->Chunks.Num()>Request->Budget)
    {
        // The largest loose pieces carry the impact; the rest leave only dust.
        Request->Chunks.StableSort([](const FVoyagerFragmentChunk& A,const FVoyagerFragmentChunk& B){return A.Weight>B.Weight;});
        Request->Chunks.SetNum(FMath::Max(0,Request->Budget));
    }
}
namespace
{
    /** Cell grids are coarsened until a broken piece needs at most this many boxes. */
    constexpr int32 MaxFragmentBoxes=48;
    /** Rebuilds beyond the fresh opening wait for later frames (CLAUDE.md: amortised mesh apply). */
    constexpr double ImmediateRebuildMs=2.0,FreshOpeningReachCm=150.0;
    /** Pieces within reach of a fresh opening's core skip the budget. A merged or widened opening can
     * span metres and touch dozens of pieces, so only its core counts; the rest waits its turn. */
    constexpr double FreshOpeningCoreCm=60.0;

    double BoxDistance(const FVoyagerBreakablePiece& Box,const FVector& Point)
    {
        const FVector Local=Box.Rotation.UnrotateVector(Point-Box.Centre);
        return FVector(FMath::Max(0.,FMath::Abs(Local.X)-Box.Half.X),FMath::Max(0.,FMath::Abs(Local.Y)-Box.Half.Y),FMath::Max(0.,FMath::Abs(Local.Z)-Box.Half.Z)).Size();
    }
    /** A building's openings in world space, bucketed by storey so each piece tests only the
     * openings near its height. */
    struct FBreachIndex
    {
        TArray<FVoyagerBreachView,TInlineAllocator<64>> Breaches;
        TArray<int32,TInlineAllocator<64>> FirstBucket;
        TArray<TArray<int32,TInlineAllocator<8>>,TInlineAllocator<BreachLevelBuckets>> Buckets;
        void Build(const FVoyagerBuildingInfo& Info,const FVoyagerBuildingDamage* Record)
        {
            Breaches.Reset();FirstBucket.Reset();Buckets.SetNum(BreachLevelBuckets);for(auto& Bucket:Buckets)Bucket.Reset();
            if(!Record)return;
            for(int32 Field=0;Field+lc::StructureBreachFields<=Record->Breaches.Num();Field+=lc::StructureBreachFields)
            {
                const lc::StructureBreach Breach=lc::UnpackBreach(&Record->Breaches[Field]);
                const int32 Index=Breaches.Num();
                FVoyagerBreachView& View=Breaches.AddDefaulted_GetRef();
                View.Centre=Info.Floor+Info.Rotation.RotateVector(FVector(Breach.x,Breach.y,Breach.z));
                View.Radius=Breach.radius;View.bGlass=Breach.kind==lc::BreachKind::Glass;
                // Content only: a merge compacts the record, and shifted slots must not rebuild
                // every piece that touches an unchanged opening.
                View.Hash=FCrc::MemCrc32(&Record->Breaches[Field],int32(lc::StructureBreachFields*sizeof(uint16)),0x9E3779B9u);
                const int32 Lo=LevelBucket(double(Breach.z)-Breach.radius,Info.FloorHeight),Hi=LevelBucket(double(Breach.z)+Breach.radius,Info.FloorHeight);
                FirstBucket.Add(Lo);for(int32 Bucket=Lo;Bucket<=Hi;++Bucket)Buckets[Bucket].Add(Index);
            }
        }
        /** Openings touching the piece, in record order, and their combined signature (0: none). */
        uint32 Touching(const FVoyagerBreakablePiece& Box,TArray<int32,TInlineAllocator<16>>& Out) const
        {
            Out.Reset();
            for(int32 Bucket=Box.LevelLo;Bucket<=Box.LevelHi;++Bucket)
                for(const int32 Index:Buckets[Bucket])
                {
                    // Each opening is tested once, in the first storey it shares with the piece.
                    if(FMath::Max(FirstBucket[Index],Box.LevelLo)!=Bucket)continue;
                    const FVoyagerBreachView& Breach=Breaches[Index];
                    if((Breach.bGlass&&!Box.bGlass)||FVector::DistSquared(Breach.Centre,Box.Centre)>FMath::Square(Breach.Radius+Box.Bound))continue;
                    if(BoxDistance(Box,Breach.Centre)<Breach.Radius)Out.Add(Index);
                }
            Out.Sort();
            uint32 Signature=0;
            for(const int32 Index:Out)Signature=HashCombineFast(Signature,Breaches[Index].Hash)|1u;
            return Signature;
        }
    };
    /** Lists and measures one building's breakable pieces on its first damage, from the
     * per-building piece index, so the first shot in a city does not pay for its other buildings. */
    void MeasureBreakables(FVoyagerSettlementRecord& City,int32 Building)
    {
        if(City.BreakableFor!=City.Pieces.Num())
        {
            City.BreakablePieces.SetNum(City.BuildingInfo.Num());
            for(auto& List:City.BreakablePieces)List.Reset();
            City.BreakableBuilt.Init(false,City.BuildingInfo.Num());
            City.BreakableFor=City.Pieces.Num();
            // Queued rebuilds refer to list positions that no longer exist.
            City.PendingRebuilds.Reset();City.PendingKeys.Reset();City.PendingCursor=0;
        }
        if(!City.BreakablePieces.IsValidIndex(Building)||!City.BuildingPieces.IsValidIndex(Building)||City.BreakableBuilt[Building])return;
        City.BreakableBuilt[Building]=true;
        for(const int32 Index:City.BuildingPieces[Building])if(City.Pieces[Index].bBreakable)City.BreakablePieces[Building].AddDefaulted_GetRef().Piece=Index;
        const FVoyagerBuildingInfo& Info=City.BuildingInfo[Building];
        // A building's thousand pieces come from a few dozen components: read each component once.
        static const FName GlassTag(TEXT("VoyagerGlass")),CubeName(TEXT("Cube"));
        struct FSourceTraits{const UInstancedStaticMeshComponent* Source=nullptr;FTransform World;bool bGlass=false,bSplittable=false;};
        TArray<FSourceTraits,TInlineAllocator<48>> Sources;
        for(FVoyagerBreakablePiece& Box:City.BreakablePieces[Building])
        {
            const FVoyagerBuildingPiece& Piece=City.Pieces[Box.Piece];const auto* Source=Piece.Mesh.Get();
            if(!Source){Box.Bound=UE_SMALL_NUMBER;Box.bSplit=false;continue;}
            FSourceTraits* Traits=Sources.FindByPredicate([Source](const FSourceTraits& T){return T.Source==Source;});
            if(!Traits)
            {
                Traits=&Sources.AddDefaulted_GetRef();Traits->Source=Source;Traits->World=Source->GetComponentTransform();
                Traits->bGlass=Source->ComponentHasTag(GlassTag);
                // Door leaves animate, and a cell grid cannot follow a cylinder.
                const UStaticMesh* Shape=Source->GetStaticMesh();
                Traits->bSplittable=Shape&&Shape->GetFName()==CubeName&&Source->Mobility!=EComponentMobility::Movable;
            }
            const FTransform World=Piece.Original*Traits->World;
            Box.Centre=World.GetLocation();Box.Rotation=World.GetRotation();
            Box.Half=World.GetScale3D().GetAbs()*50.0;Box.Bound=FMath::Max(Box.Half.Size(),UE_SMALL_NUMBER);
            Box.LevelLo=LevelBucket(Piece.Height-Box.Bound,Info.FloorHeight);Box.LevelHi=LevelBucket(Piece.Height+Box.Bound,Info.FloorHeight);
            Box.bGlass=Traits->bGlass;
            // A hand-sized box breaks whole.
            Box.bSplit=Traits->bSplittable&&Box.Half.GetMax()*2.0>150.0;
        }
    }
}
void AVoyagerSettlement::ProcessPendingRebuilds(double BudgetMs)
{
    const auto* Damage=AVoyagerDestruction::Find(GetWorld());if(!Damage)return;
    const double Started=FPlatformTime::Seconds();
    for(auto& Pair:Cities)
    {
        FVoyagerSettlementRecord& City=Pair.Value;
        if(City.PendingCursor>=City.PendingRebuilds.Num()){City.PendingRebuilds.Reset();City.PendingKeys.Reset();City.PendingCursor=0;continue;}
        FBreachIndex Index;int32 IndexedBuilding=INDEX_NONE;
        TArray<int32,TInlineAllocator<16>> Touching;TArray<FVoyagerBreachView,TInlineAllocator<16>> Near;
        while(City.PendingCursor<City.PendingRebuilds.Num()&&(FPlatformTime::Seconds()-Started)*1000.0<BudgetMs)
        {
            const FIntPoint Job=City.PendingRebuilds[City.PendingCursor++];
            City.PendingKeys.Remove((int64(Job.X)<<32)|uint32(Job.Y));
            if(!City.BreakablePieces.IsValidIndex(Job.X)||!City.BreakablePieces[Job.X].IsValidIndex(Job.Y))continue;
            const FVoyagerBreakablePiece& Box=City.BreakablePieces[Job.X][Job.Y];
            FVoyagerBuildingPiece& Piece=City.Pieces[Box.Piece];
            // Collapse, whole-piece breaks and cleared openings are presented at once; a queued
            // job only redraws the solid remainder of a piece that is still broken.
            if(!Box.bSplit||Piece.bCollapsed||!Piece.Mesh.IsValid())continue;
            if(IndexedBuilding!=Job.X)
            {
                Index.Build(City.BuildingInfo[Job.X],Damage->FindDamage(BuiltSystem,Voyager::CityPlanet(BuiltSystem,Pair.Key),Voyager::CitySite(BuiltSystem,Pair.Key),Job.X));
                IndexedBuilding=Job.X;
            }
            const uint32 Signature=Index.Touching(Box,Touching);
            const FVoyagerPieceFragments* Existing=City.Fragments.Find(Box.Piece);
            if(Signature==0||(Existing&&Existing->Signature==Signature&&Existing->Mesh.IsValid()))continue;
            Near.Reset();for(const int32 Opening:Touching)Near.Add(Index.Breaches[Opening]);
            RebuildFragments(City,Box,Near,Signature,nullptr);
            if(!Piece.bHidden)
            {
                Piece.Mesh->UpdateInstanceTransform(Piece.Instance,HiddenInstance(Piece.Original),false,false,true);
                Piece.bHidden=true;Piece.bFragmented=true;
            }
        }
    }
}
void AVoyagerSettlement::PresentBreaches(FVoyagerSettlementRecord& City,int32 CityKey,int32 Building,const FVoyagerBuildingDamage* Record,
    FVoyagerChunkRequest* Request)
{
    if(!City.BuildingInfo.IsValidIndex(Building))return;
    const double MeasureStarted=FPlatformTime::Seconds();
    MeasureBreakables(City,Building);
    PresentStats.MeasureMs+=(FPlatformTime::Seconds()-MeasureStarted)*1000.0;
    const FVoyagerBuildingInfo& Info=City.BuildingInfo[Building];
    FBreachIndex Index;Index.Build(Info,Record);
    const TArray<FVoyagerBreachView,TInlineAllocator<64>>& Breaches=Index.Breaches;
    // Openings not presented last time: the fresh damage, and anything a merge produced.
    City.PresentedOpenings.SetNum(City.BuildingInfo.Num());
    TSet<uint32> Previous(City.PresentedOpenings[Building]);
    TArray<uint32> Current;Current.Reserve(Breaches.Num());
    TBitArray<> Fresh(false,Breaches.Num());
    for(int32 Opening=0;Opening<Breaches.Num();++Opening){Current.Add(Breaches[Opening].Hash);Fresh[Opening]=!Previous.Contains(Breaches[Opening].Hash);}
    City.PresentedOpenings[Building]=MoveTemp(Current);
    const bool bRequested=Request&&Request->CityKey==CityKey&&Request->Building==Building;
    struct FCandidate{int32 Box;uint32 Signature;double Priority;};
    TArray<FCandidate> Candidates;
    TArray<int32,TInlineAllocator<16>> Touching;TArray<FVoyagerBreachView,TInlineAllocator<16>> Near;
    for(int32 BoxIndex=0;BoxIndex<City.BreakablePieces[Building].Num();++BoxIndex)
    {
        const FVoyagerBreakablePiece& Box=City.BreakablePieces[Building][BoxIndex];
        auto& Piece=City.Pieces[Box.Piece];
        const auto* Source=Piece.Mesh.Get();if(!Source)continue;
        ++PresentStats.PiecesTested;
        const uint32 Signature=Piece.bCollapsed?0:Index.Touching(Box,Touching);
        auto* Existing=City.Fragments.Find(Box.Piece);
        if(Signature==0)
        {
            if(Existing)
            {
                const double ClearStarted=FPlatformTime::Seconds();PresentStats.FragmentsCleared+=Existing->Visible;
                HideFragments(*Existing);City.Fragments.Remove(Box.Piece);
                PresentStats.ClearMs+=(FPlatformTime::Seconds()-ClearStarted)*1000.0;
            }
            Piece.bFragmented=false;continue;
        }
        if(!Box.bSplit)
        {
            // A piece breaking whole goes with its collision; fresh damage throws it as a body.
            if(bRequested&&!Piece.bFragmented)
            {
                FLinearColor Tint;uint8 Surface=255;SourceAppearance(Source,Tint,Surface);
                FVector Scale=Box.Half*.018;
                if(Box.bGlass)
                {
                    // Glass leaves as a pane-thick shard, not a slab of glass.
                    int32 Thin=0;if(Box.Half.Y<Box.Half[Thin])Thin=1;if(Box.Half.Z<Box.Half[Thin])Thin=2;
                    Scale=FVector(FMath::Min(Scale.X,.3),FMath::Min(Scale.Y,.3),FMath::Min(Scale.Z,.3));Scale[Thin]=.012;
                }
                const double Kg=Scale.X*Scale.Y*Scale.Z*(Box.bGlass?2500.0:2300.0);
                if(Kg>=(Box.bGlass?.05:8.0))
                {
                    FVoyagerFragmentChunk& Out=Request->Chunks.AddDefaulted_GetRef();
                    Out.World=FTransform(Box.Rotation,Box.Centre,Scale);Out.Tint=Tint;Out.bGlass=Box.bGlass;
                    Out.SurfaceType=Box.bGlass?255:Surface;Out.Weight=Kg;
                    Out.Direction=(Box.Centre-Breaches[Touching[0]].Centre).GetSafeNormal(UE_SMALL_NUMBER,Info.Up);
                }
            }
            Piece.bFragmented=true;continue;
        }
        if(Existing&&Existing->Signature==Signature&&Existing->Mesh.IsValid()){Piece.bFragmented=true;continue;}
        // Rank by closeness to openings this record did not have before, from replicated data only,
        // so every machine rebuilds the same pieces first. A merged opening can span metres; only
        // its core counts as the fresh damage, so pieces along a distant rim may wait their turn.
        double Priority=1.e12;
        for(const int32 Opening:Touching)if(Fresh[Opening])
            Priority=FMath::Min(Priority,BoxDistance(Box,Breaches[Opening].Centre)-FMath::Min(double(Breaches[Opening].Radius),FreshOpeningCoreCm));
        Candidates.Add({BoxIndex,Signature,Priority});
    }
    Candidates.StableSort([](const FCandidate& A,const FCandidate& B){return A.Priority<B.Priority;});
    const double Started=FPlatformTime::Seconds();
    for(const FCandidate& Candidate:Candidates)
    {
        const FVoyagerBreakablePiece& Box=City.BreakablePieces[Building][Candidate.Box];
        FVoyagerBuildingPiece& Piece=City.Pieces[Box.Piece];
        // Pieces at the fresh opening always update now, so it has its hole, collision and chunks
        // this frame; anything else waits once the immediate budget is spent.
        const bool bAtOpening=Candidate.Priority<=FreshOpeningReachCm;
        if(!bAtOpening&&(FPlatformTime::Seconds()-Started)*1000.0>=ImmediateRebuildMs)
        {
            // A broken piece keeps its old remainder and an intact one stays whole until its turn.
            Piece.bFragmented=City.Fragments.Contains(Box.Piece);
            const int64 Key=(int64(Building)<<32)|uint32(Candidate.Box);
            if(!City.PendingKeys.Contains(Key)){City.PendingKeys.Add(Key);City.PendingRebuilds.Add(FIntPoint(Building,Candidate.Box));}
            continue;
        }
        Index.Touching(Box,Touching);
        Near.Reset();for(const int32 Opening:Touching)Near.Add(Breaches[Opening]);
        const double RebuildStarted=FPlatformTime::Seconds();
        // Only the authority knows where the hit landed; it throws the chunks of pieces beside it.
        const bool bThrows=bRequested&&BoxDistance(Box,Request->Impact)-Request->ImpactRadius<=FreshOpeningReachCm;
        RebuildFragments(City,Box,Near,Candidate.Signature,bThrows?Request:nullptr);
        PresentStats.RebuildMs+=(FPlatformTime::Seconds()-RebuildStarted)*1000.0;++PresentStats.PiecesRebuilt;
        Piece.bFragmented=true;
    }
}
UInstancedStaticMeshComponent* AVoyagerSettlement::FragmentMesh(FVoyagerSettlementRecord& City,int32 Building,UInstancedStaticMeshComponent* Source)
{
    for(const auto& Entry:City.FragmentMeshes)if(Entry.Building==Building&&Entry.Source.Get()==Source&&Entry.Mesh.IsValid())return Entry.Mesh.Get();
    const double CreateStarted=FPlatformTime::Seconds();
    ON_SCOPE_EXIT{PresentStats.CreateMs+=(FPlatformTime::Seconds()-CreateStarted)*1000.0;++PresentStats.Created;};
    // Named from the source, so every machine creates the same components for the same damage.
    auto* Mesh=NewObject<UInstancedStaticMeshComponent>(this,FName(*FString::Printf(TEXT("%s_Fragments%d"),*Source->GetName(),Building)));
    Mesh->SetNetAddressable();
    AddInstanceComponent(Mesh);
    Mesh->SetupAttachment(GetRootComponent());
    Mesh->SetRelativeTransform(Source->GetRelativeTransform());
    Mesh->SetStaticMesh(Source->GetStaticMesh());
    for(int32 Slot=0;Slot<Source->GetNumMaterials();++Slot)Mesh->SetMaterial(Slot,Source->GetMaterial(Slot));
    Mesh->SetCollisionProfileName(Source->GetCollisionProfileName());
    Mesh->SetCollisionObjectType(Source->GetCollisionObjectType());
    Mesh->SetCollisionResponseToChannels(Source->GetCollisionResponseToChannels());
    Mesh->SetCollisionEnabled(Source->GetCollisionEnabled());
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCastShadow(Source->CastShadow);
    Mesh->SetCullDistances(Source->InstanceStartCullDistance,Source->InstanceEndCullDistance);
    Mesh->SetVisibility(Source->GetVisibleFlag());
    Mesh->SetMobility(Source->Mobility);
    for(const FName& Tag:Source->ComponentTags)if(Tag!=BreakableTag)Mesh->ComponentTags.Add(Tag);
    Mesh->RegisterComponent();
    // Fragments of furniture stream out with the furniture they replace.
    (City.Details.Contains(Source)?City.Details:City.Core).Add(Mesh);
    if(City.Colliders.Contains(Source))City.Colliders.Add(Mesh);
    City.FragmentMeshes.Add({Building,Source,Mesh});
    return Mesh;
}
void AVoyagerSettlement::RebuildFragments(FVoyagerSettlementRecord& City,const FVoyagerBreakablePiece& Box,TConstArrayView<FVoyagerBreachView> Breaches,
    uint32 Signature,FVoyagerChunkRequest* Request)
{
    const int32 PieceIndex=Box.Piece;
    const auto& Piece=City.Pieces[PieceIndex];
    auto* Source=Piece.Mesh.Get();if(!Source)return;
    const FVoyagerBuildingInfo& Info=City.BuildingInfo[Piece.Building];
    const FVector Centre=Box.Centre,Half=Box.Half;
    const FQuat Rotation=Box.Rotation;
    // The thinnest axis stays whole; the face is cut into a grid of cells across the other two.
    const int32 T=Half.X<=Half.Y&&Half.X<=Half.Z?0:Half.Y<=Half.Z?1:2;
    const int32 A=T==0?1:0,C=T==2?1:2;
    const double Cell=FMath::Clamp(FMath::Max(Half[A],Half[C])*2.0/140.0,18.0,60.0);
    const int32 CellsA=FMath::Clamp(FMath::RoundToInt(Half[A]*2.0/Cell),1,160),CellsC=FMath::Clamp(FMath::RoundToInt(Half[C]*2.0/Cell),1,160);
    const double SizeA=Half[A]*2.0/CellsA,SizeC=Half[C]*2.0/CellsC;
    PresentStats.Cells+=CellsA*CellsC;
    const bool bGlassPiece=Source->ComponentHasTag(TEXT("VoyagerGlass"));
    const uint32 Seed=Voyager::Hash(uint32(PieceIndex)*2654435761u^uint32(Piece.Building));
    TBitArray<> Removed(false,CellsA*CellsC);
    TArray<FVector,TInlineAllocator<8>> Local;TArray<double,TInlineAllocator<8>> Reach;
    for(const FVoyagerBreachView& Breach:Breaches)
    {
        if(Breach.bGlass&&!bGlassPiece)continue;
        const FVector Q=Rotation.UnrotateVector(Breach.Centre-Centre);
        // A sphere touching the surface cuts straight through the piece's thickness.
        const double Beyond=FMath::Max(0.,FMath::Abs(Q[T])-Half[T]);if(Beyond>=Breach.Radius)continue;
        const double Radius2=FMath::Square(Breach.Radius)-FMath::Square(Beyond),Outer=FMath::Sqrt(Radius2)*1.12;
        Local.Add(Q);Reach.Add(Radius2);
        const int32 A0=FMath::Max(0,FMath::FloorToInt((Q[A]-Outer+Half[A])/SizeA)),A1=FMath::Min(CellsA-1,FMath::FloorToInt((Q[A]+Outer+Half[A])/SizeA));
        const int32 C0=FMath::Max(0,FMath::FloorToInt((Q[C]-Outer+Half[C])/SizeC)),C1=FMath::Min(CellsC-1,FMath::FloorToInt((Q[C]+Outer+Half[C])/SizeC));
        for(int32 J=C0;J<=C1;++J)for(int32 I=A0;I<=A1;++I)
        {
            const double U=-Half[A]+(I+.5)*SizeA-Q[A],V=-Half[C]+(J+.5)*SizeC-Q[C];
            const bool ContainsImpact=FMath::Abs(U)<=SizeA*.5+.5&&FMath::Abs(V)<=SizeC*.5+.5;
            if(ContainsImpact||U*U+V*V<=Radius2*FMath::Square(RimJitter(Seed,I,J)))Removed[I+J*CellsA]=true;
        }
    }
    // Remnants no longer joined to the piece's edges have nothing holding them up.
    {
        TBitArray<> Held(false,CellsA*CellsC);TArray<int32> Open;
        auto Hold=[&](int32 I,int32 J){const int32 N=I+J*CellsA;if(!Removed[N]&&!Held[N]){Held[N]=true;Open.Add(N);}};
        for(int32 I=0;I<CellsA;++I){Hold(I,0);Hold(I,CellsC-1);}
        for(int32 J=0;J<CellsC;++J){Hold(0,J);Hold(CellsA-1,J);}
        while(!Open.IsEmpty())
        {
            const int32 N=Open.Pop(EAllowShrinking::No),I=N%CellsA,J=N/CellsA;
            if(I>0)Hold(I-1,J);if(I+1<CellsA)Hold(I+1,J);if(J>0)Hold(I,J-1);if(J+1<CellsC)Hold(I,J+1);
        }
        for(int32 N=0;N<CellsA*CellsC;++N)if(!Held[N])Removed[N]=true;
    }
    auto* Target=FragmentMesh(City,Piece.Building,Source);
    FVoyagerPieceFragments& Fragments=City.Fragments.FindOrAdd(PieceIndex);
    if(Fragments.Mesh.Get()!=Target){HideFragments(Fragments);Fragments.Slots.Reset();Fragments.Mesh=Target;}
    // The solid remainder, merged into as few boxes as the cell grid allows.
    const FTransform ComponentTransform=Target->GetComponentTransform();
    auto CellBox=[&](double A0,double A1,double C0,double C1,double Thickness)
    {
        FVector Offset=FVector::ZeroVector,Size=FVector::ZeroVector;
        Offset[A]=-Half[A]+(A0+A1)*.5*SizeA;Offset[C]=-Half[C]+(C0+C1)*.5*SizeC;
        Size[A]=(A1-A0)*SizeA;Size[C]=(C1-C0)*SizeC;Size[T]=Thickness;
        return FTransform(Rotation,Centre+Rotation.RotateVector(Offset),Size/100.0);
    };
    // Greedy rectangles over a mask, in fine-cell units. A piece shot to pieces coarsens its grid
    // (a coarse cell is open when at least half of it is) until it needs few enough boxes, which
    // bounds the instances, collision bodies and rebuild time of even a ruined wall.
    struct FRect{int32 A0,A1,C0,C1;};
    TArray<FRect,TInlineAllocator<MaxFragmentBoxes>> Rects;
    int32 Factor=1,GA=CellsA;TBitArray<> Open;
    for(;;Factor*=2)
    {
        GA=FMath::DivideAndRoundUp(CellsA,Factor);const int32 GC=FMath::DivideAndRoundUp(CellsC,Factor);
        Open.Init(false,GA*GC);
        for(int32 J=0;J<GC;++J)for(int32 I=0;I<GA;++I)
        {
            int32 Gone=0,Total=0;
            for(int32 FJ=J*Factor;FJ<FMath::Min((J+1)*Factor,CellsC);++FJ)for(int32 FI=I*Factor;FI<FMath::Min((I+1)*Factor,CellsA);++FI)
            {++Total;Gone+=Removed[FI+FJ*CellsA]?1:0;}
            Open[I+J*GA]=Gone*2>=Total&&Gone>0;
        }
        TBitArray<> Used(false,GA*GC);Rects.Reset();
        for(int32 J=0;J<GC;++J)for(int32 I=0;I<GA;++I)
        {
            if(Open[I+J*GA]||Used[I+J*GA])continue;
            int32 Width=1;while(I+Width<GA&&!Open[I+Width+J*GA]&&!Used[I+Width+J*GA])++Width;
            int32 Height=1;
            for(bool bGrow=true;bGrow&&J+Height<GC;)
            {
                for(int32 K=I;K<I+Width;++K)if(Open[K+(J+Height)*GA]||Used[K+(J+Height)*GA]){bGrow=false;break;}
                if(bGrow)++Height;
            }
            for(int32 Row=J;Row<J+Height;++Row)for(int32 K=I;K<I+Width;++K)Used[K+Row*GA]=true;
            Rects.Add({I*Factor,FMath::Min((I+Width)*Factor,CellsA),J*Factor,FMath::Min((J+Height)*Factor,CellsC)});
        }
        if(Rects.Num()<=MaxFragmentBoxes||(GA<=2&&GC<=2))break;
    }
    int32 Boxes=0;
    for(const FRect& Rect:Rects)
    {
        const FTransform Relative=CellBox(Rect.A0,Rect.A1,Rect.C0,Rect.C1,Half[T]*2.0).GetRelativeTransform(ComponentTransform);
        if(Boxes<Fragments.Slots.Num())Target->UpdateInstanceTransform(Fragments.Slots[Boxes],Relative,false,false,true);
        else Fragments.Slots.Add(Target->AddInstance(Relative));
        ++Boxes;
    }
    if(Boxes<Fragments.Visible)
    {
        const FTransform Hidden=HiddenInstance(FTransform::Identity);
        for(int32 Slot=Boxes;Slot<Fragments.Visible;++Slot)Target->UpdateInstanceTransform(Fragments.Slots[Slot],Hidden,false,false,true);
    }
    Fragments.Visible=Boxes;
    // What is drawn open, at fine resolution. Chunks come only from cells this rebuild opens, so a
    // body never starts inside a remainder box; removed cells under a coarse box that stays solid
    // throw nothing until a later hit opens that box.
    TBitArray<> Presented(false,CellsA*CellsC);
    for(int32 J=0;J<CellsC;++J)for(int32 I=0;I<CellsA;++I)Presented[I+J*CellsA]=Open[I/Factor+(J/Factor)*GA];
    if(Request)
    {
        // Newly removed cells break away in fist-sized blocks: masonry chunks, glass shards.
        const bool bSameGrid=Fragments.CellsA==CellsA&&Fragments.CellsC==CellsC&&Fragments.Removed.Num()==Presented.Num();
        const double Block=bGlassPiece?24.0:46.0;
        const int32 BlockA=FMath::Max(1,FMath::RoundToInt(Block/SizeA)),BlockC=FMath::Max(1,FMath::RoundToInt(Block/SizeC));
        FLinearColor Tint;uint8 Surface=255;SourceAppearance(Source,Tint,Surface);
        FVector Normal=T==0?Rotation.GetAxisX():T==1?Rotation.GetAxisY():Rotation.GetAxisZ();
        if(FMath::Abs(FVector::DotProduct(Normal,Info.Up))>.7)Normal=-Info.Up*.25;
        else if(FVector::DotProduct(Normal,Centre-(Info.Floor+Info.Up*FVector::DotProduct(Centre-Info.Floor,Info.Up)))<0)Normal=-Normal;
        const double Density=bGlassPiece?2500.0:2300.0,MinimumKg=bGlassPiece?.05:8.0;
        // Glazing is drawn as an 8 cm unit; its shards are single panes.
        const double Thickness=bGlassPiece?1.2:FMath::Min(Half[T]*2.0,60.0)*.9;
        auto Emit=[&](int32 MinI,int32 MaxI,int32 MinJ,int32 MaxJ)
        {
            // Shrunk inside the opening, which holds no remainder box.
            FTransform Chunk=CellBox(MinI,MaxI+1,MinJ,MaxJ+1,Thickness);
            FVector Scale=Chunk.GetScale3D();Scale[A]*=.8;Scale[C]*=.8;
            if(bGlassPiece){Scale[A]=FMath::Min(Scale[A],.3);Scale[C]=FMath::Min(Scale[C],.3);}
            Chunk.SetScale3D(Scale);
            const double Kg=Scale.X*Scale.Y*Scale.Z*Density;if(Kg<MinimumKg)return;
            FVector Away=FVector::ZeroVector;double Nearest=TNumericLimits<double>::Max();
            for(const FVoyagerBreachView& Breach:Breaches)
            {
                if(Breach.bGlass&&!bGlassPiece)continue;
                const double Distance=FVector::DistSquared(Breach.Centre,Chunk.GetLocation());
                if(Distance<Nearest){Nearest=Distance;Away=(Chunk.GetLocation()-Breach.Centre).GetSafeNormal();}
            }
            FVoyagerFragmentChunk& Out=Request->Chunks.AddDefaulted_GetRef();
            Out.World=Chunk;Out.Tint=Tint;Out.bGlass=bGlassPiece;Out.SurfaceType=bGlassPiece?255:Surface;
            Out.Direction=(Away*.55+Normal).GetSafeNormal();Out.Weight=Kg;
        };
        auto Loose=[&](int32 I,int32 J){const int32 N=I+J*CellsA;return Presented[N]&&!(bSameGrid&&Fragments.Removed[N]);};
        for(int32 BJ=0;BJ<CellsC;BJ+=BlockC)for(int32 BI=0;BI<CellsA;BI+=BlockA)
        {
            const int32 EndI=FMath::Min(BI+BlockA,CellsA),EndJ=FMath::Min(BJ+BlockC,CellsC);
            int32 Count=0,MinI=CellsA,MaxI=-1,MinJ=CellsC,MaxJ=-1;
            for(int32 J=BJ;J<EndJ;++J)for(int32 I=BI;I<EndI;++I)
                if(Loose(I,J)){++Count;MinI=FMath::Min(MinI,I);MaxI=FMath::Max(MaxI,I);MinJ=FMath::Min(MinJ,J);MaxJ=FMath::Max(MaxJ,J);}
            if(Count==0)continue;
            // One body when its box stays inside what is drawn open; otherwise one per loose cell.
            bool bClear=true;
            for(int32 J=MinJ;J<=MaxJ&&bClear;++J)for(int32 I=MinI;I<=MaxI;++I)if(!Presented[I+J*CellsA]){bClear=false;break;}
            if(bClear){Emit(MinI,MaxI,MinJ,MaxJ);continue;}
            for(int32 J=MinJ;J<=MaxJ;++J)for(int32 I=MinI;I<=MaxI;++I)if(Loose(I,J))Emit(I,I,J,J);
        }
    }
    // The next rebuild compares against what was drawn, even when the grid coarsens further.
    Fragments.Removed=MoveTemp(Presented);Fragments.CellsA=CellsA;Fragments.CellsC=CellsC;Fragments.Signature=Signature;
}

namespace
{
    constexpr double DoorTriggerCm = 420.0, DoorActiveRangeCm = 6000.0, DoorSlideCm = 216.0;
    constexpr float DoorHoldSeconds = 1.2f, DoorSlideSeconds = .7f, DoorSwingSeconds = .85f;
}
float AVoyagerSettlement::DoorOpenness(int32 Planet,int32 Site,int32 Building) const
{
    if (const FVoyagerSettlementRecord* City = Cities.Find(Planet * SitesPerPlanet + Site))
        for (const FVoyagerDoor& Door : City->Doors)
            if (Door.Building == Building) return Door.Openness;
    return -1.f;
}
void AVoyagerSettlement::SelectActiveDoors()
{
    if (GetNetMode() == NM_DedicatedServer) return;
    TArray<FVector,TInlineAllocator<4>> Views;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        if (const APlayerController* PC = It->Get(); PC && PC->IsLocalController())
            if (const APawn* Pawn = PC->GetPawn()) Views.Add(Pawn->GetActorLocation());
    for (auto& Pair : Cities)
    {
        FVoyagerSettlementRecord& City = Pair.Value;
        City.ActiveDoors.Reset();
        for (int32 Index = 0; Index < City.Doors.Num(); ++Index)
        {
            const FVoyagerDoor& Door = City.Doors[Index];
            // A door left open keeps animating until it has closed, even out of range.
            bool bActive = Door.Openness > 0;
            for (const FVector& View : Views)
                bActive = bActive || FVector::DistSquared(View,Door.Centre) < FMath::Square(DoorActiveRangeCm);
            if (bActive) City.ActiveDoors.Add(Index);
        }
    }
}
void AVoyagerSettlement::AnimateDoors(float DeltaSeconds)
{
    if (GetNetMode() == NM_DedicatedServer) return;
    bool bAnyActive = false;
    for (const auto& Pair : Cities) bAnyActive = bAnyActive || !Pair.Value.ActiveDoors.IsEmpty();
    if (!bAnyActive) return;
    // Anyone who walks through a doorway on this machine's view of the world: every player
    // character, living residents and officers on foot.
    TArray<FVector,TInlineAllocator<96>> Walkers;
    for (TActorIterator<AVoyagerCharacter> It(GetWorld()); It; ++It) Walkers.Add(It->GetActorLocation());
    for (TActorIterator<AVoyagerCitizen> It(GetWorld()); It; ++It) if (It->IsAlive()) Walkers.Add(It->GetActorLocation());
    for (TActorIterator<AVoyagerPoliceUnit> It(GetWorld()); It; ++It)
        if (!It->IsDrone() && !It->IsVehicle() && It->GetHealth() > 0) Walkers.Add(It->GetActorLocation());
    const AVoyagerDestruction* Damage = AVoyagerDestruction::Find(GetWorld());
    TSet<UInstancedStaticMeshComponent*> Dirty;
    for (auto& Pair : Cities)
    {
        FVoyagerSettlementRecord& City = Pair.Value;
        for (int32 DoorIndex : City.ActiveDoors)
        {
            if (!City.Doors.IsValidIndex(DoorIndex)) continue;
            FVoyagerDoor& Door = City.Doors[DoorIndex];
            if (!City.BuildingInfo.IsValidIndex(Door.Building)) continue;
            const FVoyagerBuildingInfo& Info = City.BuildingInfo[Door.Building];
            // A fully collapsed building's leaves are hidden by ApplyDestruction; leave them.
            if (Damage && AVoyagerDestruction::SurvivingFloors(Damage->FindDamage(BuiltSystem,
                Voyager::CityPlanet(BuiltSystem,Pair.Key),Voyager::CitySite(BuiltSystem,Pair.Key),Door.Building),Info.FloorCount) <= 0) continue;
            bool bPresent = false;
            for (const FVector& At : Walkers)
            {
                const FVector Offset = At - Door.Centre;
                const double Vertical = FVector::DotProduct(Offset,Info.Up);
                if (FMath::Abs(Vertical) < 260 && (Offset - Info.Up * Vertical).SizeSquared() < FMath::Square(DoorTriggerCm))
                { bPresent = true; break; }
            }
            Door.Hold = bPresent ? DoorHoldSeconds : FMath::Max(0.f,Door.Hold - DeltaSeconds);
            const float Previous = Door.Openness;
            Door.Openness = FMath::FInterpConstantTo(Door.Openness,Door.Hold > 0 ? 1.f : 0.f,DeltaSeconds,
                1.f / (Door.bSliding ? DoorSlideSeconds : DoorSwingSeconds));
            if (Door.bDrawn && Door.Openness == Previous) continue;
            Door.bDrawn = true;
            const double Ease = FMath::SmoothStep(0.0,1.0,double(Door.Openness));
            for (const FVoyagerDoorPart& Part : Door.Parts)
            {
                UInstancedStaticMeshComponent* Mesh = Part.Mesh.Get();
                if (!Mesh) continue;
                // A leaf shot away stays hidden, without a collision body.
                if (City.Pieces.IsValidIndex(Part.Piece) && City.Pieces[Part.Piece].bHidden) continue;
                FVector Local = Part.Offset;
                FQuat Turn = FQuat::Identity;
                if (Door.bSliding) Local.X += Part.Side * Ease * DoorSlideCm;
                else
                {
                    // Each leaf turns about its own hinge, into the room.
                    Turn = FQuat(FVector::UpVector,-Part.Side * Ease * FMath::DegreesToRadians(88.0));
                    Local = Turn.RotateVector(Local);
                }
                Local += FVector(Part.Side * Door.HingeX,Door.PlaneY,0);
                Mesh->UpdateInstanceTransform(Part.Instance,FTransform(Door.Rotation * Turn,
                    Door.Floor + Door.Rotation.RotateVector(Local),Part.Size / 100.0),true,false,true);
                Dirty.Add(Mesh);
            }
        }
    }
    for (UInstancedStaticMeshComponent* Mesh : Dirty) Mesh->MarkRenderStateDirty();
}

FVector AVoyagerSettlement::SiteDirection(int32 System, int32 Planet, int32 Site)
{
    if(Voyager::IsCityPlanet(System,Planet))
    {
        return VoyagerMetropolis::Direction(VoyagerMetropolis::District(Site));
    }
    return Voyager::OutpostDirection(System,Planet,Site);
}
FString AVoyagerSettlement::SiteName(int32 System, int32 Planet, int32 Site)
{
    if(Voyager::IsCityPlanet(System,Planet)){static const TCHAR* Districts[]={TEXT("Asterion Capital"),TEXT("Meridian Port"),TEXT("Helix Commons"),TEXT("Verdant Ward"),TEXT("Canal Gardens"),TEXT("Eastline Market"),TEXT("Boreal Heights"),TEXT("Northstar Terrace"),TEXT("Glassworks"),TEXT("Cinder Foundry"),TEXT("Freight Quarter"),TEXT("Forge Commons"),TEXT("Amethyst Ward"),TEXT("Skyline Exchange"),TEXT("Aurora Park")};return Districts[FMath::Clamp(Site,0,14)];}
    static const TCHAR* Names[] = {TEXT("Verdant Exchange"),TEXT("Sundial Port"),TEXT("Boreal Reach"),TEXT("Cinder Foundry"),TEXT("Amethyst Haven")};
    const FString Base = Names[Voyager::Biome(System,Planet)];
    return Site == 0 ? Base : FString::Printf(TEXT("%s %02d"),*Base,Site + 1);
}
bool AVoyagerSettlement::IsWithinSite(int32 System, int32 Planet, FVector UnitDirection, double PaddingCm)
{
    if(Voyager::IsHostilePlanet(System,Planet)&&AVoyagerBastion::Reserved(UnitDirection,PaddingCm))return true;
    if(Voyager::IsCityPlanet(System,Planet))
        return VoyagerMetropolis::Developed(UnitDirection.GetSafeNormal(),PaddingCm);
    const int32 Count=Voyager::CitySiteCount(System,Planet);
    if(!Count)return false;
    // Non-capital systems have exactly three seed-derived site directions.
    // Reuse them per worker across thousands of adjacent tree and tuft tests.
    struct FSiteDirections
    {
        int32 SystemId=INDEX_NONE,PlanetId=INDEX_NONE;
        FVector Up[Voyager::CityAddressStride];
    };
    static thread_local FSiteDirections Sites;
    if(Sites.SystemId!=System||Sites.PlanetId!=Planet)
    {
        Sites.SystemId=System;Sites.PlanetId=Planet;
        for(int32 I=0;I<Voyager::CityAddressStride;++I)Sites.Up[I]=SiteDirection(System,Planet,I);
    }
    const double Limit = CityHalfWidth + FMath::Max(0.0,PaddingCm);
    const double Radius = Voyager::PlanetRadius(System,Planet);
    UnitDirection = UnitDirection.GetSafeNormal();
    for (int32 Site = 0; Site < Count; ++Site)
    {
        const FVector Up = Sites.Up[Site];
        const double Facing = FVector::DotProduct(UnitDirection,Up);
        if (Facing < .999) continue;
        const FVector Delta = (UnitDirection / Facing - Up) * Radius;
        if(Delta.SizeSquared()>2.*Limit*Limit+1.)continue;
        const FQuat Axes = Voyager::TangentRotation(Up).Quaternion();
        if (FMath::Abs(FVector::DotProduct(Delta,Axes.GetAxisX())) <= Limit &&
            FMath::Abs(FVector::DotProduct(Delta,Axes.GetAxisY())) <= Limit) return true;
    }
    return false;
}
double AVoyagerSettlement::SiteFootprintMinGroundCm(int32 System, int32 Planet, int32 Site)
{
    static FCriticalSection Lock; static TMap<int64,double> Cache;
    const int64 Key = (int64(System) << 32) ^ (int64(Planet) << 8) ^ int64(Site);
    { FScopeLock Guard(&Lock); if (const double* Found = Cache.Find(Key)) return *Found; }
    const FCityFrame Frame = CityFrame(System,Planet,Site);
    const double Radius = Voyager::PlanetRadius(System,Planet);
    double Lowest = TNumericLimits<double>::Max();
    for (int32 Y = 0; Y < 9; ++Y) for (int32 X = 0; X < 9; ++X)
    {
        const FVector Direction = Frame.Direction((X / 8.0 * 2.0 - 1.0) * CityHalfWidth,(Y / 8.0 * 2.0 - 1.0) * CityHalfWidth);
        Lowest = FMath::Min(Lowest,Radius + Voyager::TerrainHeight(System,Planet,Direction));
    }
    FScopeLock Guard(&Lock); Cache.Add(Key,Lowest); return Lowest;
}
double AVoyagerSettlement::SiteProtectionDistanceCm(int32 System, int32 Planet, const FVector& PlanetRelativeCm, double PaddingCm, double SlabDepthCm)
{
    if (Voyager::IsCityPlanet(System,Planet)) return 0;
    const double Radius = Voyager::PlanetRadius(System,Planet);
    const double Length = PlanetRelativeCm.Size(); if (!(Length > 1.0)) return 0;
    const FVector Direction = PlanetRelativeCm / Length;
    const double Limit = CityHalfWidth + FMath::Max(0.0,PaddingCm);
    // The frames are pure seed functions; the merge rule asks hundreds of times per cut.
    static FCriticalSection FrameLock; static TMap<int64,TArray<FCityFrame>> Frames;
    const int64 FrameKey = (int64(System) << 8) ^ int64(Planet);
    TArray<FCityFrame> SiteFrames;
    {
        FScopeLock Guard(&FrameLock);
        if (const TArray<FCityFrame>* Found = Frames.Find(FrameKey)) SiteFrames = *Found;
    }
    if (SiteFrames.Num() != Voyager::CitySiteCount(System,Planet))
    {
        SiteFrames.Reset();
        for (int32 Site = 0; Site < Voyager::CitySiteCount(System,Planet); ++Site) SiteFrames.Add(CityFrame(System,Planet,Site));
        FScopeLock Guard(&FrameLock); Frames.Add(FrameKey,SiteFrames);
    }
    double Best = TNumericLimits<double>::Max();
    for (int32 Site = 0; Site < Voyager::CitySiteCount(System,Planet); ++Site)
    {
        const FCityFrame& Frame = SiteFrames[Site];
        const double Facing = FVector::DotProduct(Direction,Frame.Up);
        // More than 2.5 degrees from the site's zenith: over 20 km from a 38 m footprint.
        if (Facing < .999) { Best = FMath::Min(Best,2.0e6); continue; }
        const FVector Delta = (Direction / Facing - Frame.Up) * Radius;
        const double F = FVector::DotProduct(Delta,Frame.Forward), R = FVector::DotProduct(Delta,Frame.Right);
        const double Dx = FMath::Max(0.0,FMath::Abs(F) - Limit), Dy = FMath::Max(0.0,FMath::Abs(R) - Limit);
        // The gnomonic plane stretches distances by at most 1 / cos^2 of the angle to the zenith,
        // and a chord at this radius is at least 0.999 of its arc within 2.5 degrees.
        const double Lateral = FMath::Max(0.0,FMath::Sqrt(Dx * Dx + Dy * Dy) * Facing * Facing * FMath::Min(1.0,Length / Radius) * .999 - 1.0);
        const double Floor = SiteFootprintMinGroundCm(System,Planet,Site) - 450.0 - FMath::Max(0.0,SlabDepthCm);
        const double Radial = FMath::Max(0.0,Floor - Length);
        Best = FMath::Min(Best,FMath::Max(Lateral,Radial));
    }
    return FMath::Max(0.0,Best);
}
bool AVoyagerSettlement::GetBuildingInfo(int32 System, int32 Planet, int32 Site, int32 Index, FVoyagerBuildingInfo& Out)
{
    if(Planet==0&&VoyagerHollow::IsDistrict(System,Site))
    {
        if(!VoyagerHollow::Building(VoyagerHollow::TowerIndex(Index),Out))return false;
        if(Index>=VoyagerHollow::ResidenceBase){Out.Index=Index;Out.Role=4;Out.Name+=TEXT(" Residences");}
        return true;
    }
    static_assert(VoyagerCityPlan::PlotCount == 60,"BuildingCount() and the city plan must agree");
    if (Planet < 0 || Planet >= Voyager::PlanetCount || Site < 0 || Site >= Voyager::CitySiteCount(System,Planet) || Index < 0 || Index >= BuildingCount()) return false;
    const FCityFrame Frame = CityFrame(System,Planet,Site);
    FBuilding B;
    if (!SinglePlot(System,Planet,Site,Index,B)) return false;
    const FBuildingBase Base = Foundation(Frame,B);
    Out.Index = Index; Out.Role = B.Role; Out.Name = BuildingName(Index,B.Role,B.District);
    Out.Floor = Base.Floor(); Out.Up = Base.Up; Out.Rotation = Base.Rotation;
    Out.Forward = Base.Rotation.GetAxisX(); Out.Right = Base.Rotation.GetAxisY();
    Out.Width = B.Width; Out.Depth = B.Depth; Out.Facade = int32(B.Facade);
    Out.FloorCount = Storeys(B); Out.FloorHeight = RoomHeight; Out.Height = Out.FloorCount * RoomHeight;
    Out.DoorThreshold = Out.Floor - Out.Right * (B.Depth * .5 + VoyagerCityPlan::FoundationEdgeCm) + Out.Up * 2;
    // The approach point sits in front of the door and follows the plot yaw instead of the
    // raw grid axis. On sloped ground the foundation, which stands on its highest apron
    // corner, can be metres above the planned approach. The approach then moves out toward
    // the kerb until a ramp is comfortable, and on a real hillside on toward the street
    // centreline until a flight of steps is walkable. Flat sites keep the planned apron.
    const VoyagerCityPlan::FRoadForm& Street = VoyagerCityPlan::RoadFormFor(B.Row,CityForm());
    const bool Terraced=Voyager::IsCityPlanet(System,Planet);
    const double OnSidewalk = B.Kerb - (Terraced?230.:Street.SidewalkCm);
    const double KerbSide = FMath::Max(B.Approach,B.Kerb - 40.0);
    const double Centreline = FMath::Max(KerbSide,B.Kerb + Street.CarriagewayCm * .5 - 60.0);
    const FVector Centre = Voyager::PlanetCenter(System,Planet);
    auto Walkable = [&](double Distance, double Grade)
    {
        Out.DoorOutside = Voyager::SurfacePoint(System,Planet,
            (Base.Floor() - Out.Right * (B.Depth * .5 + Distance) - Centre).GetSafeNormal(),
            Distance > OnSidewalk && Distance <= B.Kerb ? (Terraced?42.:SidewalkTop(Street)+2.) : 20.0);
        const double Rise = FMath::Abs(FVector::DotProduct(Out.DoorThreshold - Out.DoorOutside,Out.Up));
        return Rise <= (Distance - VoyagerCityPlan::FoundationEdgeCm) * Grade;
    };
    constexpr int32 SearchSteps = 8;
    bool bFound = false;
    for (int32 Step = 0; Step <= SearchSteps && !bFound; ++Step)
        bFound = Walkable(FMath::Lerp(B.Approach,KerbSide,double(Step) / SearchSteps),VoyagerCityPlan::MaxEntranceGrade);
    for (int32 Step = 0; Step <= SearchSteps && !bFound; ++Step)
        bFound = Walkable(FMath::Lerp(KerbSide,Centreline,double(Step) / SearchSteps),VoyagerCityPlan::MaxEntranceStepGrade);
    Out.DoorInside = Out.Floor - Out.Right * (B.Depth * .5 - 180) + Out.Up * 2;
    Out.InteriorPoint = Out.Floor + Out.Up * 2;
    if(Voyager::IsCityPlanet(System,Planet)&&Out.Role==4)Out.InteriorPoint+=Out.Right*(-Out.Depth*.5+280);
    return true;
}
bool AVoyagerSettlement::GetFloorLanding(int32 System,int32 Planet,int32 Site,int32 Index,int32 FloorIndex,FVector& Out)
{
    FVoyagerBuildingInfo B;
    if(!GetBuildingInfo(System,Planet,Site,Index,B)||FloorIndex<0||FloorIndex>B.FloorCount)return false;
    Out=B.Floor+B.Forward*(B.Width*.5-200)+B.Right*(-B.Depth*.5+140)+B.Up*(FloorIndex*RoomHeight+2);
    return true;
}
bool AVoyagerSettlement::GetStairRoute(int32 System,int32 Planet,int32 Site,int32 Index,int32 LowerFloor,TArray<FVector>& Out)
{
    Out.Reset(); FVoyagerBuildingInfo B;
    if(!GetBuildingInfo(System,Planet,Site,Index,B)||LowerFloor<0||LowerFloor>=B.FloorCount)return false;
    const double A=B.Width*.5-480,C=B.Width*.5-200,Y=-B.Depth*.5+360,Z=LowerFloor*RoomHeight;
    auto Point=[&](double X,double LY,double LZ){return B.Floor+B.Forward*X+B.Right*LY+B.Up*(LZ+2);};
    const double LandingY=Voyager::IsCityPlanet(System,Planet)&&AVoyagerLifts::Supports(B)?Y-80:Y-120;
    Out.Add(Point(A,LandingY,Z));
    Out.Add(Point(A,Y+StairRun+100,Z+RoomHeight*.5));
    Out.Add(Point(C,Y+StairRun+100,Z+RoomHeight*.5));
    Out.Add(Point(C,LandingY,Z+RoomHeight));
    return true;
}
FVector AVoyagerSettlement::StreetPoint(int32 System, int32 Planet, int32 Site, int32 GridX, int32 GridY, double Clearance)
{
    if(Voyager::IsCityPlanet(System,Planet))
    {
        // Retain the street graph IDs for existing security and siege callers.
        const int32 X=FMath::Clamp(GridX,0,8)-4,Y=FMath::Clamp(GridY,0,8)-4;
        const int32 Ring=FMath::Max(FMath::Abs(X),FMath::Abs(Y));
        const double A=FMath::Atan2(double(Y),double(X));
        const auto P=Ring<2?FVector2D(X*4030.,Y*4030.):VoyagerTerraces::Point(Ring-2,A,0.,Site);
        return CityFrame(System,Planet,Site).Ground(P.X,P.Y,20+Clearance);
    }
    return CityFrame(System,Planet,Site).Ground((FMath::Clamp(GridX,0,StreetSpan - 1) - 4) * PlotSpacing,
        (FMath::Clamp(GridY,0,StreetSpan - 1) - 4) * PlotSpacing,20 + Clearance);
}
bool AVoyagerSettlement::StreetNodeAxes(int32 Node, int32& AxisX, int32& AxisY)
{
    static_assert(StreetNodes == VoyagerCityPlan::StreetNodeCount,"street graph and city plan must agree");
    if (Node < 0 || Node >= StreetNodes) return false;
    AxisX = Node % StreetSpan; AxisY = Node / StreetSpan;
    return true;
}
int32 AVoyagerSettlement::StreetNodeAt(int32 AxisX, int32 AxisY)
{
    if (AxisX < 0 || AxisX >= StreetSpan || AxisY < 0 || AxisY >= StreetSpan) return INDEX_NONE;
    return AxisY * StreetSpan + AxisX;
}
bool AVoyagerSettlement::GetStreetNode(int32 System, int32 Planet, int32 Site, int32 Node, FVector& Out, double Clearance)
{
    int32 AxisX = 0, AxisY = 0;
    if (!StreetNodeAxes(Node,AxisX,AxisY)) return false;
    Out = StreetPoint(System,Planet,Site,AxisX,AxisY,Clearance);
    return true;
}
int32 AVoyagerSettlement::GetStreetLinks(int32 Node, TArray<int32, TInlineAllocator<4>>& Out)
{
    Out.Reset();
    int32 AxisX = 0, AxisY = 0;
    if (!StreetNodeAxes(Node,AxisX,AxisY)) return 0;
    if (AxisX > 0) Out.Add(Node - 1);
    if (AxisX < StreetSpan - 1) Out.Add(Node + 1);
    if (AxisY > 0) Out.Add(Node - StreetSpan);
    if (AxisY < StreetSpan - 1) Out.Add(Node + StreetSpan);
    return Out.Num();
}
bool AVoyagerSettlement::BuildingFrontageNodes(int32 Building, int32& NodeA, int32& NodeB)
{
    int32 Column = 0, Row = 0;
    if (!VoyagerCityPlan::PlotCellOf(Building,Column,Row)) return false;
    // The entrance faces the street on the low side of the cell's row axis.
    NodeA = StreetNodeAt(Column,Row);
    NodeB = StreetNodeAt(Column + 1,Row);
    return NodeA != INDEX_NONE && NodeB != INDEX_NONE;
}
namespace
{
    /** Walking surfaces sit two centimetres above what they stand on, as street nodes always
     * did: the 18 cm carriageway top gives 20 cm, the same as bare ground was given. */
    constexpr double RoadWalkingClearance = 20.0;
    bool SidewalkCorner(int32 Node, int32& AxisX, int32& AxisY, int32& SideX, int32& SideY)
    {
        if (Node < 0 || Node >= AVoyagerSettlement::SidewalkNodes) return false;
        if (!AVoyagerSettlement::StreetNodeAxes(Node / 4,AxisX,AxisY)) return false;
        SideX = Node % 4 & 1 ? 1 : -1;
        SideY = Node % 4 & 2 ? 1 : -1;
        return true;
    }
    /** Corner pad centre in the city tangent frame, as the road builder lays the pads. */
    void CornerPad(int32 AxisX, int32 AxisY, int32 SideX, int32 SideY, double& X, double& Y, double& Curb)
    {
        const VoyagerCityPlan::FRoadForm& Across = VoyagerCityPlan::RoadFormFor(AxisX,CityForm());
        const VoyagerCityPlan::FRoadForm& Along = VoyagerCityPlan::RoadFormFor(AxisY,CityForm());
        X = (AxisX - 4) * PlotSpacing + SideX * (Across.CarriagewayCm + Across.SidewalkCm) * .5;
        Y = (AxisY - 4) * PlotSpacing + SideY * (Along.CarriagewayCm + Along.SidewalkCm) * .5;
        Curb = FMath::Max(Across.CurbHeightCm,Along.CurbHeightCm);
    }
}
int32 AVoyagerSettlement::SidewalkNodeAt(int32 StreetNode, int32 Corner)
{
    return StreetNode >= 0 && StreetNode < StreetNodes && Corner >= 0 && Corner < 4 ? StreetNode * 4 + Corner : INDEX_NONE;
}
bool AVoyagerSettlement::GetSidewalkNode(int32 System, int32 Planet, int32 Site, int32 Node, FVector& Out)
{
    int32 AxisX = 0, AxisY = 0, SideX = 1, SideY = 1;
    if(Voyager::IsCityPlanet(System,Planet))
    {
        static_assert(SidewalkNodes==VoyagerTerraces::Rings*VoyagerTerraces::Samples);
        if(Node<0||Node>=SidewalkNodes)return false;
        const auto P=VoyagerTerraces::Pad(Node,Site);
        Out=CityFrame(System,Planet,Site).Ground(P.X,P.Y,Node%VoyagerTerraces::Quarter==0?20.:42.);
        return true;
    }
    if (!SidewalkCorner(Node,AxisX,AxisY,SideX,SideY)) return false;
    double X = 0, Y = 0, Curb = 0;
    CornerPad(AxisX,AxisY,SideX,SideY,X,Y,Curb);
    Out = CityFrame(System,Planet,Site).Ground(X,Y,SidewalkTop(Curb) + 2.0);
    return true;
}
int32 AVoyagerSettlement::GetSidewalkLinks(int32 Node, TArray<int32, TInlineAllocator<4>>& Out)
{
    Out.Reset();
    int32 AxisX = 0, AxisY = 0, SideX = 1, SideY = 1;
    if (!SidewalkCorner(Node,AxisX,AxisY,SideX,SideY)) return 0;
    auto Corner = [](int32 X, int32 Y) { return (X > 0 ? 1 : 0) | (Y > 0 ? 2 : 0); };
    // Along the sidewalk to the facing pad of the neighbouring street node on this side.
    const int32 East = StreetNodeAt(AxisX + SideX,AxisY), North = StreetNodeAt(AxisX,AxisY + SideY);
    if (East != INDEX_NONE) Out.Add(SidewalkNodeAt(East,Corner(-SideX,SideY)));
    if (North != INDEX_NONE) Out.Add(SidewalkNodeAt(North,Corner(SideX,-SideY)));
    // Across one street to the next pad of the same corner.
    const int32 Here = Node / 4;
    Out.Add(SidewalkNodeAt(Here,Corner(-SideX,SideY)));
    Out.Add(SidewalkNodeAt(Here,Corner(SideX,-SideY)));
    return Out.Num();
}
bool AVoyagerSettlement::BuildingSidewalkNodes(int32 Building, int32& NodeA, int32& NodeB)
{
    int32 Column = 0, Row = 0;
    if (!VoyagerCityPlan::PlotCellOf(Building,Column,Row)) return false;
    // The door faces the street on the cell's low row axis, so its sidewalk is that
    // street's +Y side, between this column's pad and the next column's.
    NodeA = SidewalkNodeAt(StreetNodeAt(Column,Row),3);
    NodeB = SidewalkNodeAt(StreetNodeAt(Column + 1,Row),2);
    return NodeA != INDEX_NONE && NodeB != INDEX_NONE;
}
bool AVoyagerSettlement::GetBuildingSidewalkPoint(int32 System, int32 Planet, int32 Site, int32 Building, FVector& Out)
{
    FVoyagerBuildingInfo Info;
    int32 Column = 0, Row = 0;
    if (!VoyagerCityPlan::PlotCellOf(Building,Column,Row) || !GetBuildingInfo(System,Planet,Site,Building,Info)) return false;
    const FCityFrame Frame = CityFrame(System,Planet,Site);
    if(Voyager::IsCityPlanet(System,Planet))
    {
        const auto P=VoyagerTerraces::Point(VoyagerTerraces::Band(Building),VoyagerTerraces::PlotAngle(Building,Site),VoyagerTerraces::Walk,Site);
        Out=Frame.Ground(P.X,P.Y,42.);
        return true;
    }
    double LowX = 0, LowY = 0, HighX = 0, HighY = 0, Curb = 0;
    CornerPad(Column,Row,1,1,LowX,LowY,Curb);
    CornerPad(Column + 1,Row,-1,1,HighX,HighY,Curb);
    const VoyagerCityPlan::FRoadForm& Street = VoyagerCityPlan::RoadFormFor(Row,CityForm());
    const double DoorX = FVector::DotProduct(Info.DoorOutside - Frame.Origin,Frame.Forward);
    Out = Frame.Ground(FMath::Clamp(DoorX,LowX,HighX),LowY,SidewalkTop(Street) + 2.0);
    return true;
}
double AVoyagerSettlement::WalkingClearance(int32 System, int32 Planet, int32 Site, const FVector& Position)
{
    const FCityFrame Frame = CityFrame(System,Planet,Site);
    const FVector Delta = Position - Frame.Origin;
    const double X = FVector::DotProduct(Delta,Frame.Forward), Y = FVector::DotProduct(Delta,Frame.Right);
    if(Voyager::IsCityPlanet(System,Planet))
    {
        const double R=FMath::Sqrt(X*X+Y*Y),A=FMath::Atan2(Y,X);
        if(FMath::Min(FMath::Abs(X),FMath::Abs(Y))<VoyagerTerraces::HalfRoad)return 20.;
        for(int32 B=0;B<3;++B)
        {
            const double D=FMath::Abs(R-VoyagerTerraces::Radius(B,A,Site));
            if(D<=VoyagerTerraces::HalfRoad)return 20.;
            if(D<660.)return 42.;
        }
        return R>6000. && FMath::Min(FMath::Abs(X),FMath::Abs(Y))<660.?42.:20.;
    }
    const int32 AxisX = FMath::Clamp(FMath::RoundToInt(X / PlotSpacing) + 4,0,StreetSpan - 1);
    const int32 AxisY = FMath::Clamp(FMath::RoundToInt(Y / PlotSpacing) + 4,0,StreetSpan - 1);
    const VoyagerCityPlan::FRoadForm& Across = VoyagerCityPlan::RoadFormFor(AxisX,CityForm());
    const VoyagerCityPlan::FRoadForm& Along = VoyagerCityPlan::RoadFormFor(AxisY,CityForm());
    const double FromX = FMath::Abs(X - (AxisX - 4) * PlotSpacing), FromY = FMath::Abs(Y - (AxisY - 4) * PlotSpacing);
    if (FromX <= Across.CarriagewayCm * .5 || FromY <= Along.CarriagewayCm * .5) return RoadWalkingClearance;
    const bool bAcross = FromX <= Across.HalfFootprintCm(), bAlong = FromY <= Along.HalfFootprintCm();
    if (!bAcross && !bAlong) return RoadWalkingClearance;
    // A corner pad is laid at the taller of its two streets' curbs.
    return SidewalkTop(bAcross && bAlong ? FMath::Max(Across.CurbHeightCm,Along.CurbHeightCm)
        : bAcross ? Across.CurbHeightCm : Along.CurbHeightCm) + 2.0;
}
int32 AVoyagerSettlement::FindBuildingAt(int32 System, int32 Planet, int32 Site, FVector Position)
{
    const FCityFrame Frame = CityFrame(System,Planet,Site);
    const FVector Delta = Position - Frame.Origin;
    if(Voyager::IsCityPlanet(System,Planet))
    {
        const double X=FVector::DotProduct(Delta,Frame.Forward),Y=FVector::DotProduct(Delta,Frame.Right);
        const double R=FMath::Sqrt(X*X+Y*Y);
        if(R<7300.||R>29400.)return INDEX_NONE;
        const double A=FMath::Atan2(Y,X);
        const int32 Quadrant=FMath::FloorToInt(A/(UE_PI*.5))&3;
        for(int32 Band=0;Band<3;++Band)
        {
            const double D=R-VoyagerTerraces::Radius(Band,A,Site);
            if(D<500.||D>6250.)continue;
            const int32 Count=3+2*Band;
            for(int32 K=0;K<Count;++K)
            {
                const int32 I=VoyagerTerraces::Start(Band)+Count*Quadrant+K;
                if(FMath::Abs(FMath::FindDeltaAngleRadians(A,VoyagerTerraces::PlotAngle(I,Site)))>.23)continue;
                FBuilding Lot;
                if(!SinglePlot(System,Planet,Site,I,Lot))continue;
                const auto Base=Foundation(Frame,Lot);
                const auto Local=Base.Rotation.UnrotateVector(Position-Base.Floor());
                if(Local.Z< -20 || Local.Z>=Lot.Storeys*RoomHeight || FMath::Abs(Local.X)>=Lot.Width*.5-20)continue;
                const double Cut=VoyagerArchitecture::Design(SiteSeed(System,Planet,Site),I,Lot.Role).Retreat(FMath::FloorToInt(Local.Z/RoomHeight),Lot.Storeys,Lot.Depth);
                if(Local.Y> -Lot.Depth*.5+20 && Local.Y<Lot.Depth*.5-Cut-20)return I;
            }
        }
        return INDEX_NONE;
    }
    const int32 Column = FMath::FloorToInt(FVector::DotProduct(Delta,Frame.Forward) / PlotSpacing + 4);
    const int32 Row = FMath::FloorToInt(FVector::DotProduct(Delta,Frame.Right) / PlotSpacing + 4);
    // Every plot is contained in its own cell by construction, so one cell lookup and one
    // local bounds test still resolve a position. `VoyagerCityPlanTests` enforces that.
    const int32 Index = VoyagerCityPlan::PlotIndexAt(Column,Row);
    if (Index == INDEX_NONE) return INDEX_NONE;
    FBuilding B;
    if (!SinglePlot(System,Planet,Site,Index,B)) return INDEX_NONE;
    const FBuildingBase Base = Foundation(Frame,B);
    const FVector Local = Base.Rotation.UnrotateVector(Position - Base.Floor());
    return FMath::Abs(Local.X) < B.Width * .5 - 20 && FMath::Abs(Local.Y) < B.Depth * .5 - 20 &&
        Local.Z > -20 && Local.Z < Storeys(B)*RoomHeight ? Index : INDEX_NONE;
}
int32 AVoyagerSettlement::ActiveBuildingCount() const
{
    int32 Count = 0;
    for (const auto& Pair : Cities) Count += Pair.Value.Buildings;
    return Count;
}
int32 AVoyagerSettlement::ActiveDetailCount() const
{
    int32 Count = 0;
    for (const auto& Pair : Cities)
        for (UActorComponent* Component : Pair.Value.Details)
            if (auto* Mesh = Cast<UInstancedStaticMeshComponent>(Component)) Count += Mesh->GetInstanceCount();
    return Count;
}
void AVoyagerSettlement::ClearAll()
{
    TArray<int32> Keys;
    Cities.GetKeys(Keys);
    for (int32 Key : Keys) RemoveCity(Key);
}
void AVoyagerSettlement::RemoveCity(int32 Key)
{
    const double Started=FPlatformTime::Seconds();
    if (FVoyagerSettlementRecord* City = Cities.Find(Key))
    {
        RemoveDetails(*City);
        Dispose(this,City->Core);
        City->Colliders.Empty();
    }
    Cities.Remove(Key);
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBenchmark")))UE_LOG(LogTemp,Display,TEXT("VOYAGER REMOVE CITY key=%d ms=%.3f"),Key,(FPlatformTime::Seconds()-Started)*1000.);
}
void AVoyagerSettlement::RemoveDetails(FVoyagerSettlementRecord& City)
{
    const double Started=FPlatformTime::Seconds();
    City.Colliders.RemoveAll([&City](const TObjectPtr<UPrimitiveComponent>& Component)
    {
        return !IsValid(Component) || City.Details.Contains(Component.Get());
    });
    City.HomeMeshes = {};
    City.FurnishedFloors.Reset();
    City.HomeUses.Reset();
    City.InteriorLights.Empty();
    City.StreetLights.Empty();
    City.StreetLightPositions.Empty();
    City.Fixtures.Empty();City.BrokenLamps.Empty();
    Dispose(this,City.Details);
    City.Pieces.RemoveAll([](const auto& Piece){return !Piece.Mesh.IsValid();});
    // Furniture fragments went with the details. Everything is presented again when they return.
    City.FragmentMeshes.RemoveAll([](const FVoyagerFragmentMesh& Entry){return !Entry.Mesh.IsValid()||!Entry.Source.IsValid();});
    for(auto It=City.Fragments.CreateIterator();It;++It)if(!It->Value.Mesh.IsValid())It.RemoveCurrent();
    City.PresentedDamage.Reset();City.PresentedOpenings.Reset();City.BreakableFor=INDEX_NONE;City.BuildingPiecesFor=INDEX_NONE;
    City.PendingRebuilds.Reset();City.PendingKeys.Reset();City.PendingCursor=0;
    City.DamageRevision=0;
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBenchmark")))UE_LOG(LogTemp,Display,TEXT("VOYAGER REMOVE DETAIL ms=%.3f"),(FPlatformTime::Seconds()-Started)*1000.);
}
void AVoyagerSettlement::UpdateInteriorLights()
{
    // Shared pools allow at most twelve active lights across every city: eight
    // interior lights and four street lamps following the local players.
    struct FLightCandidate { int32 Key, Building; double Distance; int32 Floor=0; };
    TArray<FLightCandidate> Candidates;
    TArray<FLightCandidate> StreetCandidates;
    TArray<FVector> Views;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        if (const APlayerController* PC = It->Get(); PC && PC->IsLocalController() && PC->GetPawn()) Views.Add(PC->GetPawn()->GetActorLocation());
    for (auto& Pair : Cities)
    {
        for (UPointLightComponent* Light : Pair.Value.InteriorLights) if (IsValid(Light)) Light->SetVisibility(false);
        for (UPointLightComponent* Light : Pair.Value.StreetLights) if (IsValid(Light)) Light->SetVisibility(false);
        if (!Pair.Value.StreetLights.IsEmpty())
            for (int32 Index = 0; Index < Pair.Value.StreetLightPositions.Num(); ++Index)
            {
                if (Pair.Value.BrokenLamps.IsValidIndex(Index) && Pair.Value.BrokenLamps[Index]) continue;
                double Distance = TNumericLimits<double>::Max();
                for (FVector View : Views) Distance = FMath::Min(Distance,FVector::DistSquared(View,Pair.Value.StreetLightPositions[Index]));
                if (Distance < FMath::Square(7500.0)) StreetCandidates.Add({Pair.Key,Index,Distance});
            }
        if (Pair.Value.InteriorLights.IsEmpty()) continue;
        for (int32 Index = 0; Index < Pair.Value.BuildingInfo.Num(); ++Index)
        {
            const auto& B=Pair.Value.BuildingInfo[Index];
            TSet<int32> SeenFloors;
            for(FVector View:Views)
            {
                const int32 Level=FMath::Clamp(FMath::FloorToInt(FVector::DotProduct(View-B.Floor,B.Up)/RoomHeight),0,B.FloorCount-1);
                if(auto Damage=AVoyagerDestruction::Find(GetWorld());Damage&&Level>=AVoyagerDestruction::SurvivingFloors(Damage->FindDamage(BuiltSystem,Voyager::CityPlanet(BuiltSystem,Pair.Key),Voyager::CitySite(BuiltSystem,Pair.Key),Index),B.FloorCount))continue;
                if(SeenFloors.Contains(Level))continue;SeenFloors.Add(Level);
                const double Distance=FVector::DistSquared(View,B.InteriorPoint+B.Up*(Level*RoomHeight));
                if(Distance<FMath::Square(10000.0))Candidates.Add({Pair.Key,Index,Distance,Level});
            }
        }
    }
    Candidates.Sort([](const FLightCandidate& A,const FLightCandidate& B) { return A.Distance < B.Distance; });
    TMap<int32,int32> Assigned;
    for (int32 Index = 0; Index < FMath::Min(8,Candidates.Num()); ++Index)
    {
        const FLightCandidate& Candidate = Candidates[Index];
        FVoyagerSettlementRecord& City = Cities.FindChecked(Candidate.Key);
        int32& LightIndex = Assigned.FindOrAdd(Candidate.Key);
        if (!City.InteriorLights.IsValidIndex(LightIndex)) continue;
        UPointLightComponent* Light = City.InteriorLights[LightIndex++];
        const FVoyagerBuildingInfo& Building = City.BuildingInfo[Candidate.Building];
        Light->SetWorldLocation(Building.Floor + Building.Up * (350+Candidate.Floor*RoomHeight));
        Light->SetLightColor(Building.Role == 1 ? FLinearColor(.78f,.88f,1.f) : FLinearColor(1.f,.78f,.53f));
        Light->SetVisibility(true);
    }
    StreetCandidates.Sort([](const FLightCandidate& A,const FLightCandidate& B) { return A.Distance < B.Distance; });
    Assigned.Empty();
    for (int32 Index = 0; Index < FMath::Min(4,StreetCandidates.Num()); ++Index)
    {
        const FLightCandidate& Candidate = StreetCandidates[Index];
        FVoyagerSettlementRecord& City = Cities.FindChecked(Candidate.Key);
        int32& LightIndex = Assigned.FindOrAdd(Candidate.Key);
        if (!City.StreetLights.IsValidIndex(LightIndex)) continue;
        UPointLightComponent* Light = City.StreetLights[LightIndex++];
        Light->SetWorldLocation(City.StreetLightPositions[Candidate.Building]);
        Light->SetVisibility(true);
    }
}
void AVoyagerSettlement::Refresh()
{
    const AVoyagerState* State = GetWorld()->GetGameState<AVoyagerState>();
    if (!State) return;
    if (BuiltSystem != State->SystemSeed) { ClearAll(); BuiltSystem = State->SystemSeed; }
    TArray<FVector> Views;
    TArray<FVector,TInlineAllocator<4>> Velocities;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        const APlayerController* PC = It->Get();
        if (PC && (HasAuthority() || PC->IsLocalController()))
            if (const APawn* Pawn = PC->GetPawn())
            {
                Views.Add(Pawn->GetActorLocation());
                Velocities.Add(Pawn->GetVelocity());
            }
    }
    if (Views.IsEmpty()) return;
    // Retain only a district with collision and furnishings. The closest
    // projected view wins, including on a listen server with several pilots.
    int32 ReturnKey=INDEX_NONE;
    double BestOffset=ReturnFootprint;
    if (GetNetMode()!=NM_DedicatedServer)
        for (const auto& Pair:Cities)
        {
            if (!Pair.Value.bCollisionActive || Pair.Value.Details.IsEmpty()) continue;
            const int32 Planet=Voyager::CityPlanet(BuiltSystem,Pair.Key);
            const FVector Up=SiteDirection(BuiltSystem,Planet,Voyager::CitySite(BuiltSystem,Pair.Key));
            const FVector Pad=Voyager::SurfacePoint(BuiltSystem,Planet,Up);
            for (const FVector& View:Views)
            {
                const double Height=FVector::DotProduct(View-Pad,Up);
                if (Height<25000. || Height>ReturnHeight) continue;
                const double Offset=FVector::VectorPlaneProject(View-Pad,Up).Size();
                if (Offset<BestOffset || (Offset==BestOffset && Pair.Key<ReturnKey))
                {BestOffset=Offset;ReturnKey=Pair.Key;}
            }
        }
    struct FCandidate { int32 Key; double Distance; bool Approach=false; };
    TArray<FCandidate> Wanted;
    for (int32 Planet = 0; Planet < Voyager::PlanetCount; ++Planet)
        for (int32 Site = 0; Site < Voyager::CitySiteCount(BuiltSystem,Planet); ++Site)
        {
            const int32 Key = Planet * SitesPerPlanet + Site;
            const FVector Position = Voyager::SurfacePoint(BuiltSystem,Planet,SiteDirection(BuiltSystem,Planet,Site));
            double Distance = TNumericLimits<double>::Max();
            for (FVector View : Views) Distance = FMath::Min(Distance,FVector::Dist(View,Position));
            // The 416 m home districts only need a local stream. Keep hysteresis
            // at each boundary so a hovering ship does not churn whole blocks.
            const double Range = Voyager::IsCityPlanet(BuiltSystem,Planet)
                ? (Cities.Contains(Key) ? 115000. : 95000.)
                : (GetNetMode() == NM_DedicatedServer ? CollisionExit : Cities.Contains(Key) ? CoreExit : CoreEnter);
            bool Approach=false;
            if(GetNetMode()!=NM_DedicatedServer && Distance<ApproachHeight && Distance>HomePhysicsRequired)
            {
                const FVector Up=SiteDirection(BuiltSystem,Planet,Site);
                for(int32 I=0;I<Views.Num();++I)
                {
                    const FVector Delta=Views[I]-Position;
                    if(Delta.SizeSquared()<FMath::Square(ApproachHeight) &&
                       FVector::DotProduct(Delta,Up)>25000. && FVector::DotProduct(Velocities[I],Up)<-100. &&
                       FVector::VectorPlaneProject(Delta,Up).SizeSquared()<FMath::Square(ApproachFootprint))
                    {Approach=true;break;}
                }
            }
            if (Distance <= Range || Approach) Wanted.Add({Key,Distance,Approach});
        }
    Wanted.Sort([](const FCandidate& A,const FCandidate& B) { return A.Distance == B.Distance ? A.Key < B.Key : A.Distance < B.Distance; });
    if (Wanted.Num() > MaxCities) Wanted.SetNum(MaxCities);
    if(ReturnKey!=INDEX_NONE && Wanted.Num()<MaxCities &&
       !Wanted.ContainsByPredicate([ReturnKey](const FCandidate& C){return C.Key==ReturnKey;}))
        Wanted.Add({ReturnKey,TNumericLimits<double>::Max()});
    TSet<int32> Keep;
    for (const FCandidate& Candidate : Wanted) Keep.Add(Candidate.Key);
    TArray<int32> Existing;
    Cities.GetKeys(Existing);
    for (int32 Key : Existing) if (!Keep.Contains(Key))
    {
        // After leaving the pad's column, retire the static bodies over
        // multiple frames. A quick reversal can reuse the remaining batches.
        auto& Leaving=Cities.FindChecked(Key);
        Leaving.bCollisionActive=false;
        if(GetNetMode()!=NM_DedicatedServer && HasLiveCollision(Leaving))
            continue;
        RemoveCity(Key);
    }
    bool bBuiltCore = false, bBuiltDetails = false;
    for (const FCandidate& Candidate : Wanted)
    {
        if (!Cities.Contains(Candidate.Key))
        {
            if (bBuiltCore) continue;
            if(Cities.Num()>=MaxCities)
            {
                // Off-screen retirements never deny a nearby player collision.
                if(Candidate.Distance>HomePhysicsRequired)continue;
                for(int32 Key:Existing)if(!Keep.Contains(Key)&&Cities.Contains(Key)){RemoveCity(Key);break;}
                if(Cities.Num()>=MaxCities)continue;
            }
            BuildCity(Candidate.Key); bBuiltCore = true;
        }
        FVoyagerSettlementRecord& City = Cities.FindChecked(Candidate.Key);
        const bool Home=BuiltSystem==Voyager::HomeSystem;
        const double PhysicsRange = Home
            ? (City.bCollisionActive ? HomePhysicsExit : HomePhysicsEnter)
            : (City.bCollisionActive ? CollisionExit : CollisionEnter);
        const bool Warm=Candidate.Key==ReturnKey || Candidate.Approach;
        City.bCollisionActive=Warm || Candidate.Distance<PhysicsRange;
        const bool Immediate=Candidate.Distance<HomePhysicsRequired || GetNetMode()==NM_DedicatedServer;
        const double Exit=Home ? HomeDetailExit : DetailExit;
        // Details share the collision budget. A sideways move from orbit to
        // an adjoining park can leave the shell active. Wait for all static
        // bodies to retire before releasing the meshes that own them.
        if (!Warm && !City.Details.IsEmpty() && Candidate.Distance>Exit &&
            !City.bCollisionActive && !HasLiveCollision(City))
            RemoveDetails(City);
        const bool NeedDetail=Candidate.Distance<(Home ? HomeDetailEnter : DetailEnter) ||
            (Candidate.Approach && Candidate.Distance<ApproachDetailHeight);
        if(City.Details.IsEmpty() && NeedDetail && (!bBuiltDetails || Immediate))
        {
            BuildDetails(Candidate.Key); bBuiltDetails=true;
        }
        if(Immediate)StreamCollision(City,true);
        if (!City.FurnishedFloors.IsEmpty() && City.PendingCursor >= City.PendingRebuilds.Num())
        {
            for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
            {
                const APlayerController* PC = It->Get();
                if (PC && (HasAuthority() || PC->IsLocalController()))
                    if (const auto* Walker = Cast<AVoyagerCharacter>(PC->GetPawn()))
                    {
                        FVector Focus=Walker->GetActorLocation();
                        // Furnish the destination instead of constructing eight homes
                        // on every floor as an express car passes through it.
                        if(const auto* Lift=AVoyagerLifts::ForPawn(Walker))
                            for(int32 Car=0;Car<Lift->Cars.Num();++Car)
                                if(Lift->Cars[Car].Riders.Contains(Walker))
                                    Focus=Lift->Landing(Car,Lift->Cars[Car].To);
                        FurnishNearbyHomes(City,Candidate.Key,Focus);
                    }
            }
        }
    }
    RefreshLifts(Views);
}

bool AVoyagerSettlement::SetLiftLanding(int32 Key,int32 Building,int32 Car,int32 Floor,bool Open)
{
    auto* Record=Cities.Find(Key);
    if(!Record)return false;
    const int32* First=Record->LiftDoors.Find(FIntVector(Building,Car,Floor));
    if(!First||!Record->Pieces.IsValidIndex(*First+1))return false;
    for(int32 I=0;I<2;++I)
    {
        const auto& Leaf=Record->Pieces[*First+I];
        if(Leaf.bHidden||!Leaf.Mesh.IsValid())continue;
        auto T=Leaf.Original;
        if(Open)T.SetScale3D(FVector::ZeroVector);
        Leaf.Mesh->UpdateInstanceTransform(Leaf.Instance,T,false,true,true);
    }
    return true;
}

void AVoyagerSettlement::RefreshLifts(const TArray<FVector>& Views)
{
    if(GetNetMode()==NM_Client)return;
    TArray<FIntPoint> Wanted;
    if(BuiltSystem==Voyager::HomeSystem)for(const FVector& View:Views){
        double Best=30000.;FIntPoint Key(INDEX_NONE,INDEX_NONE);
        for(const auto& City:Cities)for(const auto& B:City.Value.BuildingInfo)if(AVoyagerLifts::Supports(B)){
            const FVector Local=B.Rotation.UnrotateVector(View-B.Floor);
            const double DX=FMath::Max(0.,FMath::Abs(Local.X)-B.Width*.5),DY=FMath::Max(0.,FMath::Abs(Local.Y)-B.Depth*.5);
            const double DZ=FMath::Max(0.,FMath::Max(-Local.Z,Local.Z-B.Height));const double Distance=FVector(DX,DY,DZ).Size();
            const FIntPoint Candidate(City.Key,B.Index);
            if(Distance<Best||(Distance==Best&&(Candidate.X<Key.X||(Candidate.X==Key.X&&Candidate.Y<Key.Y)))){Best=Distance;Key=Candidate;}}
        if(Key.X!=INDEX_NONE)Wanted.AddUnique(Key);}
    for(int32 I=Lifts.Num()-1;I>=0;--I){auto* Lift=Lifts[I].Get();if(!IsValid(Lift)){Lifts.RemoveAt(I);continue;}
        if(!Wanted.Contains(FIntPoint(Lift->City,Lift->Building))&&!Lift->Occupied()){Lift->Destroy();Lifts.RemoveAt(I);}}
    for(const FIntPoint Key:Wanted){if(Lifts.Num()>=4)break;bool Exists=false;for(auto Lift:Lifts)if(Lift->City==Key.X&&Lift->Building==Key.Y)Exists=true;if(Exists)continue;
        FVoyagerBuildingInfo B;if(!GetBuildingInfo(BuiltSystem,0,Key.X,Key.Y,B))continue;
        const FTransform Transform(B.Rotation,B.Floor);auto* Lift=GetWorld()->SpawnActorDeferred<AVoyagerLifts>(AVoyagerLifts::StaticClass(),Transform,this,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        Lift->City=Key.X;Lift->Building=Key.Y;Lift->FinishSpawning(Transform);Lifts.Add(Lift);}
}

void AVoyagerSettlement::BuildCity(int32 Key)
{
    if (Cities.Contains(Key) || Cities.Num() >= MaxCities) return;
    const double BuildStarted = FPlatformTime::Seconds();
    FVoyagerSettlementRecord& City = Cities.Add(Key);
    const int32 Planet = Voyager::CityPlanet(BuiltSystem,Key), Site = Voyager::CitySite(BuiltSystem,Key);
    const FCityFrame Frame = CityFrame(BuiltSystem,Planet,Site);
    const FCityPalette Colors = Palette(Voyager::Biome(BuiltSystem,Planet));
    const FString Name = FString::Printf(TEXT("Settlement_%d_%d_"),BuiltSystem,Key);
    const bool Capital=Voyager::IsCityPlanet(BuiltSystem,Planet);
    using VoyagerArchitecture::EForm;
    UInstancedStaticMeshComponent* Finishes[4]={};
    UInstancedStaticMeshComponent* Porcelain=nullptr;
    UInstancedStaticMeshComponent* Spandrel=nullptr;
    if(Capital)
    {
        const FLinearColor Tints[]={{.69f,.21f,.073f},{.044f,.29f,.29f},{.69f,.49f,.205f},{.15f,.215f,.32f}};
        for(int32 I=0;I<4;++I)
        {
            Finishes[I]=Instances(this,City,false,Name+FString::Printf(TEXT("Enamel%d"),I),TEXT("Cube"),Frame.Origin,Tints[I],false,false,true,0);
            Finishes[I]->ComponentTags.Add(BreakableTag);
        }
        Porcelain=Instances(this,City,false,Name+TEXT("Ivory"),TEXT("Cube"),Frame.Origin,FLinearColor(.85f,.80f,.66f),false,false,true,0);
        Spandrel=Instances(this,City,false,Name+TEXT("Shale"),TEXT("Cube"),Frame.Origin,FLinearColor(.042f,.078f,.105f),false,false,true,0);
        for(auto* M:{Porcelain,Spandrel})M->ComponentTags.Add(BreakableTag);
    }
    // Belts, pilasters and parapets are solid render in muted, biome-tinted stone. On the
    // windowed facade material these thin pieces drew miniature window grids that read
    // as grilles from the street.
    const FLinearColor TrimTint = FMath::Lerp(Colors.Wall,FLinearColor(.56f,.55f,.52f),.6f);
    const FLinearColor AccentTint = FMath::Lerp(Colors.Secondary,FLinearColor(.28f,.29f,.29f),.5f);
    auto* Hull = Instances(this,City,false,Name + TEXT("Towers"),TEXT("Cube"),Frame.Origin,TrimTint,false,false,true,0);
    auto* Upper = Instances(this,City,false,Name + TEXT("TieredTowers"),TEXT("Cube"),Frame.Origin,AccentTint,false,false,true,0);
    auto* Base = Instances(this,City,false,Name + TEXT("Foundations"),TEXT("Cube"),Frame.Origin,Colors.Base,false,false,true);
    auto* Roofs = Instances(this,City,false,Name + TEXT("RoofCaps"),TEXT("Cube"),Frame.Origin,Colors.Roof,false,false,true);
    auto* Roads = Instances(this,City,false,Name + TEXT("Roads"),TEXT("Cube"),Frame.Origin,Colors.Road,false,false,true);
    const FLinearColor WalkTint(FMath::Min(1.f,Colors.Base.R * 1.7f + .07f),
        FMath::Min(1.f,Colors.Base.G * 1.7f + .07f),FMath::Min(1.f,Colors.Base.B * 1.7f + .07f));
    auto* Walks = Instances(this,City,false,Name + TEXT("Sidewalks"),TEXT("Cube"),Frame.Origin,WalkTint,false,false,true);
    auto* Plazas = Instances(this,City,false,Name + TEXT("Plazas"),TEXT("Cylinder"),Frame.Origin,Colors.Base,false,false,true);
    // Rubble stays where storeys fell: concrete boxes players can climb, added as buildings collapse.
    City.RubbleMesh = Instances(this,City,false,Name + TEXT("Rubble"),TEXT("Cube"),Frame.Origin,FLinearColor(.50f,.49f,.46f),false,false,true,0);
    City.Rubble.Empty(); City.PresentedStanding.Empty();
    auto* Silhouette = Instances(this,City,false,Name + TEXT("SpireTops"),TEXT("Cylinder"),Frame.Origin,Colors.Secondary,false,false);
    auto* Beacons = Instances(this,City,false,Name + TEXT("RoofBeacons"),TEXT("Sphere"),Frame.Origin,Colors.Glow,true);
    // One open batch per finish. Subsequent batches share its tinted material.
    UInstancedStaticMeshComponent* WallFinishes[VoyagerCityPlan::WallFinishCount] = {};
    auto WallsFor = [&](int32 Finish) -> UInstancedStaticMeshComponent*
    {
        Finish = FMath::Clamp(Finish,0,VoyagerCityPlan::WallFinishCount - 1);
        if (!WallFinishes[Finish])
        {
            WallFinishes[Finish] = Instances(this,City,false,Name + FString::Printf(TEXT("RoomWalls%d"),Finish),TEXT("Cube"),
                Frame.Origin,WallFinishColour(Finish),false,Voyager::IsCityPlanet(BuiltSystem,Planet),true,Voyager::IsCityPlanet(BuiltSystem,Planet)?INDEX_NONE:0);
            WallFinishes[Finish]->ComponentTags.Add(BreakableTag);
        }
        return WallFinishes[Finish];
    };
    auto* Floors = Instances(this,City,false,Name + TEXT("RoomFloors"),TEXT("Cube"),Frame.Origin,FLinearColor(.31f,.32f,.30f),false,false,true,4);
    auto* WindowFrames = Instances(this,City,false,Name + TEXT("WindowFrames"),TEXT("Cube"),Frame.Origin,FLinearColor(.085f,.11f,.12f),false,false,false,2);
    auto* Rails = Instances(this,City,false,Name + TEXT("StairRailings"),TEXT("Cube"),Frame.Origin,FLinearColor(.085f,.11f,.12f),false,false,true,2);
    auto* Glass = Instances(this,City,false,Name + TEXT("WindowGlass"),TEXT("Cube"),Frame.Origin,FLinearColor(.13f,.22f,.24f),false,false,true);
    Glass->ComponentTags.Add(TEXT("VoyagerGlass"));
    if(auto* GlassMaterial=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerGlass.M_VoyagerGlass")))Glass->SetMaterial(0,GlassMaterial);
    else Glass->SetVisibility(false); // Keep the aperture clear if appearance assets are unavailable.
    Glass->SetCastShadow(false);Glass->SetCullDistances(18000,26000);
    auto* StairTreads = Instances(this,City,false,Name + TEXT("StairTreads"),TEXT("Cube"),Frame.Origin,FLinearColor(.34f,.35f,.33f),false,false,false,4);
    auto* StairCollision = Instances(this,City,false,Name + TEXT("StairSupports"),TEXT("Cube"),Frame.Origin,Colors.Base,false,false,true);
    StairCollision->SetVisibility(false);StairCollision->SetCastShadow(false);
    // Door leaves animate, so they live in small movable components of their own. None
    // collides: the doorway stays clear for movement sweeps, routes and sight tests.
    auto* DoorWood = Instances(this,City,false,Name + TEXT("DoorWood"),TEXT("Cube"),Frame.Origin,FLinearColor(.26f,.15f,.08f),false,false,false,1,true);
    auto* LiftPanels=Capital?Instances(this,City,false,Name+TEXT("LiftPanels"),TEXT("Cube"),Frame.Origin,
        FLinearColor(.40f,.31f,.19f),false,false,true,2,true):nullptr;
    if(LiftPanels)LiftPanels->ComponentTags.Add(BreakableTag);
    auto* DoorMetal = Instances(this,City,false,Name + TEXT("DoorMetal"),TEXT("Cube"),Frame.Origin,FLinearColor(.10f,.12f,.13f),false,false,false,2,true);
    auto* DoorGlass = Instances(this,City,false,Name + TEXT("DoorGlass"),TEXT("Cube"),Frame.Origin,FLinearColor(.13f,.22f,.24f),false,false,false,INDEX_NONE,true);
    if(auto* GlassMaterial=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerGlass.M_VoyagerGlass")))DoorGlass->SetMaterial(0,GlassMaterial);
    DoorGlass->SetCastShadow(false);
    DoorGlass->ComponentTags.Add(TEXT("VoyagerGlass"));
    // Every part of a building can be shot apart, down to its foundation. Roads, plazas and
    // skybridges belong to no building and stay whole.
    for (UInstancedStaticMeshComponent* Mesh : {Hull,Upper,Base,Roofs,Silhouette,Beacons,Floors,WindowFrames,Rails,Glass,
        StairTreads,StairCollision,DoorWood,DoorMetal,DoorGlass})
        Mesh->ComponentTags.Add(BreakableTag);
    const TArray<FBuilding> Plan = BuildingPlan(BuiltSystem,Planet,Site);
    City.Buildings = Plan.Num();
    for (int32 Index = 0; Index < Plan.Num(); ++Index)
    {
        const FBuilding& B = Plan[Index];
        const FBuildingBase F = Foundation(Frame,B);
        FVoyagerBuildingInfo Info;
        GetBuildingInfo(BuiltSystem,Planet,Site,Index,Info);
        City.BuildingInfo.Add(Info);
        FPieceCapture Capture(City,Index);
        for(auto** Mesh:{&Hull,&Upper,&Floors,&Rails,&Glass,&StairCollision,&Roofs})
            NextBatch(this,City,*Mesh,Index,false);
        NextBatch(this,City,WallFinishes[FMath::Clamp(int32(B.WallFinish),0,VoyagerCityPlan::WallFinishCount-1)],Index,false);
        Add(Base,F.Ground + F.Up * (F.Top + F.Bottom) * .5,FVector(B.Width + 450,B.Depth + 450,F.Top - F.Bottom),F.Rotation);
        const FVector Floor = F.Floor();
        const FVector X = F.Rotation.GetAxisX(), Y = F.Rotation.GetAxisY();
        auto Place = [&](UInstancedStaticMeshComponent* Mesh, double LX, double LY, double LZ, FVector Size)
        { Add(Mesh,Floor + X * LX + Y * LY + F.Up * LZ,Size,F.Rotation); };
        const auto Design=VoyagerArchitecture::Design(SiteSeed(BuiltSystem,Planet,Site),Index,B.Role);
        if(Capital)
        {
            NextBatch(this,City,Finishes[Design.Finish],Index,false);
            NextBatch(this,City,Porcelain,Index,false);
            NextBatch(this,City,LiftPanels,Index,false);
            NextBatch(this,City,Spandrel,Index,false);
        }
        auto* Enamel=Finishes[Design.Finish];
        const int32 FloorCount=Storeys(B);
        const double BuildingHeight=FloorCount*RoomHeight;
        const bool WithLifts=Capital&&AVoyagerLifts::Supports(Info);
        const double FrontY=-B.Depth*.5;
        const double SX0=StairMinX(B),SX1=StairMaxX(B),SY0=StairStartY(B),SY1=StairEndY(B);
        // Facade module and per-building trim. The module follows the building's use; the
        // trim keeps two neighbours of the same use from being the same building twice.
        const VoyagerCityPlan::EFacade Facade=B.Facade;
        const uint32 Trim=Voyager::Hash(uint32(Voyager::PlanetSeed(BuiltSystem,Planet))
            ^uint32(Site*7717+Index*104729)^0x5bf03635u);
        const double BeltHeight=54.0+double(Trim%5)*13.0;
        const double BeltDepth=18.0+double((Trim>>4)%4)*6.0;
        const bool bParapet=Facade==VoyagerCityPlan::EFacade::RowHouse||Facade==VoyagerCityPlan::EFacade::Civic;
        UInstancedStaticMeshComponent* const InteriorWalls=WallsFor(B.WallFinish);
        auto Segment=[&](UInstancedStaticMeshComponent* Mesh,FVector A,FVector C,double Width,double Thickness)
        {
            A=Floor+F.Rotation.RotateVector(A);C=Floor+F.Rotation.RotateVector(C);
            const FQuat Rotation=FRotationMatrix::MakeFromXZ((C-A).GetSafeNormal(),F.Up).ToQuat();
            Add(Mesh,(A+C)*.5,FVector((C-A).Size(),Width,Thickness),Rotation);
        };
        Place(Floors,0,0,-3,FVector(B.Width + 448,B.Depth + 448,6));
        // Every visible storey is hollow. Four slabs leave the same switchback
        // opening on each level; the last landing opens onto a guarded roof.
        for(int32 Level=0;Level<FloorCount;++Level)
        {
            const double Z=Level*RoomHeight,Ceiling=(Level+1)*RoomHeight;
            auto* Slab=Level+1==FloorCount?Roofs:Floors;
            const double Cut=Capital?Design.Retreat(Level,FloorCount,B.Depth):0.;
            const double Rear=B.Depth*.5-Cut,Mid=-Cut*.5,Depth=B.Depth-Cut;
            // Slabs bridge the three solid spans between the two wells.
            // The final slab is continuous above both cars, even without a presenter.
            const double Inset=WithLifts && Level+1<FloorCount?AVoyagerLifts::Sill:0.;
            if(Inset>0)
            {
                const double Edge=AVoyagerLifts::Axis+AVoyagerLifts::HalfWell;
                const double Inner=AVoyagerLifts::Axis-AVoyagerLifts::HalfWell;
                for(int32 Side:{-1,1})
                    Place(Slab,Side*(B.Width*.5+Edge)*.5,FrontY+Inset*.5,Ceiling-10,FVector(B.Width*.5-Edge,Inset,20));
                Place(Slab,0,FrontY+Inset*.5,Ceiling-10,FVector(Inner*2,Inset,20));
            }
            Place(Slab,(-B.Width*.5+SX0)*.5,Mid+Inset*.5,Ceiling-10,FVector(SX0+B.Width*.5,Depth-Inset,20));
            Place(Slab,(SX1+B.Width*.5)*.5,Mid+Inset*.5,Ceiling-10,FVector(B.Width*.5-SX1,Depth-Inset,20));
            Place(Slab,(SX0+SX1)*.5,(FrontY+Inset+SY0)*.5,Ceiling-10,FVector(SX1-SX0,SY0-FrontY-Inset,20));
            Place(Slab,(SX0+SX1)*.5,(SY1+Rear)*.5,Ceiling-10,FVector(SX1-SX0,Rear-SY1,20));
            // Punched openings: a solid pier on every bay boundary, half piers at the ends, so
            // each wall reads as masonry with windows rather than a continuous glass ribbon.
            // Piers stand proud of the frames outside and flush with the room inside, so the
            // frames show only as sills and heads within each opening. Shop ground floors
            // keep full storefront glazing with slim posts.
            auto WindowWall=[&](bool AlongX,double Center,double Span,double Fixed,bool bStorefront)
            {
                auto Part=[&](UInstancedStaticMeshComponent* Mesh,double H,FVector Size)
                {Place(Mesh,AlongX?Center:Fixed,AlongX?Fixed:Center,Z+H,AlongX?Size:FVector(Size.Y,Size.X,Size.Z));};
                const bool Ribbon=Capital && (Design.Form==EForm::Lantern || Design.Form==EForm::Sail || bStorefront);
                const double Sill=Ribbon?64.:120.,Head=Ribbon?378.:310.,Pane=(Sill+Head)*.5;
                auto* Cladding=Capital && (Design.Form==EForm::Meridian || Ribbon)?Spandrel:InteriorWalls;
                Part(Cladding,Sill*.5,FVector(Span,36,Sill));
                Part(Cladding,(RoomHeight+Head)*.5,FVector(Span,36,RoomHeight-Head));
                Part(Glass,Pane,FVector(FMath::Max(2.,Span-24.),8,Head-Sill-4.));
                Part(WindowFrames,Sill,FVector(Span+10,52,16));
                Part(WindowFrames,Head,FVector(Span+10,52,16));
                const VoyagerCityPlan::FWindowBays Bays=VoyagerCityPlan::WindowBaysFor(Facade,Span,bStorefront||Ribbon);
                const double Outward=Fixed<0?-1.0:1.0;
                auto Upright=[&](UInstancedStaticMeshComponent* Mesh,double At,double Offset,double Width,double Gauge,double Height)
                {Place(Mesh,AlongX?At:Fixed+Offset,AlongX?Fixed+Offset:At,Z+Pane,AlongX?FVector(Width,Gauge,Height):FVector(Gauge,Width,Height));};
                for(int32 Post=0;Post<=Bays.Count;++Post)
                {
                    const double Axis=Center-Span*.5+Bays.BayCm*Post;
                    if(Bays.PierCm<=0){Upright(WindowFrames,Axis,0,Ribbon?15.:28.,48,Head-Sill);continue;}
                    const bool bEnd=Post==0||Post==Bays.Count;
                    const double Width=bEnd?Bays.PierCm*.5:Bays.PierCm;
                    const double At=Post==0?Axis+Width*.5:Post==Bays.Count?Axis-Width*.5:Axis;
                    Upright(InteriorWalls,At,Outward*5,Width,46,206);
                    if(Bays.bMullion&&Post<Bays.Count)Upright(WindowFrames,Axis+Bays.BayCm*.5,0,10,30,190);
                }
            };
            const bool bShopFloor=Level==0&&Facade==VoyagerCityPlan::EFacade::Shopfront;
            for(int32 Side:{-1,1})WindowWall(false,Mid,Depth,Side*B.Width*.5,bShopFloor);
            WindowWall(true,0,B.Width,Rear,false);
            if(WithLifts)
            {
                // Solid shaft backs replace the two old holes in the facade.
                // Both portals face inward across the common cross corridor.
                const double Inside=AVoyagerLifts::Axis-130.,Outside=AVoyagerLifts::Axis+130.;
                if(Level==0)
                {
                    for(int32 Side:{-1,1})
                        WindowWall(true,Side*(Inside+DoorWidth*.5)*.5,Inside-DoorWidth*.5,FrontY,bShopFloor);
                    Place(InteriorWalls,0,FrontY,Z+(RoomHeight+DoorHeight)*.5,FVector(DoorWidth,36,RoomHeight-DoorHeight));
                }
                else WindowWall(true,0,Inside*2,FrontY,false);
                for(int32 Car=0;Car<2;++Car)
                {
                    const double Axis=AVoyagerLifts::CarX(Car);
                    WindowWall(true,(Car?1:-1)*(B.Width*.5+Outside)*.5,B.Width*.5-Outside,FrontY,bShopFloor);
                    Place(Spandrel,Axis,FrontY,Z+240,FVector(260,44,480));
                    for(int32 Side:{-1,1})
                    {
                        Place(InteriorWalls,Axis+Side*120,FrontY+117,Z+230,FVector(20,190,460));
                        Place(Spandrel,Axis+Side*102,FrontY+204,Z+128,FVector(56,16,256));
                        Place(WindowFrames,Axis+Side*78,FrontY+214,Z+128,FVector(8,6,256));
                    }
                    Place(InteriorWalls,Axis,FrontY+204,Z+358,FVector(260,16,204));
                    Place(Spandrel,Axis,FrontY+215,Z+273,FVector(260,10,34));
                    Place(Porcelain,Axis,FrontY+223,Z+259,FVector(154,8,6));
                    Place(Enamel,Axis+(Car?-100:100),FrontY+217,Z+133,FVector(19,10,55));
                    City.LiftDoors.Add(FIntVector(Index,Car,Level),City.Pieces.Num());
                    for(int32 Side:{-1,1})
                        Place(LiftPanels,Axis+Side*37,FrontY+204,Z+128,FVector(73.8,10,256));
                }
                // Enclose the stair flights. Their two mouths open onto the
                // same cross aisle and do not intersect apartment entrances.
                Place(InteriorWalls,SX0-16,(SY0+SY1)*.5,Z+230,FVector(20,SY1-SY0,460));
                Place(InteriorWalls,(SX0+SX1)*.5,SY1+16,Z+230,FVector(SX1-SX0+48,20,460));
            }
            else if(Level==0)
            {
                const double Wing=(B.Width-DoorWidth)*.5;
                for(int32 Side:{-1,1})
                {
                    WindowWall(true,Side*(DoorWidth*.5+Wing*.5),Wing,-B.Depth*.5,bShopFloor);
                    Place(WindowFrames,Side*(DoorWidth*.5+12),-B.Depth*.5-4,DoorHeight*.5,FVector(24,56,DoorHeight));
                }
                Place(InteriorWalls,0,-B.Depth*.5,(RoomHeight+DoorHeight)*.5,FVector(DoorWidth,36,RoomHeight-DoorHeight));
                Place(WindowFrames,0,-B.Depth*.5-4,DoorHeight,FVector(DoorWidth+48,56,24));
            }
            else WindowWall(true,0,B.Width,-B.Depth*.5,false);
            if(Capital)
            {
                const double Face=-B.Depth*.5,Half=B.Width*.5;
                const bool Light=Design.Form==EForm::Lantern || Design.Form==EForm::Sail;
                auto* TrimMesh=Light?Porcelain:Enamel;
                Place(TrimMesh,0,Rear+36,Ceiling-24,FVector(B.Width+120,92,54));
                Place(TrimMesh,0,Face-38,Ceiling-24,FVector(B.Width+120,96,54));
                for(int32 Side:{-1,1})
                {
                    const double Edge=Side*(Half+54);
                    Place(TrimMesh,Edge,Mid,Ceiling-23,FVector(108,Depth+80,52));
                    Place(Enamel,Side*(Half-84),Face-62,Z+RoomHeight*.5,FVector(90,120,RoomHeight));
                    switch(Design.Form)
                    {
                    case EForm::Meridian:
                    {
                        const double Span=(Level%2?-1.:1.)*Depth*.24;
                        for(int32 Panel:{-1,1})
                        {
                            const double Axis=Mid+Panel*Depth*.247;
                            Segment(Porcelain,FVector(Edge,Axis-Span,Z),FVector(Edge,Axis+Span,Ceiling),95,78);
                        }
                        break;
                    }
                    case EForm::Orchard:
                    {
                        const double Bay=Side*(Level%2?1.:-1.)*Depth*.162;
                        Place(Porcelain,Side*(Half+90),Bay,Ceiling-26,FVector(184,Depth*.62,50));
                        Place(Enamel,Side*(Half+165),Bay,Ceiling+36,FVector(38,Depth*.62,86));
                        Place(Spandrel,Side*(Half+70),Bay-Depth*.28,Z+RoomHeight*.5,FVector(140,68,RoomHeight));
                        break;
                    }
                    case EForm::Lantern:
                        for(int32 Fin=-2;Fin<=2;++Fin)
                            Place(Enamel,Edge,Mid+Depth*.21*Fin,Z+RoomHeight*.5,FVector(146,30,RoomHeight));
                        break;
                    case EForm::Foundry:
                        for(int32 Fin:{-1,1})
                            Place(Spandrel,Edge,Mid+Depth*.34*Fin,Z+RoomHeight*.5,FVector(165,156,RoomHeight));
                        Place(Enamel,Side*Half*.64,Rear+76,Ceiling-95,FVector(B.Width*.31,128,125));
                        break;
                    case EForm::Sail:
                        Segment(Enamel,FVector(Edge,Rear-Depth*.25,Z),FVector(Edge,Rear-Depth*.25-105,Ceiling),120,130);
                        Place(Porcelain,Side*Half*.87,Rear+56,Z+RoomHeight*.5,FVector(62,138,RoomHeight));
                        break;
                    case EForm::Cascade:
                        Place(Porcelain,Edge,Mid+Depth*.36,Z+RoomHeight*.5,FVector(155,78,RoomHeight));
                        if(Level+1<FloorCount && Design.Retreat(Level+1,FloorCount,B.Depth)>Cut)
                            Place(Spandrel,Side*Half*.5,Rear-12,Ceiling+54,FVector(Half,42,108));
                        break;
                    }
                }
            }
            else
            {
                // Facade belts and projecting pilasters provide depth without
                // filling the actual rooms with a second opaque building volume.
                for(int32 Side:{-1,1})
                {
                    Place(B.Style&1?Upper:Hull,0,Side*(B.Depth*.5+BeltDepth),Z+RoomHeight-10-BeltHeight*.5,FVector(B.Width+90,BeltDepth+8,BeltHeight));
                    Place(B.Style&1?Upper:Hull,Side*(B.Width*.5+BeltDepth),0,Z+RoomHeight-10-BeltHeight*.5,FVector(BeltDepth+8,B.Depth+90,BeltHeight));
                }
                switch(Facade)
                {
                case VoyagerCityPlan::EFacade::RowHouse:
                    // A narrow street face reads as a terrace with party-wall edges, not
                    // as a small tower with four corner columns.
                    for(int32 Side:{-1,1})
                        Place(Upper,Side*(B.Width*.5+10),-B.Depth*.5-6,Z+RoomHeight*.5,FVector(58,46,RoomHeight));
                    break;
                case VoyagerCityPlan::EFacade::Shed:
                    for(int32 Side:{-1,1})
                        Place(Hull,Side*(B.Width*.5+16),0,Z+RoomHeight*.5,FVector(34,B.Depth*.5,RoomHeight-28));
                    break;
                default:
                    for(int32 Corner=0;Corner<4;++Corner)
                        Place(Upper,(Corner&1?1:-1)*(B.Width*.5+10),(Corner&2?1:-1)*(B.Depth*.5+10),Z+RoomHeight*.5,FVector(68,68,RoomHeight));
                    break;
                }
            }
            if(Level==0)
            {
                // Ground floor. All of it sits outside the wall plane, so the walkable
                // room, the doorway and the stair core are untouched.
                switch(Facade)
                {
                case VoyagerCityPlan::EFacade::Shopfront:
                    Place(Roofs,0,-B.Depth*.5-96,DoorHeight+38,FVector(FMath::Min(B.Width-140,1600.0),196,22));
                    Place(Upper,0,-B.Depth*.5-16,DoorHeight+128,FVector(B.Width-170,28,98));
                    break;
                case VoyagerCityPlan::EFacade::RowHouse:
                    // A raised 46 cm inner stoop was enterable from the outer step
                    // but exceeded the 45 cm character step limit when exiting.
                    // Keep the porch flush with the actual interior floor datum.
                    Place(Base,0,-B.Depth*.5-118,-9.5,FVector(DoorWidth+230,236,20));
                    Place(Base,0,-B.Depth*.5-64,-5,FVector(DoorWidth+150,128,12));
                    break;
                case VoyagerCityPlan::EFacade::Shed:
                {
                    // A loading bay well clear of the four-metre doorway.
                    const double DockX=B.Width*.5-330;
                    Place(Upper,DockX,-B.Depth*.5-12,178,FVector(520,24,344));
                    Place(Base,DockX,-B.Depth*.5-148,46,FVector(566,280,92));
                    break;
                }
                default:
                    for(int32 Post=-2;Post<=2;++Post)
                    {
                        if(Post==0)continue;
                        Place(Upper,Post*(B.Width*.20),-B.Depth*.5-92,RoomHeight*.5,FVector(72,72,RoomHeight-44));
                    }
                    Place(Roofs,0,-B.Depth*.5-92,RoomHeight-28,FVector(B.Width+50,196,58));
                    break;
                }
            }
            // Twelve physical-looking treads per flight share a continuous
            // static ramp collider. Ordinary walking is smooth and network
            // bases stay deterministic while physics bodies remain bounded.
            const double AX=SX0+120,BX=SX0+400;
            for(int32 Step=0;Step<12;++Step)
            {
                const double Rise=(Step+1)*20;
                Place(StairTreads,AX,SY0+(Step+.5)*45,Z+Rise-10,FVector(220,45,20));
                Place(StairTreads,BX,SY0+StairRun-(Step+.5)*45,Z+RoomHeight*.5+Rise-10,FVector(220,45,20));
                if(Step%3==1)
                {
                    Place(WindowFrames,AX-110,SY0+(Step+.5)*45,Z+Rise+49,FVector(8,8,98));
                    Place(WindowFrames,BX+110,SY0+StairRun-(Step+.5)*45,Z+RoomHeight*.5+Rise+49,FVector(8,8,98));
                }
            }
            auto Ramp=[&](FVector A,FVector C)
            {
                const FVector AW=Floor+F.Rotation.RotateVector(A),CW=Floor+F.Rotation.RotateVector(C);
                const FQuat R=FRotationMatrix::MakeFromXZ((CW-AW).GetSafeNormal(),F.Up).ToQuat();
                Add(StairCollision,(AW+CW)*.5-R.GetAxisZ()*10,FVector((CW-AW).Size()+4,220,20),R);
            };
            Ramp(FVector(AX,SY0-20,Z),FVector(AX,SY0+StairRun,Z+RoomHeight*.5));
            Ramp(FVector(BX,SY0+StairRun+20,Z+RoomHeight*.5),FVector(BX,SY0,Z+RoomHeight));
            Place(Floors,(SX0+SX1)*.5,SY0+StairRun+StairLanding*.5,Z+RoomHeight*.5-10,FVector(SX1-SX0,StairLanding,20));
            Segment(Rails,FVector(AX-110,SY0,Z+110),FVector(AX-110,SY0+StairRun,Z+RoomHeight*.5+110),8,8);
            Segment(Rails,FVector(BX+110,SY0+StairRun,Z+RoomHeight*.5+110),FVector(BX+110,SY0,Z+RoomHeight+110),8,8);
            // Level-edge guards leave the front landing and both stair mouths open.
            Place(Rails,SX0,(SY0+SY1)*.5,Ceiling+105,FVector(12,SY1-SY0,12));
            Place(Rails,(SX0+SX1)*.5,SY1,Ceiling+105,FVector(SX1-SX0,12,12));
            for(int32 Post=0;Post<5;++Post)
                Place(WindowFrames,SX0,SY0+Post*(SY1-SY0)/4,Ceiling+50,FVector(10,10,100));
        }
        // Automatic entrance, drawn closed. Shops slide two glass leaves outward along the
        // facade on offset tracks; homes, public buildings and workshops swing a pair of
        // leaves into the room. AnimateDoors moves them for whoever stands near.
        {
            FVoyagerDoor Door;
            Door.Building = Index; Door.Floor = Floor; Door.Rotation = F.Rotation;
            Door.bSliding = Facade == VoyagerCityPlan::EFacade::Shopfront;
            Door.HingeX = DoorWidth * .5;
            Door.PlaneY = Door.bSliding ? -B.Depth * .5 - 46 : -B.Depth * .5 + 6;
            Door.Centre = Floor + F.Rotation.RotateVector(FVector(0,-B.Depth * .5,120));
            // Leaf-local: Along runs from the hinge edge toward the meeting edge, Across is the
            // thickness offset (negative faces the street), Height is the part centre.
            auto Leaf = [&](UInstancedStaticMeshComponent* Mesh,int32 Side,double Along,double Across,double Height,FVector Size)
            {
                FVoyagerDoorPart Part;
                Part.Mesh = Mesh; Part.Side = Side; Part.Size = Size;
                const double Track = Door.bSliding && Side < 0 ? -8.0 : 0.0;
                Part.Offset = FVector(-Side * Along,Across + Track,Height);
                const FVector Local = FVector(Side * Door.HingeX,Door.PlaneY,0) + Part.Offset;
                Part.Instance = Add(Mesh,Floor + F.Rotation.RotateVector(Local),Size,F.Rotation);
                Part.Piece = City.Pieces.Num() - 1;
                Door.Parts.Add(Part);
            };
            for (int32 Side : {-1,1})
                switch (Facade)
                {
                case VoyagerCityPlan::EFacade::Shopfront:
                {
                    constexpr double W = 222;   // the two leaves overlap at the centre
                    Leaf(DoorGlass,Side,W * .5,0,168,FVector(W - 12,2,312));
                    Leaf(DoorMetal,Side,3,0,166,FVector(6,6,324));
                    Leaf(DoorMetal,Side,W - 3,0,166,FVector(6,6,324));
                    Leaf(DoorMetal,Side,W * .5,0,322,FVector(W,6,10));
                    Leaf(DoorMetal,Side,W * .5,0,14,FVector(W,6,20));
                    Leaf(DoorMetal,Side,W - 20,-7,112,FVector(4,4,110));      // pull bar
                    break;
                }
                case VoyagerCityPlan::EFacade::RowHouse:
                {
                    constexpr double W = 206;
                    Leaf(DoorWood,Side,W * .5,0,64,FVector(W,6,120));        // lower panel
                    Leaf(DoorGlass,Side,W * .5,0,200,FVector(W - 44,2,152)); // glazed light
                    Leaf(DoorWood,Side,11,0,200,FVector(22,6,152));
                    Leaf(DoorWood,Side,W - 11,0,200,FVector(22,6,152));
                    Leaf(DoorWood,Side,W * .5,0,301,FVector(W,6,50));        // top rail
                    Leaf(DoorMetal,Side,W - 16,-7,106,FVector(5,6,26));      // handle
                    break;
                }
                case VoyagerCityPlan::EFacade::Shed:
                {
                    constexpr double W = 206;
                    Leaf(DoorMetal,Side,W * .5,0,84,FVector(W,6,160));
                    Leaf(DoorMetal,Side,W * .5,0,289,FVector(W,6,74));
                    Leaf(DoorMetal,Side,(W * .5 - 20) * .5,0,208,FVector(W * .5 - 20,6,88));
                    Leaf(DoorMetal,Side,W - (W * .5 - 20) * .5,0,208,FVector(W * .5 - 20,6,88));
                    Leaf(DoorGlass,Side,W * .5,0,208,FVector(40,2,88));       // vision panel
                    Leaf(DoorMetal,Side,W - 16,-7,106,FVector(5,6,26));
                    break;
                }
                default:
                {
                    constexpr double W = 206;
                    Leaf(DoorGlass,Side,W * .5,0,176,FVector(W - 16,2,292));
                    Leaf(DoorMetal,Side,4,0,165,FVector(8,6,322));
                    Leaf(DoorMetal,Side,W - 4,0,165,FVector(8,6,322));
                    Leaf(DoorMetal,Side,W * .5,0,321,FVector(W,6,10));
                    Leaf(DoorMetal,Side,W * .5,0,18,FVector(W,6,28));
                    Leaf(DoorMetal,Side,W * .5,-6,106,FVector(W - 50,4,6));   // push bar
                    break;
                }
                }
            if (Door.bSliding)
                Place(WindowFrames,0,-B.Depth * .5 - 54,350,FVector(DoorWidth * 2 + 40,16,20));  // track header
            City.Doors.Add(MoveTemp(Door));
        }
        const FVector RampDirection = Info.DoorThreshold - Info.DoorOutside;
        const FQuat RampRotation = FRotationMatrix::MakeFromXZ(RampDirection.GetSafeNormal(),F.Up).ToQuat();
        Add(Floors,(Info.DoorThreshold + Info.DoorOutside) * .5 - RampRotation.GetAxisZ() * 10,
            FVector(RampDirection.Size() + 12,DoorWidth + 130,20),RampRotation);
        // A hillside entrance reads as a flight of steps. Level treads sit on the ramp slab,
        // whose top surface stays the one continuous collider, as the interior stairs do.
        // Each tread's rear lower edge is buried in the 20 cm slab, so none floats.
        const double EntranceRise = FVector::DotProduct(RampDirection,F.Up);
        const FVector EntranceRun = FVector::VectorPlaneProject(RampDirection,F.Up);
        if (FMath::Abs(EntranceRise) > EntranceRun.Size() * VoyagerCityPlan::EntranceStepGrade)
        {
            const bool bClimbsToDoor = EntranceRise > 0;
            const FVector Low = bClimbsToDoor ? Info.DoorOutside : Info.DoorThreshold;
            const FVector Along = (bClimbsToDoor ? EntranceRun : -EntranceRun).GetSafeNormal();
            const int32 Treads = FMath::Max(2,FMath::CeilToInt(FMath::Abs(EntranceRise) / VoyagerCityPlan::EntranceRiserCm));
            const double Riser = FMath::Abs(EntranceRise) / Treads, Going = EntranceRun.Size() / Treads;
            const FQuat Level = FRotationMatrix::MakeFromXZ(Along,F.Up).ToQuat();
            for (int32 Tread = 0; Tread < Treads; ++Tread)
                Add(StairTreads,Low + Along * (Going * (Tread + .5)) + F.Up * (Riser * (Tread + .5)),
                    FVector(Going + 2,DoorWidth + 110,Riser),Level);
        }
        if (Index % 10 == 4 && B.Role != 2 && B.Role != 4)
        {
            // A rear gallery uses ordinary twenty-centimetre steps and stays out
            // of the door-to-service corridor. Its balcony is part of this room.
            const double GalleryY = B.Depth * .5 - 210;
            Place(Floors,0,GalleryY,233,FVector(B.Width - 90,420,14));
            const double StairX = B.Width * .5 - 150;
            const double StartY = B.Depth * .5 - 900;
            for (int32 Step = 0; Step < 12; ++Step)
            {
                const double Height = (Step + 1) * 20;
                Place(Floors,StairX,StartY + (Step + .5) * 40,Height * .5,FVector(200,40,Height));
            }
            Place(Rails,-100,B.Depth * .5 - 409,340,FVector(B.Width - 400,18,18));
            for (int32 Post = 0; Post < 6; ++Post)
                Place(WindowFrames,-B.Width * .5 + 100 + Post * (B.Width - 500) / 5,B.Depth * .5 - 409,290,FVector(16,16,100));
        }
        if(Capital)
        {
            const double Cut=Design.Retreat(FloorCount-1,FloorCount,B.Depth);
            const double RoofDepth=B.Depth-Cut,Mid=-Cut*.5,H=BuildingHeight;
            const double Rise=Design.Crown;
            for(int32 Side:{-1,1})
            {
                Place(Spandrel,Side*B.Width*.5,Mid,H+55,FVector(35,RoofDepth+35,110));
                Place(Spandrel,0,Mid+Side*RoofDepth*.5,H+55,FVector(B.Width+35,35,110));
            }
            // Roof plant and crowns stay clear of the east stair landing.
            const double Axis=-B.Width*.14;
            switch(Design.Form)
            {
            case EForm::Meridian:
                for(int32 Side:{-1,1})
                {
                    Place(Enamel,Side*B.Width*.47,Mid+RoofDepth*.33,H+Rise*.58,FVector(115,282,Rise*1.16));
                    Segment(Porcelain,FVector(Side*B.Width*.47,Mid+RoofDepth*.33,H+Rise),
                        FVector(0,Mid+RoofDepth*.33,H+Rise*1.52),196,94);
                }
                break;
            case EForm::Lantern:
                for(int32 Rib=0;Rib<10;++Rib)
                {
                    auto Arc=[&](int32 I)
                    {
                        const double A=I*UE_PI*.1;
                        return FVector(Axis+B.Width*.31*FMath::Cos(A),Mid,H+Rise*.8*FMath::Sin(A));
                    };
                    Segment(Rib%2?Enamel:Porcelain,Arc(Rib),Arc(Rib+1),RoofDepth*.67,48);
                }
                break;
            case EForm::Sail:
                for(int32 I=0;I<4;++I)
                {
                    const double LX=Axis+(I-1.5)*B.Width*.166;
                    Segment(Porcelain,FVector(LX,Mid-RoofDepth*.48,H),FVector(LX,Mid+RoofDepth*.38,H+Rise*(1.55-I*.23)),B.Width*.163,70);
                    Place(Enamel,LX,Mid+RoofDepth*.38,H+Rise*(1.55-I*.23)*.5,FVector(58,80,Rise*(1.55-I*.23)));
                }
                break;
            case EForm::Foundry:
                for(int32 I=-1;I<=1;++I)
                {
                    const double LY=Mid+RoofDepth*.28*I;
                    Segment(Enamel,FVector(Axis,LY-RoofDepth*.14,H),FVector(Axis,LY+RoofDepth*.14,H+320),B.Width*.59,52);
                    Place(Spandrel,Axis,LY+RoofDepth*.14,H+160,FVector(B.Width*.59,42,320));
                }
                break;
            default:
                for(int32 I=0;I<3;++I)
                {
                    const double Scale=.61-I*.129;
                    Place(I==1?Enamel:Spandrel,Axis,Mid,H+(I+.5)*Rise/3,FVector(B.Width*Scale,RoofDepth*Scale,Rise/3));
                    Place(Porcelain,Axis,Mid,H+(I+1)*Rise/3,FVector(B.Width*Scale+80,RoofDepth*Scale+80,38));
                }
                break;
            }
        }
        else
        {
            for(int32 Side:{-1,1})
            {
                Place(Roofs,Side*B.Width*.5,0,BuildingHeight+55,FVector(35,B.Depth+35,110));
                Place(Roofs,0,Side*B.Depth*.5,BuildingHeight+55,FVector(B.Width+35,35,110));
            }
            if(bParapet)
                for(int32 Side:{-1,1})
                {
                    Place(Upper,Side*(B.Width*.5+8),0,BuildingHeight+168,FVector(42,B.Depth+52,116));
                    Place(Upper,0,Side*(B.Depth*.5+8),BuildingHeight+168,FVector(B.Width+52,42,116));
                }
            if (B.Height > 4000)
            {
                const double AntennaHeight = B.Style == 0 ? 1100 : 650;
                Add(Silhouette,Floor + F.Up * (BuildingHeight + AntennaHeight * .5),FVector(95,95,AntennaHeight),F.Rotation);
                Add(Beacons,Floor + F.Up * (BuildingHeight + AntennaHeight),FVector(105,105,105),F.Rotation);
            }
        }
    }
    if(Capital && GetNetMode()!=NM_DedicatedServer)
    {
        // The planting strip belongs to the lot, beyond the full sidewalk width.
        auto* Trees=Instances(this,City,false,Name+TEXT("StreetCanopy"),
            TEXT("/Game/Nature/Meshes/SM_Broadleaf.SM_Broadleaf"),Frame.Origin,FLinearColor::White);
        Trees->SetCullDistances(68000,85000);
        FRandomStream Plants(SiteSeed(BuiltSystem,Planet,Site));
        for(int32 I=0;I<Plan.Num();++I)
        {
            const auto& Lot=Plan[I];
            for(int32 Side:{-1,1})
            {
                const double A=VoyagerTerraces::PlotAngle(I,Site);
                const auto P=VoyagerTerraces::Radial(A)*(FVector2D(Lot.X,Lot.Y).Size()-Lot.Depth*.5-475.)+
                    FVector2D(FMath::Sin(A),-FMath::Cos(A))*(Side*(Lot.Width*.5-245.));
                if(FMath::Min(FMath::Abs(P.X),FMath::Abs(P.Y))<925. || Plants.FRand()<.16f)continue;
                const double Scale=Plants.FRandRange(.84f,1.34f);
                Add(Trees,Frame.Ground(P.X,P.Y,-12),FVector(.48,.48,Scale)*100.,Frame.Rotation(P.X,P.Y)*FQuat(FVector::UpVector,Plants.FRand()*UE_TWO_PI));
            }
        }
        for(int32 I=0;I<VoyagerCityPlan::PlazaStalls;++I)
            for(int32 Side:{-1,1})
            {
                const FVector2D P=VoyagerCityPlan::StallPoint(I,Side*775.,-220.);
                Add(Trees,Frame.Ground(P.X,P.Y,-8),FVector(142.),Frame.Rotation(P.X,P.Y));
            }
    }
    if(Capital)
    {
        using namespace VoyagerTerraces;
        // Overlap the mitres slightly. Radial lanes have priority at crossings.
        auto Strip=[&](FVector2D A,FVector2D B,bool Pavement)
        {
            const auto V=Frame.Ground(A.X,A.Y),W=Frame.Ground(B.X,B.Y);
            const auto Q=FRotationMatrix::MakeFromXZ(W-V,Frame.Up).ToQuat();
            Add(Pavement?Walks:Roads,(V+W)*.5+Q.GetAxisZ()*(Pavement?15.:3.),
                FVector((W-V).Size()+55.,Pavement?240.:846.,Pavement?50.:30.),Q);
        };
        for(int32 Band=0;Band<Rings;++Band)
            for(int32 I=0;I<Samples;++I)
            {
                auto At=[&](int32 J,double Offset){return Point(Band,J*Step,Offset,Site);};
                Strip(At(I,0),At(I+1,0),false);
                for(double Offset:{-Walk,Walk})
                {
                    auto A=At(I,Offset),B=At(I+1,Offset);
                    const double MinA=FMath::Min(FMath::Abs(A.X),FMath::Abs(A.Y));
                    const double MinB=FMath::Min(FMath::Abs(B.X),FMath::Abs(B.Y));
                    if(FMath::Max(MinA,MinB)<=HalfRoad)continue;
                    if(MinA<HalfRoad)A=FMath::Lerp(A,B,(HalfRoad-MinA)/(MinB-MinA));
                    if(MinB<HalfRoad)B=FMath::Lerp(B,A,(HalfRoad-MinB)/(MinA-MinB));
                    Strip(A,B,true);
                }
            }
        for(int32 Branch=0;Branch<4;++Branch)
        {
            const double A=Branch*UE_PI*.5;
            const auto Axis=Radial(A),Across=FVector2D(-Axis.Y,Axis.X);
            for(int32 B=0;B<Rings;++B)
            {
                const double Low=B==0?3450.:Radius(B-1,A,Site);
                const double High=Radius(B,A,Site);
                for(int32 I=0;I<6;++I)
                {
                    const double From=FMath::Lerp(Low,High,I/6.);
                    const double To=FMath::Lerp(Low,High,(I+1)/6.);
                    Strip(Axis*From,Axis*To,false);
                    for(double Side:{-Walk,Walk})
                        Strip(Axis*(From+(I==0 && B>0?HalfRoad:0.))+Across*Side,
                              Axis*(To-(I==5?HalfRoad:0.))+Across*Side,true);
                }
            }
        }
    }
    else
    // Roads follow sampled radial ground; no giant flat foundation hides the planet.
    // Three classes share one instanced component: a central avenue each way, two
    // arterials, and local streets between them. Carriageways stop at each crossing,
    // which is paved once, and the raised sidewalks meet in square corner pads.
    {
        const VoyagerCityPlan::FCityForm& Form = CityForm();
        auto Carriageway = [&](int32 Axis){ return VoyagerCityPlan::RoadFormFor(Axis,Form).CarriagewayCm; };
        auto RightOfWay = [&](int32 Axis){ return VoyagerCityPlan::RoadHalfFootprintCm(Axis,Form); };
        for (int32 Axis = 0; Axis < VoyagerCityPlan::StreetAxes; ++Axis)
        {
            const VoyagerCityPlan::FRoadForm& Road = VoyagerCityPlan::RoadFormFor(Axis,Form);
            const double V = (Axis - 4) * PlotSpacing;
            for (int32 Along = 1; Along >= 0; --Along)
            {
                const bool bAlongY = Along != 0;
                for (int32 Cell = 0; Cell < VoyagerCityPlan::GridSize; ++Cell)
                {
                    const double LowLane = Carriageway(Cell) * .5, HighLane = Carriageway(Cell + 1) * .5;
                    const double LaneCentre = (Cell - 3.5) * PlotSpacing + (LowLane - HighLane) * .5;
                    const double LaneLength = PlotSpacing - LowLane - HighLane;
                    GroundStrip(Roads,Frame,bAlongY ? V : LaneCentre,bAlongY ? LaneCentre : V,
                        LaneLength,Road.CarriagewayCm,10,bAlongY);

                    const double LowWalk = RightOfWay(Cell), HighWalk = RightOfWay(Cell + 1);
                    const double WalkCentre = (Cell - 3.5) * PlotSpacing + (LowWalk - HighWalk) * .5;
                    const double WalkLength = PlotSpacing - LowWalk - HighWalk;
                    if (WalkLength <= 0) continue;
                    for (int32 Side : {-1,1})
                    {
                        const double Offset = Side * (Road.CarriagewayCm + Road.SidewalkCm) * .5;
                        GroundStrip(Walks,Frame,bAlongY ? V + Offset : WalkCentre,
                            bAlongY ? WalkCentre : V + Offset,WalkLength,Road.SidewalkCm,
                            10 + Road.CurbHeightCm,bAlongY,16 + Road.CurbHeightCm * 2);
                    }
                }
            }
        }
        for (int32 Down = 0; Down < VoyagerCityPlan::StreetAxes; ++Down)
            for (int32 Across = 0; Across < VoyagerCityPlan::StreetAxes; ++Across)
            {
                const VoyagerCityPlan::FRoadForm& Column = VoyagerCityPlan::RoadFormFor(Down,Form);
                const VoyagerCityPlan::FRoadForm& RowRoad = VoyagerCityPlan::RoadFormFor(Across,Form);
                const double X = (Down - 4) * PlotSpacing, Y = (Across - 4) * PlotSpacing;
                GroundStrip(Roads,Frame,X,Y,Column.CarriagewayCm,RowRoad.CarriagewayCm,10,false);
                const double Curb = FMath::Max(Column.CurbHeightCm,RowRoad.CurbHeightCm);
                for (int32 Corner = 0; Corner < 4; ++Corner)
                {
                    const double CX = X + (Corner & 1 ? 1 : -1) * (Column.CarriagewayCm + Column.SidewalkCm) * .5;
                    const double CY = Y + (Corner & 2 ? 1 : -1) * (RowRoad.CarriagewayCm + RowRoad.SidewalkCm) * .5;
                    GroundStrip(Walks,Frame,CX,CY,Column.SidewalkCm,RowRoad.SidewalkCm,10 + Curb,false,16 + Curb * 2);
                }
            }
    }
    // The civic square is two cells across; the plaza rings track it rather than a
    // constant that silently stops matching when the block size changes.
    const double Square = PlotSpacing * 2.0;
    Add(Plazas,Frame.Ground(0,0,1),FVector(Square * .80,Square * .80,22),Frame.Rotation(0,0));
    Add(Plazas,Frame.Ground(0,0,15),FVector(Square * .59,Square * .59,20),Frame.Rotation(0,0));
    // A few skybridges form a readable urban silhouette without filling the civic square.
    // Each spans only the street between two neighbours' facing walls, its deck flush with
    // their second-storey slabs and inset a few centimetres into the outer wall. The old
    // bridges ran cell centre to cell centre at 8.5 m, straight through both buildings'
    // first-floor rooms, and once plots gained setback and jitter, through a stair landing.
    if (!Capital) for (int32 Row : {1,6})
        for (int32 Pair : {1,5})
        {
            const int32 WestIndex = VoyagerCityPlan::PlotIndexAt(Pair,Row), EastIndex = VoyagerCityPlan::PlotIndexAt(Pair + 1,Row);
            if (!Plan.IsValidIndex(WestIndex) || !Plan.IsValidIndex(EastIndex)) continue;
            const FBuilding& West = Plan[WestIndex];
            const FBuilding& East = Plan[EastIndex];
            // Stay on both side walls, clear of their front and rear corners.
            const double Low = FMath::Max(West.Y - West.Depth * .5,East.Y - East.Depth * .5) + 400;
            const double High = FMath::Min(West.Y + West.Depth * .5,East.Y + East.Depth * .5) - 400;
            if (High - Low < 740) continue;
            const double BridgeY = (Low + High) * .5;
            constexpr double DeckCentre = RoomHeight * 2 - 45, WallInset = 10;
            const FBuildingBase WestBase = Foundation(Frame,West), EastBase = Foundation(Frame,East);
            const FVector WestEnd = WestBase.Floor() + WestBase.Rotation.RotateVector(
                FVector(West.Width * .5 + 18 - WallInset,BridgeY - West.Y,DeckCentre));
            const FVector EastEnd = EastBase.Floor() + EastBase.Rotation.RotateVector(
                FVector(-East.Width * .5 - 18 + WallInset,BridgeY - East.Y,DeckCentre));
            const FVector Up = Frame.Direction((West.X + East.X) * .5,BridgeY);
            const FQuat Span = FRotationMatrix::MakeFromXZ((EastEnd - WestEnd).GetSafeNormal(),Up).ToQuat();
            const double Length = (EastEnd - WestEnd).Size();
            Add(Base,(WestEnd + EastEnd) * .5,FVector(Length,620,90),Span);
            Add(Roofs,(WestEnd + EastEnd) * .5 + Span.GetAxisZ() * 290,FVector(Length,740,70),Span);
        }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY BUILT site=%s planet=%d buildings=%d center=%s build_ms=%.2f"),
        *SiteName(BuiltSystem,Planet,Site),Planet,City.Buildings,*Frame.Origin.ToString(),
        (FPlatformTime::Seconds() - BuildStarted) * 1000.0);
}

// The shell, stairs and lifts remain available at district range. On foot, warm
// the adjacent floors too. Retain them until details unload so piece indices,
// breakage and collision stay stable when players separate or revisit a floor.
void AVoyagerSettlement::FurnishNearbyHomes(FVoyagerSettlementRecord& City, int32 Key, FVector Location)
{
    static_assert(VoyagerCityPlan::MaxStoreys <= 32);
    for (int32 BuildingIndex = 0; BuildingIndex < City.BuildingInfo.Num(); ++BuildingIndex)
    {
        const auto& B = City.BuildingInfo[BuildingIndex];
        if (B.Role != 4) continue;
        const FVector Local = B.Rotation.UnrotateVector(Location - B.Floor);
        if (FMath::Abs(Local.X) > B.Width*.5 + 1000 || FMath::Abs(Local.Y) > B.Depth*.5 + 1000 ||
            Local.Z < -500 || Local.Z > B.Height + 500) continue;
        const int32 Current = FMath::Clamp(FMath::FloorToInt(Local.Z / RoomHeight),0,B.FloorCount-1);
        for (int32 Level = FMath::Max(0,Current-1); Level <= FMath::Min(Current+1,B.FloorCount-1); ++Level)
        {
            uint32& Mask = City.FurnishedFloors[BuildingIndex];
            if (Mask & (1u << Level)) continue;
            Mask |= 1u << Level;
            FPieceCapture Capture(City,BuildingIndex);
            if (City.PresentedDamage.IsValidIndex(BuildingIndex)) City.PresentedDamage[BuildingIndex] = 0;
            const FString Name = FString::Printf(TEXT("SettlementDetail_%d_%d_"),BuiltSystem,Key);
            const FVector Floor = B.Floor, X = B.Forward, Y = B.Right;
            const auto& F = B;
            const auto& M = City.HomeMeshes;
            auto* Wood = M.Wood.Get();
            auto* Metal = M.Metal.Get();
            auto* Fabric = M.Fabric.Get();
            auto* Ceramic = M.Ceramic.Get();
            auto* Partitions = M.Partitions.Get();
            auto* LightPanels = M.LightPanels.Get();
            // Eight separate homes around a shared cross corridor. The right-hand
            // strip and front cross aisle remain clear for the existing stairs.
            for(int32 Unit=0;Unit<8;++Unit)
            {
                const auto U=VoyagerResidential::Unit(B.Width,B.Depth,Unit);const double Z=Level*RoomHeight;
                auto P=[&](UInstancedStaticMeshComponent* M,double A,double C,double H,FVector Size){Add(M,Floor+X*A+Y*C+F.Up*(Z+H),Size,F.Rotation);};
                const double CX=U.X(),CY=U.Y(),W=U.MaxX-U.MinX,D=U.MaxY-U.MinY,Door=U.DoorY();
                // Party walls, a real 130 cm apartment doorway and a full-height lintel.
                const double Extension=Unit<4?0.:46.;
                if(Unit%2==0) P(Partitions,U.MinX,CY+Extension*.5,RoomHeight*.5,FVector(16,D+Extension,RoomHeight));
                P(Partitions,U.MaxX,CY+Extension*.5,RoomHeight*.5,FVector(16,D+Extension,RoomHeight));
                // Rear units borrow daylight through the shell's existing glazing.
                // Front units back onto the lift corridor and need a full wall.
                if(Unit<4)
                {
                    P(Partitions,CX,U.MinY,RoomHeight*.5,FVector(W,16,RoomHeight));
                    // Lobby side of the four front apartments. Warm dados and
                    // recessed wayfinding panels use the floor's existing batches.
                    P(M.Ink.Get(),CX,U.MinY-10,55,FVector(W-3,4,110));
                    P(M.Brass.Get(),CX,U.MinY-13,111,FVector(W-3,2,3));
                    P(LightPanels,CX,U.MinY-39,332,FVector(W-28,18,5));
                    P(M.Ink.Get(),CX,U.MinY-28,339,FVector(W-4,56,10));
                    P(M.Wood.Get(),CX+W*.5-12,U.MinY-11,221,FVector(13,6,217));
                    if(Unit==1||Unit==3)
                    {
                        const double PanelX=Unit==1?-709.:534.;
                        P(M.Ink.Get(),PanelX,U.MinY-16,174,FVector(249,6,65));
                        P(M.Brass.Get(),PanelX,U.MinY-20,145,FVector(246,2,3));
                        if(GetNetMode()!=NM_DedicatedServer)
                            Label(this,City,Name+FString::Printf(TEXT("Landing%d_%d_%d"),BuildingIndex,Level,Unit),
                                FString::Printf(TEXT("%02d   /   HOMES  01 - 08"),Level+1),
                                Floor+X*PanelX+Y*(U.MinY-21)+F.Up*(Z+176),Voyager::TangentRotation(F.Up,-Y).Quaternion(),17,FColor(255,228,178));
                    }
                }
                for(int32 Side:{-1,1})P(Partitions,CX+Side*(W+130)*.25,Door,RoomHeight*.5,FVector((W-130)*.5,18,RoomHeight));
                P(Partitions,CX,Door,370,FVector(130,18,220));
                // Open, recessed door leaf leaves the full portal traversable.
                P(Wood,CX+75,Door+(Unit<4?-65:65),130,FVector(10,120,260));
                const double Sign=Unit<4?-1.:1.,Wall=W*.5-10;
                const uint32 Style=Voyager::Hash(uint32(Key)*1669u+BuildingIndex*929u+Level*13u+Unit);
                auto* Cloth=(Style&1)?M.Clay.Get():M.Linen.Get();
                auto* Dark=M.Ink.Get();
                auto* Brass=M.Brass.Get();
                auto* Cup=M.Porcelain.Get();
                auto Item=[&](UInstancedStaticMeshComponent* Mesh,double Across,double Along,double H,FVector Size)
                {P(Mesh,CX+Across,Door+Sign*Along,H,Size);};
                auto Usable=[&](lc::HomeFixture Kind,uint8 Place=0)
                {
                    const auto& Piece=City.Pieces.Last();
                    City.HomeUses.FindOrAdd(Piece.Mesh.Get()).Add(Piece.Instance,
                        FVoyagerSettlementRecord::FUse{City.Pieces.Num()-1,Level*8+Unit,uint8(Kind),Place});
                };
                // The clear centre aisle continues between two pairs of berths.
                // Small personal effects share non-colliding instance groups.
                const double Bed=D-130;
                if(Unit>=4)
                {
                    Item(Wood,0,D-24,335,FVector(W-21,19,14));
                    for(int32 Side:{-1,1})
                        Item(Cloth,Side*(Wall-34),D-24,219,FVector(64,14,226));
                }
                for(int32 Side:{-1,1})
                {
                    const double Centre=Side*(Wall-56);
                    for(int32 Bunk=0;Bunk<2;++Bunk)
                    {
                        const double H=34+Bunk*132;
                        const uint8 Berth=uint8(2*Bunk+(Side>0?1:0));
                        Item(Wood,Centre,Bed,H,FVector(108,212,18));
                        Usable(lc::HomeFixture::Bed,Berth);
                        Item(Fabric,Centre,Bed,H+18,FVector(104,206,18));
                        Usable(lc::HomeFixture::Bed,Berth);
                        Item(Cloth,Centre,Bed-24,H+30,FVector(105,150,7));
                        Item(Cloth,Centre,Bed-63,H+35,FVector(104,72,6));
                        Item(M.Linen.Get(),Centre,Bed+72,H+34,FVector(76,39,14));
                        // Piped edge, turned-down cover and a personal bedside shelf.
                        Item(M.Linen.Get(),Centre,Bed+42,H+35,FVector(105,17,4));
                        Item(Cloth,Centre,Bed+38,H+38,FVector(104,4,2));
                        Item(Wood,Side*(Wall-13),Bed+48,H+80,FVector(25,87,5));
                        Item(Dark,Side*(Wall-12),Bed+38,H+86,FVector(18,26,7));
                        Item(Brass,Side*(Wall-8),Bed+64,H+94,FVector(12,12,23));
                        Item(LightPanels,Side*(Wall-12),Bed+64,H+107,FVector(21,23,8));
                    }
                    for(int32 End:{-1,1})
                        Item(Metal,Centre,Bed+End*106,113,FVector(108,8,226));
                }
                // Washroom behind a privacy return. The central opening faces
                // the aisle. Its depth adapts to the shorter front apartments.
                const double BathEnd=D-260,BathStart=BathEnd-249;
                const double BathWidth=FMath::Min(174.,Wall-68.);
                Item(Partitions,Wall-BathWidth*.5,BathStart,142,FVector(BathWidth,12,284));
                Item(Wood,Wall-BathWidth*.5,BathStart-11,148,FVector(BathWidth-11,9,262));
                Item(Cloth,Wall-BathWidth*.5,BathStart-17,171,FVector(BathWidth-32,5,89));
                for(int32 Bar=0;Bar<4;++Bar)
                    Item(Brass,Wall-BathWidth*.5+(Bar-1.5)*27,BathStart-21,171,FVector(4,4,89));
                Item(Wood,Wall-BathWidth*.5,BathStart-22,102,FVector(BathWidth-20,30,6));
                Item(Cup,Wall-BathWidth*.5+29,BathStart-22,118,FVector(23,23,26));
                Item(M.Leaves.Get(),Wall-BathWidth*.5+29,BathStart-22,150,FVector(36,32,44));
                // A full-height sleeping alcove with a wide opening directly
                // on the centre aisle. The right return also closes the bathroom.
                const double Return=Wall-72.;
                for(int32 Side:{-1,1})
                    Item(Partitions,Side*(72.+Return*.5),BathEnd,230,FVector(Return,12,460));
                Item(Wood,0,BathEnd,362,FVector(144,14,196));
                Item(Partitions,Wall-BathWidth+6,BathEnd-46,142,FVector(12,92,284));
                Item(Ceramic,Wall-52,BathEnd-55,19,FVector(100,92,38));
                Item(Cup,Wall-52,BathEnd-55,41,FVector(53,62,9));
                Item(Ceramic,Wall-29,BathStart+57,42,FVector(56,77,84));
                Usable(lc::HomeFixture::Basin);
                Item(Cup,Wall-29,BathStart+57,87,FVector(55,53,10));
                Item(M.Screen.Get(),Wall-3,BathStart+57,155,FVector(4,64,74));
                // Galley, cold storage, split overhead cupboards and a lit worktop.
                // A pair of storage lockers, or a low reading seat with a
                // console table in the extra bay of the longer apartments.
                const double Spare=D-760.;
                if(Spare>186.)
                {
                    const double Bay=493.+Spare*.5;
                    if(Style&8)
                    {
                        for(int32 DoorSide:{-1,1})
                        {
                            Item(Wood,-Wall+36,Bay+DoorSide*48,116,FVector(72,94,232));
                            Item(Brass,-Wall+75,Bay+DoorSide*12,106,FVector(6,5,52));
                            for(int32 Slot=0;Slot<3;++Slot)
                                Item(Dark,-Wall+73,Bay+DoorSide*48,178+Slot*10,FVector(3,47,4));
                        }
                    }
                    else
                    {
                        Item(Fabric,-Wall+53,Bay,25,FVector(101,181,50));
                        Usable(lc::HomeFixture::Seat,4);
                        Item(Cloth,-Wall+14,Bay,73,FVector(23,182,60));
                        for(int32 End:{-1,1})
                            Item(Cloth,-Wall+56,Bay+End*85,56,FVector(92,15,42));
                        Item(Wood,-Wall+19,Bay,152,FVector(38,196,7));
                        Item(M.Linen.Get(),-Wall+21,Bay+51,163,FVector(28,41,15));
                        Item(Cup,-Wall+20,Bay-50,171,FVector(30,30,31));
                        Item(M.Leaves.Get(),-Wall+20,Bay-50,209,FVector(38,48,60));
                    }
                }
                Item(Wood,-Wall+37,321,45,FVector(74,316,90));
                Usable(lc::HomeFixture::Tap);
                Item(Ceramic,-Wall+39,321,94,FVector(78,320,8));
                Usable(lc::HomeFixture::Tap);
                Item(Metal,-Wall+41,112,100,FVector(82,88,200));
                Usable(lc::HomeFixture::Fridge);
                Item(Cloth,-Wall+83,112,103,FVector(4,82,190));
                Item(Brass,-Wall+89,144,118,FVector(7,6,68));
                // Inset steel rim, shadowed bowl, two taps and a splashback.
                Item(Brass,-Wall+41,231,99,FVector(59,87,2));
                Item(Dark,-Wall+41,231,100,FVector(52,80,2));
                Item(Cup,-Wall+41,231,102,FVector(11,11,2));
                for(int32 Handle:{-1,1})Item(Brass,-Wall+15,231+Handle*14,104,FVector(6,8,12));
                Item(Cloth,-Wall+2,321,129,FVector(4,315,57));
                Item(Brass,-Wall+16,231,114,FVector(5,6,32));
                Item(Brass,-Wall+27,231,130,FVector(27,6,5));
                for(int32 I=0;I<3;++I)
                {
                    const double Along=216+I*105;
                    Item(Wood,-Wall+23,Along,201,FVector(46,101,81));
                    Item(Brass,-Wall+48,Along,173,FVector(4,36,4));
                    Item(Dark,-Wall+76,Along,69,FVector(4,40,5));
                    Item(Cup,-Wall+25,300+I*21,107,FVector(16,16,18));
                }
                for(int32 Joint=0;Joint<4;++Joint)
                    Item(Dark,-Wall+74,164+Joint*104,47,FVector(2,2,84));
                Item(Dark,-Wall+74,321,7,FVector(2,313,13));
                Item(Dark,-Wall+74,321,59,FVector(2,314,2));
                Item(Wood,-Wall+47,367,100,FVector(42,39,4));
                for(int32 Fruit=0;Fruit<3;++Fruit)
                    Item(M.Leaves.Get(),-Wall+40+Fruit*8,363+Fruit%2*10,107,FVector(12,11,11));
                Item(LightPanels,-Wall+36,321,159,FVector(9,298,3));
                Item(Dark,-Wall+42,421,100,FVector(56,77,4));
                for(int32 Side:{-1,1})Item(Brass,-Wall+42,423+Side*18,118,FVector(13,7,4));
                Item(Cup,-Wall+42,423,114,FVector(32,32,25));
                Item(Brass,-Wall+42,423,128,FVector(34,34,4));
                // A writing nook or breakfast bench, both facing the tabletop.
                const double Table=VoyagerResidential::Table(D);
                const double DeskX=Wall-69;
                Item(Wood,DeskX,Table,76,FVector(135,91,10));
                Usable(lc::HomeFixture::Seat);
                for(int32 End:{-1,1})
                {
                    Item(Metal,DeskX+End*58,Table,35,FVector(6,76,70));
                    Item(Brass,DeskX+End*58,Table,5,FVector(7,77,9));
                }
                Item(Wood,DeskX,Table+39,57,FVector(115,8,22));
                Item(Fabric,DeskX,Table-86,43,FVector(104,52,17));
                Usable(lc::HomeFixture::Seat);
                Item(Wood,DeskX,Table-112,50,FVector(108,10,100));
                Usable(lc::HomeFixture::Seat);
                for(int32 End:{-1,1})
                {
                    Item(Metal,DeskX+End*44,Table-86,18,FVector(7,45,36));
                    Item(Brass,DeskX+End*44,Table-86,4,FVector(8,46,7));
                }
                Item(Cloth,DeskX,Table-104,78,FVector(99,7,32));
                Item(Brass,DeskX,Table-105,98,FVector(101,4,4));
                if(Style&2)
                {
                    Item(Dark,DeskX,Table+28,102,FVector(13,9,42));
                    Item(Metal,DeskX,Table+28,132,FVector(91,8,48));
                    Usable(lc::HomeFixture::Terminal);
                    Item(M.Screen.Get(),DeskX,Table+23,132,FVector(84,3,41));
                    Item(Dark,DeskX,Table-16,83,FVector(57,24,4));
                }
                else
                {
                    Item(Cup,DeskX,Table,83,FVector(36,36,4));
                    for(int32 Slice=0;Slice<3;++Slice)
                        Item(Slice==1?Dark:Cloth,DeskX,Table+29,84+Slice*5,FVector(45,21,5));
                }
                // A mug, coaster, reading material and framed prints vary with the household.
                Item(Dark,DeskX+45,Table-16,82,FVector(17,17,2));
                Item(Cup,DeskX+45,Table-16,90,FVector(12,12,14));
                Item(Dark,DeskX+45,Table-16,97,FVector(10,10,1));
                Item(Cup,DeskX+52,Table-16,91,FVector(5,4,7));
                if(Style&16)
                {
                    Item(Cloth,DeskX-43,Table-12,83,FVector(25,34,4));
                    Item(M.Linen.Get(),DeskX-43,Table-12,85,FVector(23,32,1));
                    Item(Dark,DeskX-38,Table-12,86,FVector(2,21,2));
                }
                else
                {
                    Item(Cup,DeskX-42,Table-15,89,FVector(14,14,16));
                    for(int32 J=-1;J<=1;++J)
                        Item(J==1?Brass:Dark,DeskX-42+J*3,Table-15,100+J*2,FVector(2,2,17));
                }
                for(int32 Print=0;Print<2;++Print)
                {
                    const double Offset=Table+(Print?40:-37);
                    Item(Wood,Wall-4,Offset,156,FVector(7,59,45));
                    Item(M.Linen.Get(),Wall-8,Offset,156,FVector(2,53,39));
                    Item(Print?Dark:Cloth,Wall-10,Offset,156,FVector(2,47,32));
                    Item(Brass,Wall-12,Offset+((Style>>6)%17)-8,163,FVector(2,10,10));
                    Item(Print?Cloth:Dark,Wall-12,Offset,146,FVector(2,47,11));
                }
                Item(Wood,Wall-18,Table,196,FVector(35,185,7));
                for(int32 I=0;I<7;++I)
                {
                    const double Height=21+((Style>>(I*3))%17);
                    Item(I%3==0?Cloth:I%3==1?Brass:Dark,Wall-17,Table-68+I*11,199.5+Height*.5,FVector(24,10,Height));
                }
                Item(Cup,Wall-17,Table+54,215,FVector(29,29,31));
                Item(M.Leaves.Get(),Wall-17,Table+54,247,FVector(33,46,51));
                Item(Dark,Wall-4,Table,299,FVector(7,167,107));
                Item(Cloth,Wall-9,Table,299,FVector(4,154,95));
                Item(Brass,Wall-12,Table+(Style&4?29:-29),299,FVector(3,38,95));
                Item(Cloth,0,D*.5,1,FVector(118,D*.72,2));
                for(int32 Side:{-1,1})
                {
                    Item(Dark,Side*54,D*.5,2.5,FVector(4,D*.71,1));
                    Item(Dark,Side*(Wall-1),D*.5,8,FVector(6,D-21,16));
                }
                // A timber ceiling raft and narrow light above the dining recess.
                Item(Wood,Wall-74,Table,RoomHeight-12,FVector(148,242,20));
                Item(Brass,Wall-80,Table,389,FVector(3,3,141));
                Item(Dark,Wall-80,Table,313,FVector(74,33,13));
                Item(LightPanels,Wall-80,Table,305,FVector(66,26,4));
                Item(LightPanels,0,D*.5,RoomHeight-22,FVector(90,D*.56,6));
                if(GetNetMode()!=NM_DedicatedServer)
                    Label(this,City,Name+FString::Printf(TEXT("Apartment%d_%d_%d"),BuildingIndex,Level,Unit),
                        VoyagerResidential::Address(Level*32+Unit*4),Floor+X*(CX+112)+Y*(Door-Sign*14)+F.Up*(Z+220),
                        Voyager::TangentRotation(F.Up,Y*(-Sign)).Quaternion(),22,FColor(215,208,182));
            }
            if(GetNetMode()!=NM_DedicatedServer)
                Label(this,City,Name+FString::Printf(TEXT("ResidenceFloor%d_%d"),BuildingIndex,Level),FString::Printf(TEXT("LEVEL %02d   /   APARTMENTS 01 - 08"),Level+1),Floor+X*VoyagerResidential::Spine(B.Width)+Y*(-B.Depth*.5+45)+F.Up*(Level*RoomHeight+280),Voyager::TangentRotation(F.Up,Y).Quaternion(),28,FColor(217,208,183));
            UE_LOG(LogTemp,Verbose,TEXT("VOYAGER HOME FURNISHED key=%d building=%d level=%d"),Key,BuildingIndex,Level+1);
        }
    }
}

void AVoyagerSettlement::BuildDetails(int32 Key)
{
    FVoyagerSettlementRecord* Found = Cities.Find(Key);
    if (!Found || !Found->Details.IsEmpty()) return;
    const double DetailStarted=FPlatformTime::Seconds();
    FVoyagerSettlementRecord& City = *Found;
    const int32 Planet = Voyager::CityPlanet(BuiltSystem,Key), Site = Voyager::CitySite(BuiltSystem,Key), Biome = Voyager::Biome(BuiltSystem,Planet);
    const FCityFrame Frame = CityFrame(BuiltSystem,Planet,Site);
    const FCityPalette Colors = Palette(Biome);
    const FString Name = FString::Printf(TEXT("SettlementDetail_%d_%d_"),BuiltSystem,Key);
    const bool bFurnitureAudit=FParse::Param(FCommandLine::Get(),TEXT("VoyagerFurnitureAudit"));
    int32 FurnitureAssemblies=0,FurnitureParts=0,FurnitureFailures=0;
    auto* Frames = Instances(this,City,true,Name + TEXT("FacadeFrames"),TEXT("Cube"),Frame.Origin,Colors.Base);
    auto* Equipment = Instances(this,City,true,Name + TEXT("Equipment"),TEXT("Cube"),Frame.Origin,Colors.Secondary,false,true);
    auto* Pipes = Instances(this,City,true,Name + TEXT("Pipes"),TEXT("Cylinder"),Frame.Origin,Colors.Base);
    auto* Lamps = Instances(this,City,true,Name + TEXT("StreetLamps"),TEXT("Sphere"),Frame.Origin,Colors.Glow,true);
    auto* Markings = Instances(this,City,true,Name + TEXT("StreetMarkings"),TEXT("Cube"),Frame.Origin,FLinearColor(.7f,.74f,.72f));
    auto* Signs = Instances(this,City,true,Name + TEXT("NavigationLights"),TEXT("Cube"),Frame.Origin,Colors.Glow,true);
    auto* StreetSigns = Instances(this,City,true,Name + TEXT("StreetSigns"),TEXT("Cube"),Frame.Origin,FLinearColor(.035f,.17f,.10f),false,false,false,2);
    auto* RoofGarden = Instances(this,City,true,Name + TEXT("RoofGardens"),TEXT("Sphere"),Frame.Origin,
        Biome == 4 ? FLinearColor(.43f,.19f,.61f) : FLinearColor(.18f,.35f,.2f));
    auto* Wood = Instances(this,City,true,Name + TEXT("WoodFurniture"),TEXT("Cube"),Frame.Origin,FLinearColor(.28f,.14f,.067f),false,false,true,1);
    auto* Metal = Instances(this,City,true,Name + TEXT("MetalFurniture"),TEXT("Cube"),Frame.Origin,FLinearColor(.10f,.14f,.16f),false,false,true,2);
    auto* Fabric = Instances(this,City,true,Name + TEXT("Upholstery"),TEXT("Cube"),Frame.Origin,FLinearColor(.16f,.30f,.30f),false,false,true,3);
    auto* Partitions = Instances(this,City,true,Name + TEXT("ApartmentPartitions"),TEXT("Cube"),Frame.Origin,FLinearColor(.65f,.63f,.58f),false,true,true);
    auto* Ceramic = Instances(this,City,true,Name + TEXT("CeramicFurniture"),TEXT("Cube"),Frame.Origin,FLinearColor(.76f,.74f,.66f),false,false,true,4);
    auto* Round = Instances(this,City,true,Name + TEXT("RoundFurniture"),TEXT("Cylinder"),Frame.Origin,FLinearColor(.23f,.16f,.09f),false,false,true,1);
    auto* Goods = Instances(this,City,true,Name + TEXT("Goods"),TEXT("Cube"),Frame.Origin,FLinearColor(.57f,.30f,.11f),false,false,false,0);
    auto* Screen = Instances(this,City,true,Name + TEXT("DisplayScreens"),TEXT("Cube"),Frame.Origin,FLinearColor(.06f,.21f,.24f),true);
    auto* LightPanels = Instances(this,City,true,Name + TEXT("RoomLightPanels"),TEXT("Cube"),Frame.Origin,FLinearColor(.38f,.30f,.20f),true);
    if (Voyager::IsCityPlanet(BuiltSystem,Planet))
    {
        auto Decor=[&](const TCHAR* Suffix,FLinearColor Color,const TCHAR* Shape=TEXT("Cube"))
        {
            const FString Finish(Suffix);
            const int32 Surface=Finish==TEXT("HouseClay")||Finish==TEXT("HouseLinen")?3:
                Finish==TEXT("HouseBrass")?2:INDEX_NONE;
            auto* Mesh=Instances(this,City,true,Name+Suffix,Shape,Frame.Origin,Color,false,false,false,Surface);
            Mesh->ComponentTags.Add(BreakableTag);
            Mesh->SetCullDistances(3200,4400);
            return Mesh;
        };
        City.HomeMeshes = {Wood, Metal, Fabric, Ceramic, Partitions, LightPanels,
            Decor(TEXT("HouseClay"),FLinearColor(.63f,.165f,.068f)),
            Decor(TEXT("HouseLinen"),FLinearColor(.83f,.71f,.51f)),
            Decor(TEXT("HouseInk"),FLinearColor(.024f,.042f,.061f)),
            Decor(TEXT("HouseBrass"),FLinearColor(.66f,.39f,.11f)),
            Decor(TEXT("HouseCrockery"),FLinearColor(.85f,.81f,.73f),TEXT("Cylinder")),
            Decor(TEXT("HousePlants"),FLinearColor(.09f,.33f,.115f),TEXT("Sphere")),Screen};
        City.FurnishedFloors.Init(0,City.BuildingInfo.Num());
    }
    // Furniture, fittings and rooftop plant break with the building. Street furniture stands
    // outside every building capture and stays whole.
    for (UInstancedStaticMeshComponent* Mesh : {Frames,Equipment,Pipes,Signs,RoofGarden,Wood,Metal,Fabric,Ceramic,Partitions,Round,Goods,Screen,LightPanels})
        Mesh->ComponentTags.Add(BreakableTag);
    // Shattered furniture must be hidden again, so every damaged building is presented afresh.
    City.PresentedDamage.Reset(); City.PresentedOpenings.Reset(); City.BreakableFor = INDEX_NONE; City.BuildingPiecesFor = INDEX_NONE;
    City.PendingRebuilds.Reset(); City.PendingKeys.Reset(); City.PendingCursor = 0;
    const TArray<FBuilding> Plan = BuildingPlan(BuiltSystem,Planet,Site);
    for (int32 BuildingIndex = 0; BuildingIndex < Plan.Num(); ++BuildingIndex)
    {
        FPieceCapture Capture(City,BuildingIndex);
        for(auto** Mesh:{&Wood,&Metal,&Fabric,&Ceramic,&Partitions})
            NextBatch(this,City,*Mesh,BuildingIndex,true);
        const FBuilding& B = Plan[BuildingIndex];
        const FBuildingBase F = Foundation(Frame,B);
        const FVector Floor = F.Floor(), X = F.Rotation.GetAxisX(), Y = F.Rotation.GetAxisY();
        const int32 Floors = Storeys(B);
        const bool Capital=Voyager::IsCityPlanet(BuiltSystem,Planet);
        const auto Design=VoyagerArchitecture::Design(SiteSeed(BuiltSystem,Planet,Site),BuildingIndex,B.Role);
        const double BuildingHeight=Floors*RoomHeight;
        if(!Capital) for (int32 Corner = 0; Corner < 4; ++Corner)
        {
            const FVector Offset = X * (Corner & 1 ? 1 : -1) * (B.Width * .5 + 8) + Y * (Corner & 2 ? 1 : -1) * (B.Depth * .5 + 8);
            for(int32 Level=0;Level<Floors;++Level)
                Add(Frames,Floor+Offset+F.Up*((Level+.5)*RoomHeight),FVector(55,55,RoomHeight),F.Rotation);
        }
        // Mechanical rooftop boxes, ducts and the address fascia.
        if(!Capital) Add(Equipment,Floor + F.Up * (BuildingHeight + 170),FVector(B.Width * .31,B.Depth * .26,290),F.Rotation);
        if(!Capital) Add(Pipes,Floor + F.Up * (BuildingHeight + 280) - X * B.Width * .22,FVector(145,145,450),F.Rotation);
        Add(Equipment,Floor - Y * (B.Depth * .5 + 42) + F.Up * 425,FVector(1200,35,95),F.Rotation);
        // Entrance lighting sits under whatever already shelters the door: the shop awning,
        // the civic colonnade roof, or a modest hood over a terrace or workshop door. A
        // generic 7 m deep slab used to hang over every entrance on top of those.
        switch (B.Facade)
        {
        case VoyagerCityPlan::EFacade::Shopfront:
            Add(LightPanels,Floor - Y * (B.Depth * .5 + 100) + F.Up * 362,FVector(260,30,8),F.Rotation);
            break;
        case VoyagerCityPlan::EFacade::Civic:
            Add(LightPanels,Floor - Y * (B.Depth * .5 + 92) + F.Up * 418,FVector(300,30,8),F.Rotation);
            break;
        default:
            Add(Frames,Floor - Y * (B.Depth * .5 + 130) + F.Up * 366,FVector(DoorWidth + 180,260,22),F.Rotation);
            Add(LightPanels,Floor - Y * (B.Depth * .5 + 130) + F.Up * 351,FVector(220,30,8),F.Rotation);
            break;
        }
        if (GetNetMode() != NM_DedicatedServer)
        {
            const FQuat TextRotation = Voyager::TangentRotation(F.Up,-Y).Quaternion();
            Label(this,City,Name + FString::Printf(TEXT("Address%d"),BuildingIndex),BuildingName(BuildingIndex,B.Role,B.District),
                Floor - Y * (B.Depth * .5 + 64) + F.Up * 425,TextRotation,48,FColor(234,226,206));
            static const TCHAR* Services[] = {TEXT("COFFEE / A PLACE TO REST"),TEXT("MEDICAL ASSISTANCE"),TEXT("SUPPLIES / LOCAL TRADE"),
                TEXT("MAINTENANCE / ENGINEERING"),TEXT("WELCOME HOME, EXPLORER"),TEXT("OPERATIONS / COMMUNITY SAFETY")};
            Label(this,City,Name + FString::Printf(TEXT("RoomSign%d"),BuildingIndex),Services[FMath::Clamp(B.Role,0,5)],
                Floor + Y * (B.Depth * .5 - 32) + F.Up * 390,TextRotation,42,FColor(55,68,65));
        }
        auto IntersectsStairClearance=[&](double LX,double LY,FVector Size)
        {
            if(Capital && AVoyagerLifts::Supports(City.BuildingInfo[BuildingIndex]) &&
                LY-Size.Y*.5<-B.Depth*.5+390 && FMath::Abs(FMath::Abs(LX)-AVoyagerLifts::Axis)<Size.X*.5+160)return true;
            return LX+Size.X*.5>StairMinX(B)-70 && LX-Size.X*.5<StairMaxX(B)+40 &&
                LY+Size.Y*.5>StairStartY(B)-200 && LY-Size.Y*.5<StairEndY(B)+70;
        };
        auto Place = [&](UInstancedStaticMeshComponent* Mesh, double LX, double LY, double LZ, FVector Size)
        {
            // Reserve the whole stairwell and front circulation landing, not
            // just the two runs. Furnishings never narrow an accessible route.
            if(LZ-Size.Z*.5<RoomHeight && IntersectsStairClearance(LX,LY,Size))return;
            Add(Mesh,Floor + X * LX + Y * LY + F.Up * LZ,Size,F.Rotation);
        };
        auto PlaceAssembly = [&](const VoyagerFurniture::FAssembly& Assembly)
        {
            if (!Assembly.Bounds.IsValid) return;
            const FVector Center=Assembly.Bounds.GetCenter(),Size=Assembly.Bounds.GetSize();
            // Keep a chair/desk/display together when the complete rotated set
            // would narrow the stairwell. Never leave orphan legs or screens.
            if (IntersectsStairClearance(Center.X,Center.Y,Size)) return;
            if (bFurnitureAudit)
            {
                FString Reason;
                const bool bCorridorClear=Assembly.Bounds.Min.X>DoorWidth*.5+45 || Assembly.Bounds.Max.X<-DoorWidth*.5-45;
                if (!VoyagerFurniture::Validate(Assembly,Reason) || !bCorridorClear)
                {
                    ++FurnitureFailures;
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER FURNITURE AUDIT FAIL seed=%d planet=%d site=%d building=%d reason=%s"),
                        BuiltSystem,Planet,Site,BuildingIndex,bCorridorClear?*Reason:TEXT("CENTRAL_CIRCULATION_BLOCKED"));
                }
                ++FurnitureAssemblies;
            }
            for (const auto& Part:Assembly.Parts)
            {
                UInstancedStaticMeshComponent* Mesh=nullptr;
                switch (Part.Surface)
                {
                case VoyagerFurniture::ESurface::Wood: Mesh=Wood; break;
                case VoyagerFurniture::ESurface::Metal: Mesh=Metal; break;
                case VoyagerFurniture::ESurface::Fabric: Mesh=Fabric; break;
                case VoyagerFurniture::ESurface::Ceramic: Mesh=Ceramic; break;
                case VoyagerFurniture::ESurface::Screen: Mesh=Screen; break;
                }
                const FVector Position=Floor+F.Rotation.RotateVector(Part.Position);
                const FQuat Rotation=F.Rotation*Part.Rotation;
                Add(Mesh,Position,Part.Size,Rotation);
                if (bFurnitureAudit)
                {
                    FTransform Actual;
                    if (!Mesh->GetInstanceTransform(Mesh->GetInstanceCount()-1,Actual,true) ||
                        !Actual.GetLocation().Equals(Position,.05) || !Actual.GetRotation().Equals(Rotation,.0001) ||
                        !Actual.GetScale3D().Equals(Part.Size/100.0,.0001))
                    {
                        ++FurnitureFailures;
                        UE_LOG(LogTemp,Error,TEXT("VOYAGER FURNITURE AUDIT FAIL seed=%d planet=%d site=%d building=%d reason=RADIAL_INSTANCE_TRANSFORM"),
                            BuiltSystem,Planet,Site,BuildingIndex);
                    }
                    ++FurnitureParts;
                }
            }
        };
        auto Chair = [&](double LX,double LY,double TableX,double TableY)
        {
            PlaceAssembly(VoyagerFurniture::Chair(FVector(LX,LY,0),FVector(TableX,TableY,0)));
        };
        auto Desk = [&](double LX,double LY,double Width,bool bWithChair=true,double LevelZ=0)
        {
            PlaceAssembly(VoyagerFurniture::Workstation(FVector(LX,LY,LevelZ),FVector(LX,LY-110,LevelZ),Width,bWithChair));
        };
        auto Bed = [&](double LX,double LY,bool bMedical)
        {
            Place(bMedical ? Ceramic : Wood,LX,LY,38,FVector(135,245,28));
            Place(Fabric,LX,LY,59,FVector(128,238,22));
            Place(Ceramic,LX,LY + 85,76,FVector(105,50,17));
            for (int32 A : {-1,1}) for (int32 C : {-1,1})
                Place(Metal,LX + A * 53,LY + C * 100,17,FVector(12,12,34));
            if (bMedical)
            {
                // Diagnostics face staff in the central aisle on either side of
                // the clinic, rather than glowing through an identical rear face.
                PlaceAssembly(VoyagerFurniture::DiagnosticDisplay(FVector(LX+110,LY+80,0),FVector(0,LY,0)));
            }
        };
        const double SideX = B.Width * .28, RearY = B.Depth * .28;
        if(Voyager::IsCityPlanet(BuiltSystem,Planet)&&B.Role==4)
        {
            continue;
        }
        // Furnishings follow the building's role, which the district now decides.
        switch (FMath::Clamp(B.Role,0,5))
        {
        case 0: // Diner / social bar: actual shop economy, counter and seating.
            // Public washroom at the back; the open doorway faces the main aisle.
            Place(Ceramic,0,B.Depth*.5-240,18,FVector(440,390,36));
            for(int32 Side:{-1,1})Place(Partitions,Side*225,B.Depth*.5-240,160,FVector(18,410,320));
            Place(Partitions,0,B.Depth*.5-455,290,FVector(450,18,60));
            Place(Ceramic,-100,B.Depth*.5-155,42,FVector(60,82,84));
            Place(Ceramic,105,B.Depth*.5-130,84,FVector(130,65,14));
            Place(Metal,105,B.Depth*.5-80,150,FVector(125,8,110));
            if(GetNetMode()!=NM_DedicatedServer)Label(this,City,Name+FString::Printf(TEXT("Washroom%d"),BuildingIndex),TEXT("WC  /  WASH"),Floor+Y*(B.Depth*.5-468)+F.Up*265,Voyager::TangentRotation(F.Up,-Y).Quaternion(),24,FColor(220,213,192));
            Place(Wood,-B.Width * .5 + 170,0,53,FVector(190,B.Depth * .65,106));
            Place(Ceramic,-B.Width * .5 + 165,0,112,FVector(210,B.Depth * .65 + 20,12));
            for (int32 Row = 0; Row < 3; ++Row)
            {
                Place(Metal,-B.Width * .5 + 160,(Row - 1) * 300,149,FVector(85,90,65));
                for (int32 Side : {-1,1})
                {
                    const double TableX = Side * SideX * .65, TableY = (Row - 1) * 350;
                    // Treat table, pedestal, chairs and crockery as one set.
                    // Clipping the larger pieces individually left chair legs
                    // standing beside the otherwise clear stairwell.
                    if(IntersectsStairClearance(TableX,TableY,FVector(190,300,210)))continue;
                    Place(Round,TableX,TableY,78,FVector(135,135,10));
                    Place(Metal,TableX,TableY,38,FVector(12,12,76));
                    Place(Round,TableX,TableY,7,FVector(60,60,10));
                    Chair(TableX,TableY - 105,TableX,TableY); Chair(TableX,TableY + 105,TableX,TableY);
                    Place(Goods,TableX + 25,TableY,90.5,FVector(12,12,15));
                }
            }
            break;
        case 1: // Clinic: beds, diagnostics and a staffed reception desk.
            for (int32 Side : {-1,1}) for (int32 Row : {-1,1}) Bed(Side * SideX,Row * RearY,true);
            Desk(-SideX,0,260);
            Place(Ceramic,SideX,0,110,FVector(130,65,220));
            Place(Signs,SideX,-35,130,FVector(18,6,65)); Place(Signs,SideX,-35,130,FVector(65,6,18));
            break;
        case 2: // Market: shelving leaves a generous central shopping aisle.
            for (int32 Side : {-1,1})
            {
                const double ShelfX = Side * (B.Width * .5 - 125);
                Place(Wood,ShelfX,0,135,FVector(140,30,270));
                for (int32 Level = 0; Level < 4; ++Level)
                {
                    Place(Wood,ShelfX,0,35 + Level * 62,FVector(145,B.Depth * .65,8));
                    for (int32 Item = 0; Item < 9; ++Item)
                        Place(Goods,ShelfX,(Item - 4) * B.Depth * .065,61 + Level * 62,FVector(65,90,43));
                }
                for (int32 End : {-1,1}) Place(Metal,ShelfX,End * B.Depth * .325,132,FVector(145,12,264));
            }
            Desk(-SideX,-RearY,300);
            break;
        case 3: // Workshop: heavy benches, tools, portable machinery and crates.
            for (int32 Side : {-1,1})
            {
                Desk(Side * SideX,RearY,380,false);
                Place(Metal,Side * SideX,-RearY,70,FVector(260,160,140));
                Place(Round,Side * SideX,-RearY,170,FVector(115,115,70));
                for (int32 Crate = 0; Crate < 3; ++Crate)
                    Place(Wood,Side * (B.Width * .5 - 130),-RearY + Crate * 145,55,FVector(145,125,110));
                Place(Metal,Side * SideX,RearY + 75,195,FVector(380,18,170));
                for (int32 Tool = 0; Tool < 6; ++Tool)
                {
                    Place(Ceramic,Side * SideX + (Tool - 2.5) * 52,RearY + 61,185,FVector(9,9,75));
                    Place(Ceramic,Side * SideX + (Tool - 2.5) * 52,RearY + 61,222,FVector(36,9,12));
                }
            }
            break;
        case 4: // Habitation: furnished sleeping alcoves and a shared lounge.
            for (int32 Side : {-1,1})
            {
                Bed(Side * SideX,RearY,false);
                Place(Wood,Side * SideX + Side * 150,RearY + 35,49,FVector(100,100,98));
                Place(Ceramic,Side * SideX + Side * 150,RearY + 35,116,FVector(48,48,35));
                Place(Fabric,Side * SideX,-RearY,55,FVector(220,95,40));
                Place(Fabric,Side * SideX,-RearY + 45,98,FVector(220,20,90));
                for (int32 Arm : {-1,1}) Place(Fabric,Side * SideX + Arm * 105,-RearY,80,FVector(25,105,85));
                Place(Wood,Side * SideX,-RearY - 145,34,FVector(190,90,10));
                Place(Metal,Side * SideX,-RearY - 145,15,FVector(150,55,30));
            }
            Desk(-SideX,0,220);
            break;
        case 5: // Security: dispatch consoles, briefing bench and equipment lockers.
            for (int32 Side : {-1,1})
            {
                Desk(Side * SideX,0,310);
                for (int32 Locker = 0; Locker < 4; ++Locker)
                {
                    const double LX = Side * SideX + (Locker - 1.5) * 95;
                    Place(Metal,LX,RearY,135,FVector(88,85,270));
                    Place(Goods,LX + 24,RearY - 45,140,FVector(6,8,26));
                }
                Place(Fabric,Side * SideX,-RearY,52,FVector(300,85,16));
                Place(Metal,Side * SideX,-RearY,24,FVector(260,50,48));
            }
            break;
        }
        for (int32 Side : {-1,1})
        {
            Place(LightPanels,Side * B.Width * .24,0,RoomHeight - 23,FVector(210,B.Depth * .58,6));
            Place(Round,Side * (B.Width * .5 - 125),-B.Depth * .5 + 190,40,FVector(130,130,80));
            if(Side<0)Add(RoofGarden,Floor + X * Side * (B.Width * .5 - 125) - Y * (B.Depth * .5 - 190) + F.Up * 140,
                FVector(140,120,180),F.Rotation);
        }
        if (!Capital && (Biome == 0 || Biome == 4) && B.Style == 2)
            for (int32 I = 0; I < 3; ++I)
                Add(RoofGarden,Floor + F.Up * (BuildingHeight + 130) + X * (I - 1) * 410+Y*B.Depth*.28,FVector(440,420,240),F.Rotation);
        // Upper floors are occupied rooms too: real desks, beds, storage and
        // lounges sit on their physical slabs, with open circulation between.
        for(int32 Level=1;Level<Floors;++Level)
        {
            const double Z=Level*RoomHeight;
            const double Cut=Capital?Design.Retreat(Level,Floors,B.Depth):0.;
            auto UpperPlace=[&](UInstancedStaticMeshComponent* Mesh,double LX,double LY,double LZ,FVector Size)
            {
                if(Capital && AVoyagerLifts::Supports(City.BuildingInfo[BuildingIndex]) && IntersectsStairClearance(LX,LY,Size))return;
                Add(Mesh,Floor+X*LX+Y*LY+F.Up*(Z+LZ),Size,F.Rotation);
            };
            const int32 RoomRole=B.Role;
            for(int32 Side:{-1,1})
            {
                const double LX=Side*B.Width*.26,LY=B.Depth*.24-Cut*.74;
                if(RoomRole==1||RoomRole==4)
                {
                    UpperPlace(RoomRole==1?Ceramic:Wood,LX,LY,36,FVector(145,245,28));
                    UpperPlace(Fabric,LX,LY,60,FVector(138,238,22));
                    UpperPlace(Ceramic,LX,LY+85,78,FVector(110,50,16));
                    UpperPlace(Wood,LX+Side*130,LY,44,FVector(80,90,88));
                }
                else
                {
                    Desk(LX,LY,280,true,Z);
                }
            }
            UpperPlace(Wood,-B.Width*.5+110,0,130,FVector(130,380,260));
            for(int32 Shelf=0;Shelf<4;++Shelf)
                UpperPlace(Goods,-B.Width*.5+185,0,40+Shelf*60,FVector(20,340,38));
            UpperPlace(Fabric,-B.Width*.24,-B.Depth*.23,56,FVector(280,100,40));
            UpperPlace(Fabric,-B.Width*.24,-B.Depth*.23-48,102,FVector(280,20,100));
            UpperPlace(Wood,-B.Width*.24,-B.Depth*.23+155,36,FVector(200,95,12));
            UpperPlace(Metal,-B.Width*.24,-B.Depth*.23+155,16,FVector(150,65,32));
            UpperPlace(LightPanels,-B.Width*.20,-Cut*.5,RoomHeight-24,FVector(240,(B.Depth-Cut)*.52,6));
            UpperPlace(LightPanels,(StairMinX(B)+StairMaxX(B))*.5,StairEndY(B)+90,RoomHeight-24,FVector(300,95,6));
            if(GetNetMode()!=NM_DedicatedServer)
            {
                const FQuat Facing=Voyager::TangentRotation(F.Up,Y).Quaternion();
                Label(this,City,Name+FString::Printf(TEXT("FloorSign%d_%d"),BuildingIndex,Level),
                    FString::Printf(TEXT("LEVEL %02d  /  STAIRS"),Level+1),Floor+X*(StairMinX(B)+270)+Y*(-B.Depth*.5+28)+F.Up*(Z+220),Facing,32,FColor(226,218,197));
            }
        }
    }
    if (bFurnitureAudit && FurnitureFailures==0)
        UE_LOG(LogTemp,Display,TEXT("VOYAGER FURNITURE AUDIT PASS seed=%d planet=%d site=%d buildings=%d assemblies=%d parts=%d orientation=1 support=1 circulation=1 radial_instances=1"),
            BuiltSystem,Planet,Site,Plan.Num(),FurnitureAssemblies,FurnitureParts);
    const VoyagerCityPlan::FCityForm& Form = CityForm();
    int32 SignOrdinal = 0;
    const bool OnTerraces=Voyager::IsCityPlanet(BuiltSystem,Planet);
    // Street furniture stands on the sidewalk corner pad rather than a fixed offset that
    // now lands on a carriageway of one class and on a plot of another.
    for (int32 XIndex = 0; XIndex < VoyagerCityPlan::StreetAxes; ++XIndex)
        for (int32 YIndex = 0; YIndex < VoyagerCityPlan::StreetAxes; ++YIndex)
        {
            const VoyagerCityPlan::FRoadForm& Column = VoyagerCityPlan::RoadFormFor(XIndex,Form);
            const VoyagerCityPlan::FRoadForm& RowRoad = VoyagerCityPlan::RoadFormFor(YIndex,Form);
            const int32 LampOrdinal=9*YIndex+XIndex;
            const double Bearing=(LampOrdinal%27+.5)*UE_TWO_PI/27;
            const auto Verge=VoyagerTerraces::Point(LampOrdinal/27,Bearing,-695.,Site);
            const double X = OnTerraces?Verge.X:(XIndex - 4) * PlotSpacing + (Column.CarriagewayCm + Column.SidewalkCm) * .5;
            const double Y = OnTerraces?Verge.Y:(YIndex - 4) * PlotSpacing + (RowRoad.CarriagewayCm + RowRoad.SidewalkCm) * .5;
            const FQuat Rotation = Frame.Rotation(X,Y)*FQuat(FVector::UpVector,OnTerraces?Bearing+UE_PI*.5:0.);
            const double Kerb = FMath::Max(Column.CurbHeightCm,RowRoad.CurbHeightCm);
            const int32 Post = Add(Pipes,Frame.Ground(X,Y,350 + Kerb),FVector(28,28,700),Rotation);
            const int32 Globe = Add(Lamps,Frame.Ground(X,Y,725 + Kerb),FVector(100,100,65),Rotation);
            City.StreetLightPositions.Add(Frame.Ground(X,Y,725 + Kerb));
            {
                FVoyagerFixture& Lamp = City.Fixtures.AddDefaulted_GetRef();
                Lamp.Kind = 0; Lamp.Ordinal = City.StreetLightPositions.Num() - 1; Lamp.LightIndex = Lamp.Ordinal;
                Lamp.Parts.Add({Pipes,Post}); Lamp.Parts.Add({Lamps,Globe});
                Lamp.Position = Frame.Ground(X,Y,380 + Kerb); Lamp.Rotation = Rotation; Lamp.SizeCm = FVector(28,28,760);
                Lamp.Tint = Colors.Secondary; Lamp.Visual = uint8(EVoyagerDebrisVisual::Cylinder);
            }
            if (XIndex == 4 || YIndex == 4)
            {
                // Two blade signs on the avenue corners, each parallel to the street it
                // names and lettered on both faces, replace a blank glowing panel.
                const FVector Up = Frame.Direction(X,Y);
                for (int32 Blade = 0; Blade < 2; ++Blade)
                {
                    const bool bAlongX = Blade == 0;
                    const int32 Axis = bAlongX ? YIndex : XIndex;
                    const FQuat BladeRotation = Rotation * FRotator(0,bAlongX ? 0.f : 90.f,0).Quaternion();
                    const FVector Along = BladeRotation.GetAxisX(), Face = BladeRotation.GetAxisY();
                    const FVector At = Frame.Ground(X,Y,560 + Kerb + Blade * 48) + Along * 112;
                    const int32 BladeInstance = Add(StreetSigns,At,FVector(200,5,38),BladeRotation);
                    FVoyagerFixture& Sign = City.Fixtures.AddDefaulted_GetRef();
                    Sign.Kind = 1; Sign.Ordinal = SignOrdinal++; Sign.Parts.Add({StreetSigns,BladeInstance});
                    Sign.Position = At; Sign.Rotation = BladeRotation; Sign.SizeCm = FVector(200,5,38); Sign.Tint = FLinearColor(.035f,.17f,.10f);
                    if (GetNetMode() == NM_DedicatedServer) continue;
                    const FString Street = FString::Printf(TEXT("%s %s"),VoyagerCityPlan::StreetName(Axis,bAlongX),VoyagerCityPlan::StreetSuffix(Axis));
                    for (int32 Side : {-1,1})
                        Sign.Labels.Add(Label(this,City,Name + FString::Printf(TEXT("Street%d_%d_%d_%d"),XIndex,YIndex,Blade,Side),Street,
                            At + Face * (Side * 4.0),Voyager::TangentRotation(Up,Face * Side).Quaternion(),21,FColor(236,241,232)));
                }
            }
        }
    if(OnTerraces)
    {
        for(int32 B=0;B<VoyagerTerraces::Rings;++B)
            for(int32 I=0;I<VoyagerTerraces::Samples;++I)
            {
                if(I%VoyagerTerraces::Quarter==0)continue;
                auto End=[&](double T)
                {
                    const auto P=VoyagerTerraces::Point(B,(I+T)*VoyagerTerraces::Step,0.,Site);
                    return Frame.Ground(P.X,P.Y,21.);
                };
                const auto A=End(-.26),C=End(.26);
                Add(Markings,(A+C)*.5,FVector((C-A).Size(),14,3),FRotationMatrix::MakeFromXZ(C-A,Frame.Up).ToQuat());
            }
    }
    else
    {
    // Lane discipline reads the hierarchy back to the player: dashes on the avenue, a
    // single centre line on the arterials, nothing at all on a local street. Paint sits
    // three centimetres proud of the 18 cm carriageway top, not as an 11 cm raised bar.
    constexpr double PaintHeight = 18.0, PaintThickness = 6.0;
    for (int32 Axis = 0; Axis < VoyagerCityPlan::StreetAxes; ++Axis)
    {
        const VoyagerCityPlan::FRoadForm& Road = VoyagerCityPlan::RoadFormFor(Axis,Form);
        if (!Road.bCentreLine) continue;
        const double V = (Axis - 4) * PlotSpacing;
        for (int32 Cell = 0; Cell < VoyagerCityPlan::GridSize; ++Cell)
        {
            const double Centre = (Cell - 3.5) * PlotSpacing;
            if (Road.bLaneDashes)
                for (int32 Dash = 0; Dash < 5; ++Dash)
                {
                    const double Offset = Centre + (Dash - 2) * PlotSpacing * .16;
                    GroundStrip(Markings,Frame,V,Offset,PlotSpacing * .10,26,PaintHeight,true,PaintThickness);
                    GroundStrip(Markings,Frame,Offset,V,PlotSpacing * .10,26,PaintHeight,false,PaintThickness);
                }
            else
            {
                GroundStrip(Markings,Frame,V,Centre,PlotSpacing * .70,22,PaintHeight,true,PaintThickness);
                GroundStrip(Markings,Frame,Centre,V,PlotSpacing * .70,22,PaintHeight,false,PaintThickness);
            }
        }
    }
    // Crosswalks only where the avenue is crossed, set back from the paved intersection.
    for (int32 Axis = 0; Axis < VoyagerCityPlan::StreetAxes; ++Axis)
    {
        const VoyagerCityPlan::FRoadForm& Road = VoyagerCityPlan::RoadFormFor(Axis,Form);
        if (!Road.bCrosswalks || VoyagerCityPlan::RoadClassFor(Axis) != VoyagerCityPlan::ERoadClass::Primary) continue;
        const double V = (Axis - 4) * PlotSpacing, BarWidth = Road.CarriagewayCm * .11;
        for (int32 Crossing = 0; Crossing < VoyagerCityPlan::StreetAxes; ++Crossing)
        {
            const VoyagerCityPlan::FRoadForm& Cross = VoyagerCityPlan::RoadFormFor(Crossing,Form);
            const double C = (Crossing - 4) * PlotSpacing;
            for (int32 Side : {-1,1})
            {
                const double Stop = C + Side * (Cross.CarriagewayCm * .5 + 240);
                for (int32 Bar = 0; Bar < 5; ++Bar)
                {
                    const double Lateral = (Bar - 2) * Road.CarriagewayCm * .18;
                    // Bars run with the traffic they interrupt, across the avenue's width.
                    GroundStrip(Markings,Frame,V + Lateral,Stop,300,BarWidth,PaintHeight,true,PaintThickness);
                    GroundStrip(Markings,Frame,Stop,V + Lateral,300,BarWidth,PaintHeight,false,PaintThickness);
                }
            }
        }
    }
    }
    // Open market on the outer plaza. The counter faces the pedestrian
    // waiting area. Keep the approach to the landing lights and roads clear.
    static const TCHAR* Kiosks[]={TEXT("ORCHARD"),TEXT("NIGHT OWL"),TEXT("RELAY"),TEXT("SUNDIAL")};
    const uint32 MarketSeed=Voyager::CitySeed(BuiltSystem,Planet,Site);
    for(int32 I=0;I<VoyagerCityPlan::PlazaStalls;++I)
    {
        const FVector2D Point=VoyagerCityPlan::StallPoint(I);
        const FVector Up=Frame.Direction(Point.X,Point.Y);
        const FVector Facing=Frame.Right*((I&2)?1.:-1.);
        const FQuat Basis=FRotationMatrix::MakeFromYZ(Facing,Up).ToQuat();
        const FVector Origin=Frame.Ground(Point.X,Point.Y,3.);
        const int32 Style=(I+MarketSeed)%4;
        auto Part=[&](UInstancedStaticMeshComponent* Mesh,FVector Local,FVector Size)
        {
            Add(Mesh,Origin+Basis.RotateVector(Local),Size,Basis);
        };
        // A slatted service bar, rain canopy, painted valance and recessed task lighting.
        Part(Metal,{0,95,50},{604,90,100});
        Part(Wood,{0,95,105},{625,108,10});
        for(int32 Slat=-10;Slat<=10;++Slat)Part(Wood,{Slat*28.,143,53},{20,7,76});
        for(int32 Side:{-1,1})
        {
            for(int32 End:{-1,1})Part(Metal,{Side*316.,End*128.,154},{14,14,312});
            Part(LightPanels,{Side*160.,32,292},{254,12,7});
            Part(Metal,{Side*318.,0,295},{20,384,16});
            // Planters at the ends leave an open gap to the next stall.
            Part(Ceramic,{Side*416.,0,41},{116,194,82});
            for(int32 Bush=-1;Bush<=1;++Bush)
                Part(RoofGarden,{Side*416.,Bush*62.,96},{105,97,95.+12.*Bush});
        }
        for(int32 Strip=-6;Strip<=6;++Strip)
            Part((Strip&1)?Ceramic:(Style%2?Fabric:Wood),{Strip*54.,0,313},{54,406,12});
        Part(StreetSigns,{0,197,280},{704,14,57});
        Part(Signs,{0,206,253},{700,4,4});
        Part(Metal,{0,-120,98},{572,38,196});
        for(int32 Level=0;Level<3;++Level)
        {
            Part(Wood,{0,-76,81.+55*Level},{548,59,6});
            for(int32 Bin=-4;Bin<=4;++Bin)
            {
                const double H=19.+Voyager::Hash(MarketSeed+I*257+Level*37+Bin)%25;
                Part((Bin+Style)%3?Goods:Ceramic,{Bin*56.,-76,84.+55*Level+H*.5},{44,46,H});
            }
        }
        for(int32 Tray=-2;Tray<=2;++Tray)
        {
            Part(Metal,{Tray*102.,90,115},{91,62,10});
            for(int32 Fruit=-1;Fruit<=1;++Fruit)
                Part((Style+Tray)%2?RoofGarden:Goods,{Tray*102.+Fruit*24,92,131},{23,32,22});
        }
        if(GetNetMode()!=NM_DedicatedServer)
            Label(this,City,Name+FString::Printf(TEXT("Plaza%d"),I),Kiosks[Style],
                Origin+Basis.RotateVector(FVector(0,208,282)),Voyager::TangentRotation(Up,Facing).Quaternion(),38,FColor(241,226,182));
    }
    const double Square = PlotSpacing * 2.0;
    for (int32 I = 0; I < 24; ++I)
    {
        const double A = I * UE_TWO_PI / 24.0;
        const double X = FMath::Cos(A) * Square * .271, Y = FMath::Sin(A) * Square * .271;
        const FQuat LightRotation = Frame.Rotation(X,Y) * FRotator(0,float(FMath::RadiansToDegrees(A) + 90),0).Quaternion();
        const int32 LightInstance = Add(Signs,Frame.Ground(X,Y,31),FVector(280,30,5),LightRotation);
        FVoyagerFixture& Light = City.Fixtures.AddDefaulted_GetRef();
        Light.Kind = 2; Light.Ordinal = I; Light.Parts.Add({Signs,LightInstance});
        Light.Position = Frame.Ground(X,Y,31); Light.Rotation = LightRotation; Light.SizeCm = FVector(280,30,5); Light.Tint = Colors.Glow; Light.bGlow = true;
    }
    // Fixtures broken before these details were built stay broken.
    City.BrokenLamps.Init(false,City.StreetLightPositions.Num());
    if (const auto* Breakage = AVoyagerBreakage::Find(GetWorld()))
        for (FVoyagerFixture& Fixture : City.Fixtures)
            if (Breakage->IsBroken(BuiltSystem,Planet,uint8(lc::BreakKind::Fixture),FixtureKey(Site,Fixture.Kind,Fixture.Ordinal))) HideFixture(City,Fixture);
    // Large H and approach chevrons identify a usable central landing plaza from flight.
    Add(Markings,Frame.Ground(-Square * .078,0,33),FVector(150,Square * .222,4),Frame.Rotation(-Square * .078,0));
    Add(Markings,Frame.Ground(Square * .078,0,33),FVector(150,Square * .222,4),Frame.Rotation(Square * .078,0));
    Add(Markings,Frame.Ground(0,0,34),FVector(Square * .156,150,4),Frame.Rotation(0,0));
    for (int32 I = 0; I < 9; ++I)
    {
        const double Y = -Square * 1.75 + I * Square * .2;
        GroundStrip(Markings,Frame,0,Y,420,45,21,true);
    }
    for (int32 I = 0; I < (GetNetMode() == NM_DedicatedServer ? 0 : 8); ++I)
    {
        auto* Light = NewObject<UPointLightComponent>(this,FName(Name + FString::Printf(TEXT("InteriorLight%d"),I)));
        AddInstanceComponent(Light);
        Light->SetupAttachment(GetRootComponent());
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocation(Frame.Ground(0,0,350));
        Light->SetLightColor(FLinearColor(1.f,.78f,.53f));
        Light->SetIntensity(32000.f);
        Light->SetAttenuationRadius(2100.f);
        Light->SetCastShadows(false);
        Light->SetVisibility(false);
        Light->RegisterComponent();
        City.Details.Add(Light);
        City.InteriorLights.Add(Light);
    }
    for (int32 I = 0; I < (GetNetMode() == NM_DedicatedServer ? 0 : 4); ++I)
    {
        auto* Light = NewObject<UPointLightComponent>(this,FName(Name + FString::Printf(TEXT("StreetLight%d"),I)));
        AddInstanceComponent(Light);
        Light->SetupAttachment(GetRootComponent());
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocation(Frame.Ground(0,0,725));
        Light->SetLightColor(FLinearColor(1.f,.88f,.72f));
        Light->SetIntensity(60000.f);
        Light->SetAttenuationRadius(2800.f);
        Light->SetCastShadows(false);
        Light->SetVisibility(false);
        Light->RegisterComponent();
        City.Details.Add(Light);
        City.StreetLights.Add(Light);
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY DETAIL key=%d components=%d build_ms=%.2f"),Key,City.Details.Num(),(FPlatformTime::Seconds()-DetailStarted)*1000.);
}

void AVoyagerSettlement::PresentRubble(double Now)
{
    for(auto& Pair:Cities)
    {
        auto& City=Pair.Value;auto* Mesh=City.RubbleMesh.Get();if(!Mesh)continue;
        const int32 Planet=Voyager::CityPlanet(BuiltSystem,Pair.Key),Site=Voyager::CitySite(BuiltSystem,Pair.Key);
        for(auto& Entry:City.Rubble)
        {
            FVoyagerRubblePile& Pile=Entry.Value;
            if(Pile.Wanted<=Pile.FallenFloors||Pile.Due>Now||!City.BuildingInfo.IsValidIndex(Entry.Key))continue;
            // Anything still standing in for an earlier fall shrinks away in place first.
            const FTransform Hidden=HiddenInstance(FTransform::Identity);
            for(const int32 Instance:Pile.Instances)Mesh->UpdateInstanceTransform(Instance,Hidden,false,false,true);
            Pile.Instances.Reset();
            const AVoyagerDestruction* Damage=AVoyagerDestruction::Find(GetWorld());
            TArray<FTransform> Boxes;RubbleBoxes(BuiltSystem,Planet,Site,Entry.Key,City.BuildingInfo[Entry.Key],Pile.Wanted,
                Damage?Damage->FindDamage(BuiltSystem,Planet,Site,Entry.Key):nullptr,Boxes);
            for(const FTransform& Box:Boxes)
                Pile.Instances.Add(Mesh->AddInstance(FTransform(Box.GetRotation(),Box.GetLocation()-Mesh->GetComponentLocation(),Box.GetScale3D()),false));
            Mesh->MarkRenderStateDirty();
            Pile.FallenFloors=Pile.Wanted;
        }
    }
}
void AVoyagerSettlement::PresentRubbleNow()
{
    for(auto& Pair:Cities)for(auto& Entry:Pair.Value.Rubble)Entry.Value.Due=0;
    PresentRubble(GetWorld()->GetTimeSeconds());
}
bool AVoyagerSettlement::GetRubbleBoxes(int32 Planet,int32 Site,int32 Building,TArray<FTransform>& Out) const
{
    Out.Reset();
    const auto* City=Cities.Find(Planet*SitesPerPlanet+Site);if(!City)return false;
    const auto* Pile=City->Rubble.Find(Building);const auto* Mesh=City->RubbleMesh.Get();if(!Pile||!Mesh)return false;
    for(const int32 Instance:Pile->Instances){FTransform Box;if(Mesh->GetInstanceTransform(Instance,Box,true))Out.Add(Box);}
    return true;
}
int32 AVoyagerSettlement::RubbleInstanceCount(int32 Planet,int32 Site,int32 Building) const
{
    if(const auto* City=Cities.Find(Planet*SitesPerPlanet+Site))if(const auto* Pile=City->Rubble.Find(Building))return Pile->Instances.Num();
    return 0;
}
void AVoyagerSettlement::HideFixture(FVoyagerSettlementRecord& City,FVoyagerFixture& Fixture)
{
    if(Fixture.bHidden)return;Fixture.bHidden=true;
    for(const auto& Part:Fixture.Parts)
        if(auto* Mesh=Part.Key.Get())
        {
            FTransform Original;
            if(Mesh->GetInstanceTransform(Part.Value,Original,false))Mesh->UpdateInstanceTransform(Part.Value,HiddenInstance(Original),false,true,true);
        }
    for(const auto& Label:Fixture.Labels)if(auto* Text=Label.Get())Text->SetVisibility(false);
    if(Fixture.LightIndex>=0&&City.BrokenLamps.IsValidIndex(Fixture.LightIndex))City.BrokenLamps[Fixture.LightIndex]=true;
}
bool AVoyagerSettlement::FixtureTarget(int32 Planet,int32 Site,const FVoyagerFixture& Fixture,FVoyagerBreakTarget& Out) const
{
    if(Fixture.bHidden)return false;
    Out=FVoyagerBreakTarget();
    Out.Planet=Planet;Out.Kind=uint8(lc::BreakKind::Fixture);Out.Key=FixtureKey(Site,Fixture.Kind,Fixture.Ordinal);
    Out.Position=Fixture.Position;Out.Rotation=Fixture.Rotation;Out.Up=Fixture.Rotation.GetAxisZ();Out.SizeCm=Fixture.SizeCm;
    Out.ThresholdSizeCm=FMath::RoundToInt(Fixture.SizeCm.GetAbsMax());Out.Tint=Fixture.Tint;Out.bGlow=Fixture.bGlow;
    Out.Material=uint8(EVoyagerDebrisMaterial::Metal);Out.VisualMesh=Fixture.Visual;Out.bTopple=Fixture.Kind==0;
    return true;
}
void AVoyagerSettlement::CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out)
{
    for(const auto& Pair:Cities)
    {
        if(Voyager::CityPlanet(BuiltSystem,Pair.Key)!=Planet)continue;
        const int32 Site=Voyager::CitySite(BuiltSystem,Pair.Key);
        for(const FVoyagerFixture& Fixture:Pair.Value.Fixtures)
        {
            if(FVector::DistSquared(Fixture.Position,Centre)>FMath::Square(Reach+Fixture.SizeCm.GetAbsMax()))continue;
            FVoyagerBreakTarget Target;if(FixtureTarget(Planet,Site,Fixture,Target))Out.Add(Target);
        }
    }
}
bool AVoyagerSettlement::ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out)
{
    if(Hit.GetActor()!=this||Hit.Item==INDEX_NONE)return false;
    const auto* Mesh=Cast<UInstancedStaticMeshComponent>(Hit.GetComponent());if(!Mesh)return false;
    for(const auto& Pair:Cities)
        for(const FVoyagerFixture& Fixture:Pair.Value.Fixtures)
            for(const auto& Part:Fixture.Parts)
                if(Part.Key.Get()==Mesh&&Part.Value==Hit.Item)return FixtureTarget(Voyager::CityPlanet(BuiltSystem,Pair.Key),Voyager::CitySite(BuiltSystem,Pair.Key),Fixture,Out);
    return false;
}
void AVoyagerSettlement::PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh)
{
    if(Kind!=uint8(lc::BreakKind::Fixture))return;
    const int32 Site=int32((Key>>48)&0xffff);const uint8 FixtureKind=uint8((Key>>40)&0xff);const int32 Ordinal=int32(Key&0xffffffffu);
    auto* City=Cities.Find(Planet*SitesPerPlanet+Site);if(!City)return;
    for(FVoyagerFixture& Fixture:City->Fixtures)if(Fixture.Kind==FixtureKind&&Fixture.Ordinal==Ordinal){HideFixture(*City,Fixture);return;}
}
bool AVoyagerSettlement::FindNearestFixture(uint8 Kind,const FVector& From,double Range,FVoyagerBreakTarget& Out) const
{
    double Best=Range*Range;bool bFound=false;
    for(const auto& Pair:Cities)
        for(const FVoyagerFixture& Fixture:Pair.Value.Fixtures)
        {
            if(Fixture.Kind!=Kind||Fixture.bHidden)continue;
            const double Distance=FVector::DistSquared(Fixture.Position,From);if(Distance>=Best)continue;
            FVoyagerBreakTarget Target;if(!FixtureTarget(Voyager::CityPlanet(BuiltSystem,Pair.Key),Voyager::CitySite(BuiltSystem,Pair.Key),Fixture,Target))continue;
            Best=Distance;Out=Target;bFound=true;
        }
    return bFound;
}
bool AVoyagerSettlement::IsFixtureHidden(int32 Planet,uint64 Key) const
{
    const int32 Site=int32((Key>>48)&0xffff);const uint8 FixtureKind=uint8((Key>>40)&0xff);const int32 Ordinal=int32(Key&0xffffffffu);
    const auto* City=Cities.Find(Planet*SitesPerPlanet+Site);if(!City)return false;
    for(const FVoyagerFixture& Fixture:City->Fixtures)if(Fixture.Kind==FixtureKind&&Fixture.Ordinal==Ordinal)return Fixture.bHidden;
    return false;
}
