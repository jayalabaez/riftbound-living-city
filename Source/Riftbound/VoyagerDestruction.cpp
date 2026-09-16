#include "VoyagerDestruction.h"
#include "VoyagerExcavationField.h"
#include "VoyagerExcavation.h"
#include "VoyagerWorld.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerData.h"
#include "VoyagerLaw.h"
#include "VoyagerCitizen.h"
#include "VoyagerWildlife.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerPolice.h"
#include "VoyagerItemVisuals.h"
#include "Sound/SoundBase.h"
#include "RiftVisual.h"
#include "RiftCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "VoyagerBreakage.h"
#include "Engine/StaticMesh.h"
#include "livingcity/destruct/BuildingStructure.h"
#include "livingcity/world/Breakage.h"

namespace
{
    constexpr int32 MaxSavedDamageRecords=65536;
    struct FDebrisSurface
    {
        float Density=2300.f,Friction=.8f,Restitution=.08f,LinearDamping=.28f,AngularDamping=.7f,Impulse=18000.f;
    };
    struct FDestructionSettings
    {
        lc::StructureLimits Structure;
        FDebrisSurface Concrete;
        FDebrisSurface Glass{2500.f,.35f,.18f,.6f,1.2f,380.f};
        FDebrisSurface Wood{620.f,.6f,.12f,.45f,1.0f,9000.f};
        FDebrisSurface Metal{2700.f,.5f,.2f,.35f,.8f,6000.f};
        // Whole-instance breakage (D-050) and the rubble piles collapses leave behind.
        lc::BreakLimits Break;
        float RubbleDelay=8.f,ScorchReach=.5f,ChargeCraterRadius=440.f;
        int32 RubbleBoxes=96;
        int32 MaxDebris=160;
        float Lifetime=45.f;
        // A projectile opens base + damage * per-damage centimetres; glass clears a pane.
        float ImpactBreachBase=30.f,ImpactBreachPerDamage=.2f;
        // Supports feel a charge over this share of its damage radius.
        float BlastStructuralReach=.5f;
        int32 GlassBreachRadius=120,BlastBreachRadius=240;
        int32 ImpactChunks=8,GlassChunks=6,BlastChunks=18,CollapseBodies=72;
        // Physics level of detail: full simulation near a player, early sleep at middle range,
        // and beyond the far range small bodies are neither spawned nor kept.
        float FullRange=3000.f,FarRange=12000.f,CosmeticRange=25000.f,SmallBodyKg=200.f;
    };
    const FDestructionSettings& Settings()
    {
        static const FDestructionSettings Value=[]
        {
            FDestructionSettings S;FString Text;TSharedPtr<FJsonObject> Json;
            if(FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/destruction.json")))&&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)&&Json.IsValid())
            {
                auto Read=[&](const FString& Key,float& V,float Low,float High){double N;if(Json->TryGetNumberField(Key,N)&&FMath::IsFinite(N))V=float(FMath::Clamp(N,double(Low),double(High)));};
                auto ReadInt=[&](const FString& Key,int32& V,int32 Low,int32 High){float N=float(V);Read(Key,N,float(Low),float(High));V=FMath::RoundToInt(N);};
                ReadInt(TEXT("support_strength_centipoints"),S.Structure.supportStrength,100,60000);
                ReadInt(TEXT("required_regional_supports"),S.Structure.requiredSupports,1,4);
                ReadInt(TEXT("wall_loss_collapse_percent"),S.Structure.wallLossPercent,10,100);
                ReadInt(TEXT("breach_max_radius_cm"),S.Structure.breachMaxRadiusCm,40,1000);
                ReadInt(TEXT("breach_growth_cm"),S.Structure.breachGrowthCm,0,200);
                Read(TEXT("impact_breach_radius_cm"),S.ImpactBreachBase,10.f,200.f);
                Read(TEXT("impact_breach_radius_per_damage_cm"),S.ImpactBreachPerDamage,0.f,2.f);
                ReadInt(TEXT("glass_breach_radius_cm"),S.GlassBreachRadius,30,400);
                ReadInt(TEXT("blast_breach_radius_cm"),S.BlastBreachRadius,50,1000);
                Read(TEXT("blast_structural_reach_fraction"),S.BlastStructuralReach,.1f,1.f);
                ReadInt(TEXT("maximum_debris_bodies"),S.MaxDebris,12,256);
                static const TCHAR* Kinds[]={TEXT("tree"),TEXT("boulder"),TEXT("shrub"),TEXT("fixture"),TEXT("landmark")};
                for(int32 Kind=0;Kind<lc::BreakKindCount;++Kind)
                {
                    ReadInt(FString(Kinds[Kind])+TEXT("_break_damage"),S.Break.baseDamage[Kind],1,100000);
                    ReadInt(FString(Kinds[Kind])+TEXT("_break_damage_per_metre"),S.Break.damagePerMetre[Kind],0,100000);
                }
                Read(TEXT("rubble_delay_seconds"),S.RubbleDelay,0.f,60.f);
                ReadInt(TEXT("rubble_max_boxes"),S.RubbleBoxes,8,192);
                Read(TEXT("scorch_reach_fraction"),S.ScorchReach,.1f,1.f);
                Read(TEXT("charge_crater_radius_cm"),S.ChargeCraterRadius,0.f,2000.f);
                ReadInt(TEXT("impact_chunk_bodies"),S.ImpactChunks,0,24);
                ReadInt(TEXT("glass_chunk_bodies"),S.GlassChunks,0,24);
                ReadInt(TEXT("blast_chunk_bodies"),S.BlastChunks,0,48);
                ReadInt(TEXT("collapse_debris_bodies"),S.CollapseBodies,8,96);
                Read(TEXT("debris_lifetime_seconds"),S.Lifetime,8.f,45.f);
                float Full=S.FullRange*.01f,Far=S.FarRange*.01f,Cosmetic=S.CosmeticRange*.01f;
                Read(TEXT("physics_full_range_m"),Full,5.f,200.f);Read(TEXT("physics_far_range_m"),Far,20.f,600.f);
                Read(TEXT("physics_cosmetic_range_m"),Cosmetic,40.f,2000.f);Read(TEXT("physics_small_body_kg"),S.SmallBodyKg,1.f,1500.f);
                S.FullRange=Full*100.f;S.FarRange=FMath::Max(Far*100.f,S.FullRange);S.CosmeticRange=FMath::Max(Cosmetic*100.f,S.FarRange);
                auto Surface=[&](const FString& Prefix,FDebrisSurface& M)
                {
                    Read(Prefix+TEXT("_density_kg_m3"),M.Density,500.f,3500.f);
                    Read(Prefix+TEXT("_friction"),M.Friction,.05f,1.f);Read(Prefix+TEXT("_restitution"),M.Restitution,0.f,.35f);
                    Read(Prefix+TEXT("_linear_damping"),M.LinearDamping,.05f,3.f);Read(Prefix+TEXT("_angular_damping"),M.AngularDamping,.1f,3.f);
                    Read(Prefix+TEXT("_impulse_kg_cm_s"),M.Impulse,50.f,50000.f);
                };
                Surface(TEXT("concrete"),S.Concrete);Surface(TEXT("glass"),S.Glass);Surface(TEXT("wood"),S.Wood);Surface(TEXT("metal"),S.Metal);
            }
            else UE_LOG(LogTemp,Warning,TEXT("VOYAGER DESTRUCTION using bounded defaults: destruction.json unavailable"));
            return S;
        }();return Value;
    }
    bool ReadStructure(const FVoyagerBuildingDamage& Entry,lc::BuildingStructure& State)
    {
        if(!FMath::IsFinite(Entry.Integrity)||Entry.Integrity<0.f||Entry.Integrity>1200.f)return false;
        return lc::RestoreStructure(State,FMath::RoundToInt(double(Entry.Integrity)*100.0),Entry.BrokenGlassFloors,
            std::span<const lc::u16>(Entry.SupportDamage.GetData(),Entry.SupportDamage.Num()),Entry.CollapsedFromFloor,
            std::span<const lc::u16>(Entry.Breaches.GetData(),Entry.Breaches.Num()));
    }
    void WriteStructure(const lc::BuildingStructure& State,FVoyagerBuildingDamage& Entry)
    {
        Entry.Integrity=float(State.integrity)*.01f;Entry.BrokenGlassFloors=State.brokenGlassFloors;Entry.CollapsedFromFloor=State.collapsedFromFloor;
        const bool HasSupportDamage=std::any_of(State.supportDamage.begin(),State.supportDamage.end(),[](lc::u16 D){return D!=0;});
        Entry.SupportDamage.Reset();
        if(HasSupportDamage)Entry.SupportDamage.Append(State.supportDamage.data(),lc::StructureSupportCount);
        Entry.Breaches.SetNum(State.breachCount*lc::StructureBreachFields);
        for(int32 Index=0;Index<State.breachCount;++Index)lc::PackBreach(State.breaches[Index],&Entry.Breaches[Index*lc::StructureBreachFields]);
    }
    bool ValidDamage(const FVoyagerBuildingDamage& Entry)
    {
        lc::BuildingStructure Structure;
        return Entry.System>0&&Entry.Planet>=0&&Entry.Planet<Voyager::PlanetCount&&
            Entry.Site>=0&&Entry.Site<AVoyagerSettlement::SitesPerPlanet&&Entry.Building>=0&&Entry.Building<AVoyagerSettlement::BuildingCount()&&
            ReadStructure(Entry,Structure);
    }
    uint64 DamageKey(const FVoyagerBuildingDamage& Entry)
    {
        return (uint64(uint32(Entry.System))<<10)|uint64(Entry.Planet*180+Entry.Site*60+Entry.Building);
    }
    lc::StructureShape ShapeOf(const FVoyagerBuildingInfo& Info)
    {
        auto Cm=[](double V){return int32(FMath::RoundToInt(FMath::Clamp(V,0.,100000.)));};
        return {Info.FloorCount,Cm(Info.Width),Cm(Info.Depth),Cm(Info.FloorHeight)};
    }
    /** Quantized building-frame centimetres; the pure rule rejects anything out of reach. */
    FIntVector LocalCm(const FVector& Local)
    {
        auto Quantize=[](double V){return int32(FMath::RoundToInt(FMath::Clamp(V,-30000.0,30000.0)));};
        return FIntVector(Quantize(Local.X),Quantize(Local.Y),Quantize(Local.Z));
    }
}

AVoyagerDebris::AVoyagerDebris()
{
    bReplicates=true;SetReplicateMovement(false);SetNetUpdateFrequency(12);PrimaryActorTick.bCanEverTick=true;
    Body=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ChaosFragment"));SetRootComponent(Body);
    Body->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
    Body->SetMobility(EComponentMobility::Movable);Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Body->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);Body->SetCollisionResponseToChannel(ECC_WorldDynamic,ECR_Ignore);
    Body->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);Body->SetCollisionResponseToChannel(ECC_Camera,ECR_Ignore);
    Body->SetEnableGravity(false);Body->SetCanEverAffectNavigation(false);
    Body->SetLinearDamping(.5f);Body->SetAngularDamping(.8f);Body->BodyInstance.bUseCCD=true;
    // A mesh riding on the physics cube: the felled tree, the lamp globe. Its scale is its own,
    // not the cube's, and its origin can sit off the cube's centre (a tree's is at its base).
    Visual=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DebrisVisual"));Visual->SetupAttachment(Body);
    Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);Visual->SetGenerateOverlapEvents(false);Visual->SetCanEverAffectNavigation(false);
    Visual->SetUsingAbsoluteScale(true);Visual->SetVisibility(false);
    SetNetCullDistanceSquared(FMath::Square(90000.f));
}
namespace
{
    UStaticMesh* DebrisVisualMesh(EVoyagerDebrisVisual Visual)
    {
        static const TCHAR* Nature[]={TEXT("SM_Broadleaf"),TEXT("SM_Conifer"),TEXT("SM_DryShrub"),TEXT("SM_Grass"),TEXT("SM_Fern"),TEXT("SM_Boulder")};
        switch(Visual)
        {
        case EVoyagerDebrisVisual::Body:return nullptr;
        case EVoyagerDebrisVisual::Cylinder:return LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
        case EVoyagerDebrisVisual::Sphere:return LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        case EVoyagerDebrisVisual::Cone:return LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cone.Cone"));
        default:
            {
                const int32 Index=int32(Visual)-1;
                if(Index<0||Index>=int32(UE_ARRAY_COUNT(Nature)))return nullptr;
                return LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Game/Nature/Meshes/%s.%s"),Nature[Index],Nature[Index]));
            }
        }
    }
    const FDebrisSurface& SurfaceFor(EVoyagerDebrisMaterial Material)
    {
        switch(Material)
        {
        case EVoyagerDebrisMaterial::Glass:return Settings().Glass;
        case EVoyagerDebrisMaterial::Wood:return Settings().Wood;
        case EVoyagerDebrisMaterial::Metal:return Settings().Metal;
        default:return Settings().Concrete;
        }
    }
}
void AVoyagerDebris::BeginPlay()
{
    Super::BeginPlay();OnRep_Appearance();
    // Clients interpolate authoritative rubble poses; running local collision or
    // local Chaos would create a different obstacle course for each player.
    if(!HasAuthority())Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}
void AVoyagerDebris::OnRep_Position()
{
    if(!bReceivedPosition&&!Position.ContainsNaN())SetActorLocationAndRotation(Position,Rotation);
    bReceivedPosition=true;
}
void AVoyagerDebris::OnRep_Recycled()
{
    // A reused body represents a new fragment. Never interpolate its old rubble
    // position through the city to the next blast location.
    bReceivedPosition=false;OnRep_Position();
}
void AVoyagerDebris::OnRep_Appearance()
{
    Body->SetWorldScale3D(Scale);
    const bool bGlassPiece=BodyMaterial==uint8(EVoyagerDebrisMaterial::Glass);
    // A riding mesh replaces the cube's own look; the cube still carries the physics.
    UStaticMesh* Riding=GetNetMode()==NM_DedicatedServer?nullptr:DebrisVisualMesh(EVoyagerDebrisVisual(VisualMesh));
    if(Visual)
    {
        Visual->SetStaticMesh(Riding);
        Visual->SetVisibility(Riding!=nullptr);
        Visual->SetWorldScale3D(VisualScale);
        // A child's relative location is in the cube's scaled frame, so a centimetre offset
        // along the cube's height divides by that height in metres.
        Visual->SetRelativeLocation(FVector(0,0,double(VisualOffsetCm)/FMath::Max(Scale.Z,.004)));
        if(Riding&&VisualMesh>=uint8(EVoyagerDebrisVisual::Cylinder))
        {
            if(bGlowPiece){Visual->SetMaterial(0,RiftVisual::Material(this,Tint,true));}
            else{auto* Plain=RiftVisual::Material(this,Tint);Plain->SetScalarParameterValue(TEXT("Roughness"),.7f);Visual->SetMaterial(0,Plain);}
        }
        Visual->SetCastShadow(Riding!=nullptr&&!bGlowPiece);
    }
    Body->SetVisibility(Riding==nullptr);
    if(bGlassPiece)
    {
        if(auto* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerGlass.M_VoyagerGlass")))Body->SetMaterial(0,Material);
        else Body->SetMaterial(0,RiftVisual::Material(this,Tint));
    }
    else if(SurfaceType!=255&&(SurfaceMaterial||LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior"))))
    {
        // Broken wall and slab sections wear the same room material as the piece they left.
        if(!SurfaceMaterial)SurfaceMaterial=UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior")),this);
        SurfaceMaterial->SetVectorParameterValue(TEXT("Tint"),Tint);
        SurfaceMaterial->SetScalarParameterValue(TEXT("SurfaceType"),float(SurfaceType));
        SurfaceMaterial->SetScalarParameterValue(TEXT("BumpStrength"),.10f);
        Body->SetMaterial(0,SurfaceMaterial);
    }
    else
    {
        auto* Material=RiftVisual::Material(this,Tint);Material->SetScalarParameterValue(TEXT("Roughness"),.88f);Body->SetMaterial(0,Material);
    }
    Body->SetCastShadow(!bGlassPiece&&Riding==nullptr);
}
void AVoyagerDebris::InitializePiece(const FVoyagerDebrisSpec& Spec)
{
    const FTransform& Transform=Spec.World;const FVector Impulse=Spec.Impulse,Velocity=Spec.Velocity;
    if(!HasAuthority()||Transform.ContainsNaN()||Impulse.ContainsNaN()||Velocity.ContainsNaN()||Spec.VisualScale.ContainsNaN()||!FMath::IsFinite(Spec.VisualOffsetCm)||
        Spec.System<1||Spec.Planet<0||Spec.Planet>=Voyager::PlanetCount){Destroy();return;}
    const bool Glass=Spec.Material==EVoyagerDebrisMaterial::Glass;
    // Recycling resets the body rather than allocating beyond the shared pool cap.
    Body->SetSimulatePhysics(false);Age=0;System=Spec.System;Planet=Spec.Planet;Tint=Spec.Tint;BodyMaterial=uint8(Spec.Material);SurfaceType=Glass?255:Spec.SurfaceType;++PieceSerial;
    VisualMesh=uint8(Spec.Visual);VisualScale=Spec.VisualScale.GetAbs().BoundToBox(FVector(.01),FVector(50));VisualOffsetCm=FMath::Clamp(Spec.VisualOffsetCm,-5000.f,5000.f);bGlowPiece=Spec.bGlow;
    Scale=Transform.GetScale3D().GetAbs().BoundToBox(FVector(.004),FVector(20));
    SetActorTransform(FTransform(Transform.GetRotation(),Transform.GetLocation(),Scale),false,nullptr,ETeleportType::TeleportPhysics);
    Position=GetActorLocation();Rotation=GetActorQuat();OnRep_Appearance();
    const auto& Material=SurfaceFor(Spec.Material);
    if(!ContactMaterial)ContactMaterial=NewObject<UPhysicalMaterial>(this);
    ContactMaterial->Friction=Material.Friction;ContactMaterial->StaticFriction=Material.Friction;
    ContactMaterial->Restitution=Material.Restitution;ContactMaterial->Density=Material.Density*.001f;
    ContactMaterial->bOverrideRestitutionCombineMode=true;ContactMaterial->RestitutionCombineMode=EFrictionCombineMode::Min;
    Body->SetPhysMaterialOverride(ContactMaterial);Body->SetLinearDamping(Material.LinearDamping);Body->SetAngularDamping(Material.AngularDamping);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);Body->SetSimulatePhysics(true);
    const float MassKg=FMath::Clamp(float(Scale.X*Scale.Y*Scale.Z)*Material.Density,.05f,1500.f);
    Body->SetMassOverrideInKg(NAME_None,MassKg,true);Body->SetPhysicsLinearVelocity(Velocity.GetClampedToMaxSize(5000));
    Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
    // Impulse is momentum (kg cm/s), so equally pushed large chunks move slower.
    Body->AddImpulse(Impulse.GetClampedToMaxSize(MassKg*2200.f),NAME_None,false);
    Body->SetPhysicsAngularVelocityInDegrees(Transform.GetRotation().RotateVector(Spec.AngularDegrees.GetClampedToMaxSize(720))*(Glass?2.f:.5f));
    SetLifeSpan(Settings().Lifetime);ForceNetUpdate();
}
void AVoyagerDebris::Tick(float D)
{
    Super::Tick(D);Age+=D;
    if(HasAuthority())
    {
        if(auto State=GetWorld()->GetGameState<AVoyagerState>();!State||State->SystemSeed!=System){Destroy();return;}
        if(Age>=NextRangeCheck){NextRangeCheck=Age+.5f;NearestPlayerCm=AVoyagerDestruction::NearestPlayerDistance(GetWorld(),GetActorLocation());}
        const auto& Lod=Settings();
        if(Body->IsSimulatingPhysics())
        {
            // Nobody sees a small chunk tumble beyond the far range; release its body.
            if(NearestPlayerCm>Lod.FarRange&&Age>2&&Body->GetMass()<Lod.SmallBodyKg){Destroy();return;}
            Body->AddForce(-Voyager::SurfaceNormal(System,Planet,GetActorLocation())*980.f,NAME_None,true);
            if(Body->GetPhysicsLinearVelocity().SizeSquared()>FMath::Square(5000.))Body->SetPhysicsLinearVelocity(Body->GetPhysicsLinearVelocity().GetClampedToMaxSize(5000));
            // D-048 A1 S6: a piece inside presented rock for a second, or below the record floor,
            // is gone; under a lid the old altitude rule holds, and a piece lying in a crater stays.
            {
                const FVector L=GetActorLocation();const double Altitude=Voyager::SurfaceAltitude(System,Planet,L);
                if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld()))
                {
                    if(FVector::Dist(L,Voyager::PlanetCenter(System,Planet))<Voyager::PlanetRadius(System,Planet)-297000.0){Destroy();return;}
                    if(Terrain->ExcavationSolidDepth(Planet,L)>250){if(SolidSince<0)SolidSince=Age;else if(Age-SolidSince>1.f){Destroy();return;}}
                    else SolidSince=-1.f;
                    if(Altitude<-250&&!Terrain->IsColumnPresented(VoyagerExcavation::ColumnOf(Planet,Voyager::SurfaceNormal(System,Planet,L)))){Destroy();return;}
                }
                else if(Altitude<-250){Destroy();return;}
            }
            const float SleepAge=NearestPlayerCm<=Lod.FullRange?10.f:NearestPlayerCm<=Lod.FarRange?4.f:2.f;
            if(Age>SleepAge&&Body->GetPhysicsLinearVelocity().SizeSquared()<FMath::Square(15.0)&&Body->GetPhysicsAngularVelocityInDegrees().SizeSquared()<FMath::Square(10.0))
                Body->SetSimulatePhysics(false);
        }
        Position=GetActorLocation();Rotation=GetActorQuat();
    }
    else
    {if(!bReceivedPosition||Position.ContainsNaN())return;SetActorLocation(FVector::DistSquared(GetActorLocation(),Position)>1.e10?Position:FMath::VInterpTo(GetActorLocation(),Position,D,18));SetActorRotation(FQuat::Slerp(GetActorQuat(),Rotation,FMath::Clamp(D*18.f,0.f,1.f)));}
}
void AVoyagerDebris::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerDebris,Position);DOREPLIFETIME(AVoyagerDebris,Rotation);DOREPLIFETIME(AVoyagerDebris,Scale);DOREPLIFETIME(AVoyagerDebris,Tint);DOREPLIFETIME(AVoyagerDebris,BodyMaterial);DOREPLIFETIME(AVoyagerDebris,SurfaceType);DOREPLIFETIME(AVoyagerDebris,VisualMesh);DOREPLIFETIME(AVoyagerDebris,VisualScale);DOREPLIFETIME(AVoyagerDebris,VisualOffsetCm);DOREPLIFETIME(AVoyagerDebris,bGlowPiece);DOREPLIFETIME(AVoyagerDebris,PieceSerial);}

AVoyagerBlastCloud::AVoyagerBlastCloud()
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=false;
    Puffs=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("DustPuffs"));SetRootComponent(Puffs);
    Puffs->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere")));
    Puffs->SetMobility(EComponentMobility::Movable);Puffs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Puffs->SetCastShadow(false);Puffs->SetCanEverAffectNavigation(false);
}
void AVoyagerBlastCloud::BeginPlay()
{
    Super::BeginPlay();SetLifeSpan(2.8f);
    if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/M_CosmosDust.M_CosmosDust")))
    {
        DustMaterial=UMaterialInstanceDynamic::Create(Base,this);Puffs->SetMaterial(0,DustMaterial);
        DustMaterial->SetScalarParameterValue(TEXT("DustOpacity"),.30f);
    }
    else {UE_LOG(LogTemp,Warning,TEXT("VOYAGER DESTRUCTION MISSING DUST MATERIAL"));Puffs->SetVisibility(false);}
    FRandomStream Random(3817);
    for(int32 Index=0;Index<12;++Index)
    {
        FVector Direction=Random.VRand();Direction.Z=FMath::Abs(Direction.Z)*.8+.15;Directions.Add(Direction);
        Puffs->AddInstance(FTransform(FQuat::Identity,FVector::ZeroVector,FVector(.1)));
    }
}
void AVoyagerBlastCloud::Tick(float D)
{
    Super::Tick(D);Age+=D;const float Spread=1.f-FMath::Exp(-Age*2.1f);
    const float Fade=1.f-FMath::SmoothStep(.9f,2.8f,Age);
    if(DustMaterial)DustMaterial->SetScalarParameterValue(TEXT("DustOpacity"),.30f*Fade);
    for(int32 Index=0;Index<Directions.Num();++Index)
    {
        const FVector Position=Directions[Index]*Radius*.40f*Spread+FVector(0,0,Age*75);
        const float Size=(.25f+Spread*Radius/280.f)*(.72f+.09f*(Index%4));
        Puffs->UpdateInstanceTransform(Index,FTransform(FQuat::Identity,Position,FVector(Size)),false,Index==Directions.Num()-1,true);
    }
}

AVoyagerDemolitionCharge::AVoyagerDemolitionCharge()
{bReplicates=true;SetReplicateMovement(true);PrimaryActorTick.bCanEverTick=true;Body=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Charge"));SetRootComponent(Body);Body->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);Body->SetVisibility(false);}
void AVoyagerDemolitionCharge::BeginPlay()
{
    Super::BeginPlay();
    // The proxy root stays unscaled: item geometry uses actual centimetres.
    if(!VoyagerItemVisuals::Build(this,Body,EVoyagerItem::DemolitionCharge)&&GetNetMode()!=NM_DedicatedServer)
    {Body->SetVisibility(true);Body->SetRelativeScale3D(FVector(.27,.18,.1));Body->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.07f,.085f,.075f)));}
}
void AVoyagerDemolitionCharge::Arm(AController* Controller){InstigatorController=Controller;}
void AVoyagerDemolitionCharge::Tick(float D){Super::Tick(D);if(HasAuthority()&&(Fuse-=D)<=0){if(auto System=AVoyagerDestruction::Find(GetWorld()))System->Explode(GetActorLocation(),InstigatorController.Get(),FVoyagerBlastProfile::Charge(),GetActorUpVector());Destroy();}}

bool FVoyagerBuildingDamage::NetSerialize(FArchive& Ar,UPackageMap* Map,bool& bOutSuccess)
{
    uint32 Values[5]={uint32(System),uint32(Planet),uint32(Site),uint32(Building),uint32(CollapsedFromFloor)};
    for(uint32& Value:Values)Ar.SerializeIntPacked(Value);
    Ar<<Integrity;Ar<<BrokenGlassFloors;
    uint32 Supports=uint32(SupportDamage.Num()),Openings=uint32(Breaches.Num());
    Ar.SerializeIntPacked(Supports);Ar.SerializeIntPacked(Openings);
    if(Ar.IsLoading())
    {
        if(Ar.IsError()||Supports>uint32(lc::StructureSupportCount)||Openings>uint32(lc::StructureBreachFieldCount)){Ar.SetError();bOutSuccess=false;return false;}
        System=int32(Values[0]);Planet=int32(Values[1]);Site=int32(Values[2]);Building=int32(Values[3]);CollapsedFromFloor=int32(Values[4]);
        SupportDamage.SetNumUninitialized(int32(Supports));Breaches.SetNumUninitialized(int32(Openings));
    }
    if(Supports>0)Ar.Serialize(SupportDamage.GetData(),int64(Supports)*sizeof(uint16));
    if(Openings>0)Ar.Serialize(Breaches.GetData(),int64(Openings)*sizeof(uint16));
    bOutSuccess=!Ar.IsError();
    return bOutSuccess;
}

AVoyagerDamageShard::AVoyagerDamageShard()
{
    bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);SetNetUpdateFrequency(2);
    PrimaryActorTick.bCanEverTick=false;
}
void AVoyagerDamageShard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AVoyagerDamageShard,Shard,COND_InitialOnly);DOREPLIFETIME(AVoyagerDamageShard,Records);
}
void AVoyagerDamageShard::BeginPlay()
{
    Super::BeginPlay();
    if(HasAuthority())return;
    if(auto* Destruction=AVoyagerDestruction::Find(GetWorld())){Destruction->RegisterShard(this);Destruction->NotifyReplicatedDamage();}
}
void AVoyagerDamageShard::OnRep_Records()
{
    if(auto* Destruction=AVoyagerDestruction::Find(GetWorld()))Destruction->NotifyReplicatedDamage();
}

AVoyagerDestruction::AVoyagerDestruction(){bReplicates=true;bAlwaysRelevant=true;SetNetUpdateFrequency(6);PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.2f;}
AVoyagerDestruction* AVoyagerDestruction::Find(const UWorld* World){if(World)for(TActorIterator<AVoyagerDestruction> It(World);It;++It)return *It;return nullptr;}
int32 AVoyagerDestruction::ShardCount(){return Voyager::PlanetCount*AVoyagerSettlement::SitesPerPlanet*ShardsPerCity;}
int32 AVoyagerDestruction::ShardIndex(int32 Planet,int32 Site,int32 Building)
{
    const int32 Buildings=AVoyagerSettlement::BuildingCount();
    if(Planet<0||Planet>=Voyager::PlanetCount||Site<0||Site>=AVoyagerSettlement::SitesPerPlanet||Building<0||Building>=Buildings)return INDEX_NONE;
    return (Planet*AVoyagerSettlement::SitesPerPlanet+Site)*ShardsPerCity+Building*ShardsPerCity/Buildings;
}
void AVoyagerDestruction::OnExcavationPresented(int32 Planet,const FBox& Bounds)
{
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State||!Bounds.IsValid)return;
    const FBox World=Bounds.ShiftBy(Voyager::PlanetCenter(State->SystemSeed,Planet));
    for(AVoyagerDebris* Piece:Debris)
        if(IsValid(Piece)&&Piece->Body&&!Piece->Body->IsSimulatingPhysics()&&World.IsInsideOrOn(Piece->GetActorLocation()))Piece->Body->SetSimulatePhysics(true);
}
void AVoyagerDestruction::BeginPlay()
{
    Super::BeginPlay();
    // Slices that arrived before this actor register now.
    if(!HasAuthority())for(TActorIterator<AVoyagerDamageShard> It(GetWorld());It;++It)RegisterShard(*It);
}
void AVoyagerDestruction::RegisterShard(AVoyagerDamageShard* Shard)
{
    if(!Shard||Shard->Shard<0||Shard->Shard>=ShardCount())return;
    if(ClientShards.Num()<ShardCount())ClientShards.SetNum(ShardCount());
    ClientShards[Shard->Shard]=Shard;
}
void AVoyagerDestruction::NotifyReplicatedDamage()
{
    // Present replicated openings in the frame they arrive rather than a quarter second later.
    ++ClientRevision;
    for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It)It->ApplyDestruction();
}
void AVoyagerDestruction::PublishShard(int32 Index)
{
    if(!HasAuthority()||Index<0||Index>=ShardCount())return;
    TArray<FVoyagerBuildingDamage> Slice;
    for(const auto& Entry:Current)if(ShardIndex(Entry.Planet,Entry.Site,Entry.Building)==Index)Slice.Add(Entry);
    // Building order keeps unchanged records in place, so only a changed record is resent.
    Slice.StableSort([](const FVoyagerBuildingDamage& A,const FVoyagerBuildingDamage& B){return A.Building<B.Building;});
    if(Shards.Num()<ShardCount())Shards.SetNum(ShardCount());
    AVoyagerDamageShard* Shard=Shards[Index];
    if(!IsValid(Shard))
    {
        if(Slice.IsEmpty())return;
        FActorSpawnParameters Parameters;Parameters.Owner=this;Parameters.bDeferConstruction=true;
        Shard=GetWorld()->SpawnActor<AVoyagerDamageShard>(AVoyagerDamageShard::StaticClass(),FTransform::Identity,Parameters);
        if(!Shard)return;
        Shard->Shard=Index;Shard->FinishSpawning(FTransform::Identity);Shards[Index]=Shard;
    }
    Shard->Records=MoveTemp(Slice);Shard->ForceNetUpdate();
}
void AVoyagerDestruction::PublishAllShards()
{
    if(!HasAuthority())return;
    for(int32 Index=0;Index<ShardCount();++Index)PublishShard(Index);
}
void AVoyagerDestruction::Tick(float D)
{
    Super::Tick(D);
    if(!bBoundPresented)if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld())){Terrain->OnExcavationPresented.AddUObject(this,&AVoyagerDestruction::OnExcavationPresented);bBoundPresented=true;}
    if(!HasAuthority())return;auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(ActiveSystem!=State->SystemSeed)
    {
        Archived.RemoveAll([this](const auto& Entry){return Entry.System==ActiveSystem;});Archived.Append(Current);Current.Reset();ActiveSystem=State->SystemSeed;
        for(const auto& Entry:Archived)if(Entry.System==ActiveSystem)Current.Add(Entry);
        Archived.RemoveAll([this](const auto& Entry){return Entry.System==ActiveSystem;});
        ++DamageRevision;PublishAllShards();
    }
    Debris.RemoveAll([](const auto& Piece){return !IsValid(Piece);});
}
const FVoyagerBuildingDamage* AVoyagerDestruction::FindDamage(int32 S,int32 P,int32 C,int32 B) const
{
    if(HasAuthority()){for(const auto& Entry:Current)if(Entry.Matches(S,P,C,B))return &Entry;return nullptr;}
    const int32 Index=ShardIndex(P,C,B);
    if(const AVoyagerDamageShard* Shard=ClientShards.IsValidIndex(Index)?ClientShards[Index].Get():nullptr)
        for(const auto& Entry:Shard->Records)if(Entry.Matches(S,P,C,B))return &Entry;
    return nullptr;
}
int32 AVoyagerDestruction::SurvivingFloors(const FVoyagerBuildingDamage* Damage,int32 Floors)
{return Damage?lc::StandingFloors(Damage->CollapsedFromFloor,Floors):Floors;}
int32 AVoyagerDestruction::DebrisCount() const {int32 Count=0;for(const auto& Piece:Debris)if(IsValid(Piece))++Count;return Count;}
double AVoyagerDestruction::NearestPlayerDistance(const UWorld* World,const FVector& At)
{
    double Nearest=TNumericLimits<double>::Max();
    if(World)for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
        if(const APlayerController* PC=It->Get())if(const APawn* Pawn=PC->GetPawn())
            Nearest=FMath::Min(Nearest,FVector::DistSquared(Pawn->GetActorLocation(),At));
    return Nearest==TNumericLimits<double>::Max()?Nearest:FMath::Sqrt(Nearest);
}
bool AVoyagerDestruction::DamageHit(const FHitResult& Hit,float Amount,AController* DamageInstigator)
{
    auto City=Cast<AVoyagerSettlement>(Hit.GetActor());if(!City)return false;
    int32 System=0,Planet=0,Site=0,Building=0;
    if(!City->ResolveBuildingHit(Hit,System,Planet,Site,Building))return false;
    return DamageBuilding(System,Planet,Site,Building,Amount,Hit.ImpactPoint,DamageInstigator,Hit.GetComponent()&&Hit.GetComponent()->ComponentHasTag(TEXT("VoyagerGlass")));
}
bool AVoyagerDestruction::DamageBuilding(int32 S,int32 P,int32 C,int32 B,float Amount,FVector Impact,AController* DamageInstigator,bool bGlass)
{
    if(!HasAuthority()||!FMath::IsFinite(Amount)||Amount<=0||S!=ActiveSystem||S<1||P<0||P>=Voyager::PlanetCount||
        C<0||C>=AVoyagerSettlement::SitesPerPlanet||B<0||B>=AVoyagerSettlement::BuildingCount()||Impact.ContainsNaN())return false;
    FVoyagerBuildingInfo Info;if(!AVoyagerSettlement::GetBuildingInfo(S,P,C,B,Info))return false;
    lc::BuildingStructure Structure;
    if(const auto* Entry=FindDamage(S,P,C,B);Entry&&!ReadStructure(*Entry,Structure))return false;
    const int32 Before=lc::StandingFloors(Structure,Info.FloorCount);
    const FIntVector At=LocalCm(Info.Rotation.UnrotateVector(Impact-Info.Floor));
    const int32 Radius=bGlass?Settings().GlassBreachRadius:FMath::RoundToInt(Settings().ImpactBreachBase+FMath::Min(Amount,1200.f)*Settings().ImpactBreachPerDamage);
    if(!lc::ApplyBreach(Structure,ShapeOf(Info),At.X,At.Y,At.Z,FMath::Max(1,Radius),bGlass?lc::BreachKind::Glass:lc::BreachKind::Structure,Settings().Structure))return false;
    return CommitDamage(S,P,C,B,Info,Structure,Before,Impact,float(FMath::Min(Radius,Settings().Structure.breachMaxRadiusCm)),DamageInstigator,
        bGlass?Settings().GlassChunks:Settings().ImpactChunks,bGlass,false);
}
bool AVoyagerDestruction::BlastBuilding(int32 S,int32 P,int32 C,int32 B,float Amount,FVector Centre,float Radius,AController* DamageInstigator,float BreachRadius)
{
    if(!HasAuthority()||!FMath::IsFinite(Amount)||Amount<=0||!FMath::IsFinite(Radius)||Radius<1||S!=ActiveSystem||S<1||P<0||P>=Voyager::PlanetCount||
        C<0||C>=AVoyagerSettlement::SitesPerPlanet||B<0||B>=AVoyagerSettlement::BuildingCount()||Centre.ContainsNaN()||!FMath::IsFinite(BreachRadius))return false;
    FVoyagerBuildingInfo Info;if(!AVoyagerSettlement::GetBuildingInfo(S,P,C,B,Info))return false;
    lc::BuildingStructure Structure;
    if(const auto* Entry=FindDamage(S,P,C,B);Entry&&!ReadStructure(*Entry,Structure))return false;
    const int32 Before=lc::StandingFloors(Structure,Info.FloorCount);
    const FVector Local=Info.Rotation.UnrotateVector(Centre-Info.Floor);
    // The nearest surviving surface, including blasts above collapsed upper storeys. Keep a
    // roof contact inside the top storey's half-open range; a ruin offers its ground slab.
    const FVector Surface(FMath::Clamp(Local.X,-Info.Width*.5,Info.Width*.5),FMath::Clamp(Local.Y,-Info.Depth*.5,Info.Depth*.5),
        FMath::Clamp(Local.Z,0.,Before>0?Before*Info.FloorHeight-1.0:0.));
    const float Reach=FMath::Min(Radius*Settings().BlastStructuralReach,100000.f);
    if(Reach<1||FVector::DistSquared(Local,Surface)>=FMath::Square(double(Reach)))return false;
    const FIntVector From=LocalCm(Local),At=LocalCm(Surface);
    lc::StructureBlast Blast;
    Blast.centreX=From.X;Blast.centreY=From.Y;Blast.centreZ=From.Z;Blast.surfaceX=At.X;Blast.surfaceY=At.Y;Blast.surfaceZ=At.Z;
    Blast.radiusCm=FMath::RoundToInt(Reach);
    Blast.breachRadiusCm=BreachRadius>=1.f?FMath::Clamp(FMath::RoundToInt(BreachRadius),1,lc::StructureBreachRadiusLimitCm):Settings().BlastBreachRadius;
    Blast.damage=FMath::Max(1,FMath::RoundToInt(FMath::Min(Amount,1200.f)*100.f));
    if(!lc::ApplyBlast(Structure,ShapeOf(Info),Blast,Settings().Structure))return false;
    return CommitDamage(S,P,C,B,Info,Structure,Before,Info.Floor+Info.Rotation.RotateVector(Surface),float(Blast.breachRadiusCm),DamageInstigator,
        Settings().BlastChunks,false,true);
}
bool AVoyagerDestruction::CommitDamage(int32 S,int32 P,int32 C,int32 B,const FVoyagerBuildingInfo& Info,const lc::BuildingStructure& Structure,
    int32 Before,FVector Impact,float OpeningRadius,AController* DamageInstigator,int32 ChunkBudget,bool bGlass,bool bBlast)
{
    auto Entry=Current.FindByPredicate([&](const auto& Item){return Item.Matches(S,P,C,B);});
    if(!Entry)
    {
        if(Archived.Num()+Current.Num()>=MaxSavedDamageRecords)return false;
        FVoyagerBuildingDamage New;New.System=S;New.Planet=P;New.Site=C;New.Building=B;Entry=&Current.Add_GetRef(New);
    }
    WriteStructure(Structure,*Entry);
    const int32 After=lc::StandingFloors(Structure,Info.FloorCount);++DamageRevision;PublishShard(ShardIndex(P,C,B));
    // Present first: fallen storeys and opened cells lose their collision before any body
    // spawns where they stood.
    FVoyagerChunkRequest Request;Request.CityKey=P*AVoyagerSettlement::SitesPerPlanet+C;Request.Building=B;Request.Budget=ChunkBudget;
    Request.Impact=Impact;Request.ImpactRadius=OpeningRadius;
    const double PresentStarted=FPlatformTime::Seconds();
    for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It)It->ApplyDestruction(&Request);
    const double EmitStarted=FPlatformTime::Seconds();LastPresentMs=(EmitStarted-PresentStarted)*1000.0;
    LastCollapse=0;
    if(After<Before)
    {
        LastCollapse=EmitCollapse(Info,S,P,C,B,After,Before);
        BlastEffect(Info.Floor+Info.Up*(After*Info.FloorHeight+200),1600);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION COLLAPSE system=%d planet=%d site=%d building=%d floors_before=%d floors_after=%d collapse_bodies=%d debris=%d"),
            S,P,C,B,Before,After,LastCollapse,DebrisCount());
    }
    FRandomStream Random(int32(Voyager::Hash(uint32(DamageRevision)*2246822519u^uint32(B))));
    for(const FVoyagerFragmentChunk& Chunk:Request.Chunks)
    {
        const float Impulse=(Chunk.bGlass?Settings().Glass.Impulse:Settings().Concrete.Impulse)*(bBlast?4.f:1.f)*Random.FRandRange(.65f,1.25f);
        EmitFragment(Chunk.World,Chunk.Tint,Chunk.Direction*Impulse,FVector::ZeroVector,S,P,Chunk.bGlass,Chunk.SurfaceType);
    }
    LastChunks=Request.Chunks.Num();
    // Settlement geometry is built only near players; elsewhere a hit still throws some rubble.
    if(LastChunks==0&&LastCollapse==0)EmitDebris(Impact,Info.Up,S,P,bBlast?6:bGlass?3:2,bGlass);
    LastEmitMs=(FPlatformTime::Seconds()-EmitStarted)*1000.0;
    if(!bBlast)ImpactEffect(Impact,bGlass);
    if(auto Law=AVoyagerLaw::Find(GetWorld()))Law->ReportCrime(DamageInstigator,Impact,25,TEXT("property destruction"));
    if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();return true;
}
AVoyagerDebris* AVoyagerDestruction::AcquireDebris(FVector At)
{
    Debris.RemoveAll([](const auto& Piece){return !IsValid(Piece);});
    if(Debris.Num()<Settings().MaxDebris)
    {
        FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Piece=GetWorld()->SpawnActor<AVoyagerDebris>(At,FRotator::ZeroRotator,Params);if(Piece)Debris.Add(Piece);
        return Piece;
    }
    NextRecycledPiece%=Debris.Num();return Debris[NextRecycledPiece++];
}
void AVoyagerDestruction::EmitFragment(const FTransform& World,FLinearColor Color,FVector Impulse,FVector Velocity,int32 S,int32 P,bool bGlass,uint8 Surface)
{
    FVoyagerDebrisSpec Spec;Spec.World=World;Spec.Tint=Color;Spec.Impulse=Impulse;Spec.Velocity=Velocity;Spec.System=S;Spec.Planet=P;
    Spec.Material=bGlass?EVoyagerDebrisMaterial::Glass:EVoyagerDebrisMaterial::Concrete;Spec.SurfaceType=Surface;
    EmitBody(Spec);
}
bool AVoyagerDestruction::EmitBody(const FVoyagerDebrisSpec& Spec)
{
    if(!HasAuthority()||Spec.World.ContainsNaN()||Spec.System<1||Spec.Planet<0||Spec.Planet>=Voyager::PlanetCount)return false;
    const FVector Scale=Spec.World.GetScale3D().GetAbs();
    const double Kg=Scale.X*Scale.Y*Scale.Z*SurfaceFor(Spec.Material).Density;
    if(Kg<Settings().SmallBodyKg&&NearestPlayerDistance(GetWorld(),Spec.World.GetLocation())>Settings().CosmeticRange)return false;
    auto* Piece=AcquireDebris(Spec.World.GetLocation());if(!Piece)return false;
    Piece->InitializePiece(Spec);return true;
}
int32 AVoyagerDestruction::MaxDebrisBodies(){return Settings().MaxDebris;}
float AVoyagerDestruction::DebrisLifetimeSeconds(){return Settings().Lifetime;}
float AVoyagerDestruction::RubbleDelaySeconds(){return Settings().RubbleDelay;}
int32 AVoyagerDestruction::RubbleMaxBoxes(){return Settings().RubbleBoxes;}
float AVoyagerDestruction::ScorchReachFraction(){return Settings().ScorchReach;}
float AVoyagerDestruction::StructuralReachFraction(){return Settings().BlastStructuralReach;}
float AVoyagerDestruction::ChargeCraterRadius(){return Settings().ChargeCraterRadius;}
FVoyagerBlastProfile FVoyagerBlastProfile::Charge(){FVoyagerBlastProfile P;P.CraterRadius=AVoyagerDestruction::ChargeCraterRadius();return P;}
const lc::BreakLimits& AVoyagerDestruction::BreakLimits(){return Settings().Break;}
void AVoyagerDestruction::EmitDebris(FVector Center,FVector Up,int32 S,int32 P,int32 Count,bool Glass)
{
    if(!HasAuthority()||Center.ContainsNaN()||Up.ContainsNaN()||S<1||P<0||P>=Voyager::PlanetCount)return;
    if(NearestPlayerDistance(GetWorld(),Center)>Settings().CosmeticRange)return;
    Count=FMath::Clamp(Count,0,Settings().MaxDebris);Up=Up.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
    Debris.RemoveAll([](const auto& Piece){return !IsValid(Piece);});
    FRandomStream Random{DamageRevision*193+Debris.Num()*7};
    for(int32 I=0;I<Count;++I)
    {
        auto* Piece=AcquireDebris(Center);if(!Piece)continue;
        const FVector Side=Random.VRand();const float Size=Glass?Random.FRandRange(.12f,.34f):Random.FRandRange(.22f,.72f);
        const FVector Scale=Glass?FVector(Size,Random.FRandRange(.004f,.008f),Size*.65f):FVector(Size,Size*.8f,Size*.45f);
        const FVector Momentum=(Side+Up*.7f).GetSafeNormal()*(Glass?Settings().Glass.Impulse:Settings().Concrete.Impulse)*Random.FRandRange(.65f,1.25f);
        FVoyagerDebrisSpec Spec;Spec.World=FTransform(Voyager::TangentRotation(Up).Quaternion(),Center+Side*130,Scale);
        Spec.Tint=Glass?FLinearColor(.15f,.43f,.5f):FLinearColor(.35f,.34f,.31f);Spec.Impulse=Momentum;Spec.System=S;Spec.Planet=P;
        Spec.Material=Glass?EVoyagerDebrisMaterial::Glass:EVoyagerDebrisMaterial::Concrete;
        Piece->InitializePiece(Spec);
    }
}
int32 AVoyagerDestruction::EmitCollapse(const FVoyagerBuildingInfo& Info,int32 S,int32 P,int32 C,int32 B,int32 FromFloor,int32 ToFloor)
{
    if(!HasAuthority()||FromFloor>=ToFloor||Info.Width<=240||Info.Depth<=240)return 0;
    FLinearColor Wall(.60f,.61f,.60f),Slab(.52f,.52f,.49f);AVoyagerSettlement::GetBuildingSurfaces(S,P,C,B,Wall,Slab);
    // Choose the finest panel grid, then the fewest storeys per section, that fits the budget.
    const int32 Budget=FMath::Min(Settings().CollapseBodies,Settings().MaxDebris),Levels=ToFloor-FromFloor;
    auto Bodies=[&](int32 Grid,int32 Span){return FMath::DivideAndRoundUp(Levels,Span)*(Grid*Grid+4*Grid);};
    int32 Grid=FMath::Clamp(FMath::CeilToInt(FMath::Max(Info.Width,Info.Depth)/700.0),1,3),Span=1;
    while(Grid>1&&Bodies(Grid,Span)>Budget)--Grid;
    while(Span<Levels&&Bodies(Grid,Span)>Budget)++Span;
    FRandomStream Random(int32(Voyager::Hash(uint32(DamageRevision)*2654435761u^uint32(B*7919+C*131+P*17))));
    const double HalfW=Info.Width*.5,HalfD=Info.Depth*.5,InnerW=Info.Width-120.0,InnerD=Info.Depth-120.0;
    int32 Emitted=0;
    auto Emit=[&](const FVector& Local,const FVector& SizeCm,const FLinearColor& Tint,uint8 Surface)
    {
        if(Emitted>=Budget)return;
        // A slight tilt and outward drift make storeys pancake and spill, not drop as a column.
        const FVector Axis=FVector(Random.FRandRange(-1.f,1.f),Random.FRandRange(-1.f,1.f),0).GetSafeNormal(UE_SMALL_NUMBER,FVector::ForwardVector);
        const FQuat Tilt(Axis,FMath::DegreesToRadians(Random.FRandRange(.3f,1.5f)));
        const FVector Outward=Info.Rotation.RotateVector(FVector(Local.X,Local.Y,0)).GetSafeNormal();
        const FTransform World(Info.Rotation*Tilt,Info.Floor+Info.Rotation.RotateVector(Local),SizeCm/100.0);
        EmitFragment(World,Tint,FVector::ZeroVector,Outward*Random.FRandRange(10.f,45.f),S,P,false,Surface);
        ++Emitted;
    };
    for(int32 Level=FromFloor;Level<ToFloor;Level+=Span)
    {
        const double Z0=Level*Info.FloorHeight,Z1=FMath::Min(Level+Span,ToFloor)*Info.FloorHeight,Height=(Z1-Z0)*.94,Middle=(Z0+Z1)*.5;
        // Wall panels stop short of the corners and slabs stay inside the walls, so no two
        // new bodies overlap when they start simulating.
        for(int32 Panel=0;Panel<Grid;++Panel)
        {
            const double AlongW=-HalfW+60.0+(Panel+.5)*InnerW/Grid,AlongD=-HalfD+60.0+(Panel+.5)*InnerD/Grid;
            for(int32 Side:{-1,1})
            {
                Emit(FVector(Side*HalfW,AlongD,Middle),FVector(36,InnerD/Grid*.96,Height),Wall,0);
                Emit(FVector(AlongW,Side*HalfD,Middle),FVector(InnerW/Grid*.96,36,Height),Wall,0);
            }
        }
        for(int32 GX=0;GX<Grid;++GX)for(int32 GY=0;GY<Grid;++GY)
            Emit(FVector(-HalfW+60.0+(GX+.5)*InnerW/Grid,-HalfD+60.0+(GY+.5)*InnerD/Grid,Z1-12.0),FVector(InnerW/Grid*.96,InnerD/Grid*.96,24),Slab,0);
    }
    return Emitted;
}
void AVoyagerDestruction::Explode(FVector Center,AController* DamageInstigator,const FVoyagerBlastProfile& Profile,const FVector& ImpactNormal)
{
    if(!HasAuthority()||Center.ContainsNaN()||!FMath::IsFinite(Profile.Radius)||Profile.Radius<1)return;
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const int32 P=Voyager::NearestPlanet(State->SystemSeed,Center);const float Radius=FMath::Min(Profile.Radius,20000.f);
    for(int32 Site=0;Site<AVoyagerSettlement::SitesPerPlanet;++Site)for(int32 Building=0;Building<AVoyagerSettlement::BuildingCount();++Building)
    {
        FVoyagerBuildingInfo Info;if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,P,Site,Building,Info))continue;
        const int32 Floors=SurvivingFloors(FindDamage(State->SystemSeed,P,Site,Building),Info.FloorCount);
        const FVector Local=Info.Rotation.UnrotateVector(Center-Info.Floor);
        const FVector Nearest(FMath::Clamp(Local.X,-Info.Width*.5,Info.Width*.5),FMath::Clamp(Local.Y,-Info.Depth*.5,Info.Depth*.5),FMath::Clamp(Local.Z,0.,Floors*Info.FloorHeight));
        if(FVector::DistSquared(Local,Nearest)>=FMath::Square(Radius))continue;
        BlastBuilding(State->SystemSeed,P,Site,Building,Profile.StructureDamage,Center,Radius,DamageInstigator,Profile.BreachRadius);
    }
    // D-048 A1 S7: the crater. Its centre sinks into the surface along the impact normal, so a
    // blast on the ground bites; a burst of charges queues and drains at eight cuts a frame.
    if(Profile.CraterRadius>0)if(auto* Excavation=UVoyagerExcavationSubsystem::Find(GetWorld()))
    {
        const FVector N=ImpactNormal.IsNearlyZero()?Voyager::SurfaceNormal(State->SystemSeed,P,Center):ImpactNormal.GetSafeNormal();
        FVoyagerExcavationCutRequest Cut;Cut.WorldCentre=Center-N*(.35*Profile.CraterRadius+10.0);Cut.RadiusCm=Profile.CraterRadius;Cut.Kind=0;
        Cut.Source=EVoyagerCutSource::Blast;Cut.Instigator=DamageInstigator;Excavation->QueueCut(Cut);
    }
    for(TActorIterator<AActor> It(GetWorld());It;++It)
    {
        if(!(Cast<AVoyagerCharacter>(*It)||Cast<AVoyagerCitizen>(*It)||Cast<AVoyagerAnimal>(*It)||Cast<AVoyagerPatrolShip>(*It)||Cast<AVoyagerShip>(*It)||Cast<AVoyagerPoliceUnit>(*It)))continue;
        const double Distance=FVector::Dist(Center,It->GetActorLocation());if(Distance<Radius)
            UGameplayStatics::ApplyDamage(*It,float(Profile.PawnDamage*(1-Distance/Radius)),DamageInstigator,this,nullptr);
    }
    // Trees, boulders, shrubs, street fixtures and landmarks in reach break; ground cover burns.
    if(auto* Breakage=AVoyagerBreakage::Find(GetWorld()))Breakage->ApplyBlast(Center,Radius,Profile.StructureDamage,DamageInstigator);
    // Rubble already lying or falling nearby is thrown by the blast, waking resting bodies.
    const float Shove=FMath::Clamp(Profile.StructureDamage*2.f,300.f,2400.f);
    for(AVoyagerDebris* Piece:Debris)
    {
        if(!IsValid(Piece)||!Piece->Body||FVector::DistSquared(Piece->GetActorLocation(),Center)>=FMath::Square(Radius))continue;
        if(!Piece->Body->IsSimulatingPhysics())Piece->Body->SetSimulatePhysics(true);
        Piece->Body->AddRadialImpulse(Center,Radius,Shove,ERadialImpulseFalloff::RIF_Linear,true);
    }
    BlastEffect(Center,Radius);
}
void AVoyagerDestruction::BlastEffect_Implementation(FVector Center,float Radius)
{
    if(GetNetMode()==NM_DedicatedServer||Center.ContainsNaN()||!FMath::IsFinite(Radius)||Radius<=0)return;
    Radius=FMath::Min(Radius,3000.f);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    const FVector Up=State?Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,Center),Center):FVector::UpVector;
    const FTransform Frame(Voyager::TangentRotation(Up),Center);
    DustClouds.RemoveAll([](const auto& Cloud){return !IsValid(Cloud);});
    if(DustClouds.Num()>=6){DustClouds[0]->Destroy();DustClouds.RemoveAt(0);}
    if(auto* Cloud=GetWorld()->SpawnActorDeferred<AVoyagerBlastCloud>(AVoyagerBlastCloud::StaticClass(),Frame))
    {Cloud->Radius=Radius;UGameplayStatics::FinishSpawningActor(Cloud,Frame);DustClouds.Add(Cloud);}
    if(auto* Sparks=GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),Frame))
    {Sparks->Color=FLinearColor(1.f,.26f,.025f);Sparks->Size=FMath::Clamp(Radius/250.f,1.f,10.f);UGameplayStatics::FinishSpawningActor(Sparks,Frame);}
    if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Explosion.S_Explosion")))UGameplayStatics::PlaySoundAtLocation(this,Sound,Center,FMath::Clamp(Radius/2200.f,.35f,1.f));
    else if(auto Fallback=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))UGameplayStatics::PlaySoundAtLocation(this,Fallback,Center,.65f,.35f);
}
void AVoyagerDestruction::ImpactEffect_Implementation(FVector Center,bool bGlass)
{
    // Weapon audio already plays; an opening adds only a puff of dust or a glint of glass.
    if(GetNetMode()==NM_DedicatedServer||Center.ContainsNaN())return;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    const FVector Up=State?Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,Center),Center):FVector::UpVector;
    const FTransform Frame(Voyager::TangentRotation(Up),Center);
    if(bGlass)
    {
        if(auto* Glint=GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),Frame))
        {Glint->Color=FLinearColor(.55f,.82f,.9f);Glint->Size=1.f;UGameplayStatics::FinishSpawningActor(Glint,Frame);}
        return;
    }
    DustClouds.RemoveAll([](const auto& Cloud){return !IsValid(Cloud);});
    if(DustClouds.Num()>=6){DustClouds[0]->Destroy();DustClouds.RemoveAt(0);}
    if(auto* Cloud=GetWorld()->SpawnActorDeferred<AVoyagerBlastCloud>(AVoyagerBlastCloud::StaticClass(),Frame))
    {Cloud->Radius=260.f;UGameplayStatics::FinishSpawningActor(Cloud,Frame);DustClouds.Add(Cloud);}
}
void AVoyagerDestruction::SaveTo(UVoyagerSave* Save) const
{if(!Save)return;Save->BuildingDamage=Archived;Save->BuildingDamage.RemoveAll([this](const auto& Entry){return Entry.System==ActiveSystem;});Save->BuildingDamage.Append(Current);}
void AVoyagerDestruction::RestoreFrom(const UVoyagerSave* Save)
{
    if(!HasAuthority())return;
    // Clearing Current before rebinding is essential: Tick must not append the
    // pre-load world's damage back into the newly restored archive.
    Current.Reset();Archived.Reset();ActiveSystem=INDEX_NONE;
    for(AVoyagerDebris* Piece:Debris)if(IsValid(Piece))Piece->Destroy();Debris.Reset();
    TSet<uint64> Seen;int32 Rejected=0,Folded=0;
    // Before local openings, aggregate integrity removed whole thirds of a building. Fold that
    // ceiling in once so an old ruin neither repairs nor falls further on load. Only records with
    // neither support loads nor openings can need it: the schema 5 impact rule already lowered the
    // ceiling of every record it loaded, and schema 6 blasts load supports unless nothing stands.
    // An unmarked file cannot say which schema wrote it, so the test is per record.
    const bool bMaybeLegacy=Save&&Save->Schema()<LocalOpeningSaveVersion;
    if(Save)for(const auto& Entry:Save->BuildingDamage)
    {
        if(Archived.Num()>=MaxSavedDamageRecords||!ValidDamage(Entry)){++Rejected;continue;}
        const uint64 Key=DamageKey(Entry);if(Seen.Contains(Key)){++Rejected;continue;}
        FVoyagerBuildingDamage Restored=Entry;
        if(bMaybeLegacy&&Entry.SupportDamage.IsEmpty()&&Entry.Breaches.IsEmpty())
        {
            FVoyagerBuildingInfo Info;lc::BuildingStructure State;
            if(!AVoyagerSettlement::GetBuildingInfo(Entry.System,Entry.Planet,Entry.Site,Entry.Building,Info)||!ReadStructure(Entry,State)){++Rejected;continue;}
            const int32 Ceiling=State.collapsedFromFloor;lc::FoldLegacyIntegrity(State,Info.FloorCount);
            if(State.collapsedFromFloor!=Ceiling)++Folded;
            WriteStructure(State,Restored);
        }
        Seen.Add(Key);Archived.Add(MoveTemp(Restored));
    }
    if(Rejected>0)UE_LOG(LogTemp,Warning,TEXT("VOYAGER DESTRUCTION RESTORE rejected=%d invalid, duplicate or over-budget records"),Rejected);
    if(Folded>0)UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION RESTORE folded_legacy_integrity=%d save_version=%d"),Folded,Save->Schema());
    Tick(0);
}
