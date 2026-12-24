#include "VoyagerExcavation.h"
#include "VoyagerMetroLayout.h"
#include "VoyagerRedoubt.h"
#include "VoyagerEosSites.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerWorld.h"
#include "livingcity/world/Excavation.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "Misc/Base64.h"
#include "Misc/Compression.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// D-048 A1 S3. The authority is the only machine that runs the pure cut, chain and merge rules;
// only the recorded integers are authoritative (§2.6). Replicas restore whole cells, check the
// digest, and never re-run the rules. Nearby primitives for a cut come from every cell of the
// planet whose cached bounds meet the cut box: at most 4,096 cells per system, microseconds.

namespace
{
    constexpr int32 MaxArchiveBytes=4*1024*1024;
    constexpr int32 PackedHeaderBytes=8;          // 'VXZ1' + raw size
    constexpr int32 RecordHeaderBytes=32;         // 'VEX1' + format + system + cells + primitives + signature + crc
    constexpr uint32 RecordFormat=1;

    const FVoyagerExcavationSettings& LoadSettings()
    {
        static const FVoyagerExcavationSettings Value=[]
        {
            FVoyagerExcavationSettings S;
            FString Text;TSharedPtr<FJsonObject> Json;
            if(!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/excavation.json")))||
                !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json.IsValid())
            {
                UE_LOG(LogTemp,Warning,TEXT("VOYAGER EXCAVATION using bounded defaults: excavation.json unavailable"));
                return S;
            }
            auto ReadD=[&](const TCHAR* Key,double& V,double Low,double High)
            {double N;if(Json->TryGetNumberField(FString(Key),N)&&FMath::IsFinite(N))V=FMath::Clamp(N,Low,High);};
            auto ReadI=[&](const TCHAR* Key,int32& V,int32 Low,int32 High)
            {double N;if(Json->TryGetNumberField(FString(Key),N)&&FMath::IsFinite(N))V=FMath::Clamp(int32(N),Low,High);};
            auto ReadF=[&](const TCHAR* Key,float& V,float Low,float High)
            {double N;if(Json->TryGetNumberField(FString(Key),N)&&FMath::IsFinite(N))V=float(FMath::Clamp(N,double(Low),double(High)));};
            ReadI(TEXT("max_depth_below_surface_cm"),S.MaxDepthBelowSurfaceCm,1000,290000);
            ReadD(TEXT("protected_site_padding_cm"),S.ProtectedSitePaddingCm,0,20000);
            ReadD(TEXT("protected_slab_depth_cm"),S.ProtectedSlabDepthCm,0,20000);
            ReadD(TEXT("protected_pole_radius_cm"),S.ProtectedPoleRadiusCm,0,50000);
            ReadD(TEXT("protected_pole_depth_cm"),S.ProtectedPoleDepthCm,0,20000);
            ReadD(TEXT("relevancy_cm"),S.RelevancyCm,10000,200000);
            ReadF(TEXT("save_debounce_seconds"),S.SaveDebounceSeconds,.5f,60.f);
            ReadF(TEXT("cell_flush_interval_seconds"),S.FlushIntervalSeconds,.02f,2.f);
            ReadI(TEXT("cut_queue_capacity"),S.QueueCapacity,64,8192);
            ReadI(TEXT("cuts_per_frame"),S.CutsPerFrame,1,64);
            ReadD(TEXT("cut_budget_ms"),S.CutBudgetMs,.1,8.);
            ReadI(TEXT("max_cells_per_system"),S.MaxCellsPerSystem,256,4096);
            ReadI(TEXT("soft_primitive_cap"),S.SoftPrimitiveCap,1024,65536);
            ReadI(TEXT("hard_primitive_cap"),S.HardPrimitiveCap,1024,65536);
            if(S.HardPrimitiveCap<S.SoftPrimitiveCap)S.HardPrimitiveCap=S.SoftPrimitiveCap;
            return S;
        }();
        return Value;
    }
    int32 PlanetRadiusCm(int32 System,int32 Planet){return int32(Voyager::PlanetRadius(System,Planet));}
    lc::ExcavationLimits Limits()
    {
        lc::ExcavationLimits L;L.maxDepthBelowSurfaceCm=LoadSettings().MaxDepthBelowSurfaceCm;
        if(!lc::ValidExcavationLimits(L))L=lc::ExcavationLimits();
        return L;
    }
    FBox BoundsOf(const lc::ExcavationCell& Cell)
    {
        FBox Box(ForceInit);
        for(lc::i32 Slot=0;Slot<Cell.count;++Slot)
        {
            std::array<lc::i32,3> Lo,Hi;lc::ExcavationBounds(lc::ExcavationSlot(Cell,Slot),Lo,Hi);
            Box+=FVector(Lo[0],Lo[1],Lo[2]);Box+=FVector(Hi[0],Hi[1],Hi[2]);
        }
        return Box;
    }
    /** The conservative bounding sphere of a capsule: its midpoint and half its length plus the radius. */
    void BoundingSphere(const lc::ExcavationPrimitive& P,FVector& Centre,double& Radius)
    {
        Centre=FVector(double(P.ax)+P.dx*.5,double(P.ay)+P.dy*.5,double(P.az)+P.dz*.5);
        Radius=FMath::Sqrt(double(P.dx)*P.dx+double(P.dy)*P.dy+double(P.dz)*P.dz)*.5+double(P.radiusCm);
    }
    void Put32(TArray<uint8>& Out,uint32 V){for(int32 I=0;I<4;++I)Out.Add(uint8(V>>(I*8)));}
    void Put64(TArray<uint8>& Out,uint64 V){for(int32 I=0;I<8;++I)Out.Add(uint8(V>>(I*8)));}
    uint32 Get32(const uint8* In){return uint32(In[0])|(uint32(In[1])<<8)|(uint32(In[2])<<16)|(uint32(In[3])<<24);}
    uint64 Get64(const uint8* In){return uint64(Get32(In))|(uint64(Get32(In+4))<<32);}
    uint64 Fnv(uint64 Hash,uint64 Value)
    {
        for(int32 I=0;I<8;++I){Hash^=(Value>>(I*8))&0xFFu;Hash*=1099511628211ull;}
        return Hash;
    }
    /** The bounds of every primitive After holds that Before does not: what a record change newly
     * carves (D-067). Rules only add or merge primitives, and a merge's cover holds both parts, so
     * no point outside these bounds changed. Invalid when nothing is new. */
    FBox NewPrimitiveBounds(const TArray<int32>* Before,const TArray<int32>& After)
    {
        constexpr int32 Stride=lc::ExcavationFieldsPerPrimitive;
        FBox Box(ForceInit);
        for(int32 Slot=0;Slot+Stride<=After.Num();Slot+=Stride)
        {
            bool bKnown=false;
            if(Before)for(int32 Old=0;Old+Stride<=Before->Num()&&!bKnown;Old+=Stride)
                bKnown=FMemory::Memcmp(Before->GetData()+Old,After.GetData()+Slot,sizeof(int32)*Stride)==0;
            if(bKnown)continue;
            std::array<lc::i32,3> Lo,Hi;lc::ExcavationBounds(lc::UnpackExcavationPrimitive(After.GetData()+Slot),Lo,Hi);
            Box+=FVector(Lo[0],Lo[1],Lo[2]);Box+=FVector(Hi[0],Hi[1],Hi[2]);
        }
        return Box;
    }
}

// ---------------------------------------------------------------- cell actor
AVoyagerExcavationCell::AVoyagerExcavationCell()
{
    bReplicates=true;SetReplicateMovement(false);bAlwaysRelevant=false;
    NetDormancy=DORM_DormantAll;SetNetUpdateFrequency(10.f);SetMinNetUpdateFrequency(1.f);
    PrimaryActorTick.bCanEverTick=false;
}
void AVoyagerExcavationCell::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerExcavationCell,System);DOREPLIFETIME(AVoyagerExcavationCell,CellKey);
    DOREPLIFETIME(AVoyagerExcavationCell,Digest);DOREPLIFETIME(AVoyagerExcavationCell,Fields);
    DOREPLIFETIME(AVoyagerExcavationCell,Revision);
}
void AVoyagerExcavationCell::BeginPlay()
{
    Super::BeginPlay();
    if(!HasAuthority())if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))Store->ApplyReplica(this);
}
void AVoyagerExcavationCell::EndPlay(const EEndPlayReason::Type Reason)
{
    if(!HasAuthority())if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))Store->ForgetReplica(this);
    Super::EndPlay(Reason);
}
void AVoyagerExcavationCell::OnRep_Revision()
{
    if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))Store->ApplyReplica(this);
}
bool AVoyagerExcavationCell::IsNetRelevantFor(const AActor* RealViewer,const AActor* ViewTarget,const FVector& SrcLocation) const
{
    if(!WorldBounds.IsValid)return Super::IsNetRelevantFor(RealViewer,ViewTarget,SrcLocation);
    const double Reach=UVoyagerExcavationSubsystem::Settings().RelevancyCm;
    return WorldBounds.ComputeSquaredDistanceToPoint(SrcLocation)<=Reach*Reach;
}

// ---------------------------------------------------------------- subsystem lifecycle
bool UVoyagerExcavationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType==EWorldType::Game||WorldType==EWorldType::PIE;
}
void UVoyagerExcavationSubsystem::Deinitialize()
{
    Registry.Reset();Archived.Reset();Actors.Reset();Parked.Reset();Queue.Reset();QueueHead=0;
    Super::Deinitialize();
}
TStatId UVoyagerExcavationSubsystem::GetStatId() const{RETURN_QUICK_DECLARE_CYCLE_STAT(UVoyagerExcavationSubsystem,STATGROUP_Tickables);}
UVoyagerExcavationSubsystem* UVoyagerExcavationSubsystem::Find(const UWorld* World)
{
    return World?World->GetSubsystem<UVoyagerExcavationSubsystem>():nullptr;
}
const FVoyagerExcavationSettings& UVoyagerExcavationSubsystem::Settings(){return LoadSettings();}
bool UVoyagerExcavationSubsystem::IsAuthority() const
{
    const UWorld* World=GetWorld();return World&&World->GetNetMode()!=NM_Client;
}
void UVoyagerExcavationSubsystem::Tick(float DeltaSeconds)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.StoreTick);
    UWorld* World=GetWorld();if(!World||!World->IsGameWorld())return;
    auto* State=World->GetGameState<AVoyagerState>();if(!State)return;
    const double Now=FPlatformTime::Seconds();
    if(!IsAuthority())
    {
        if(ActiveSystem!=State->SystemSeed)
        {
            ActiveSystem=State->SystemSeed;Registry.Reset();++GlobalRevision;RescanParked();
        }
        if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(World))Terrain->TickExcavationPresenter(DeltaSeconds);
        return;
    }
    if(ActiveSystem!=State->SystemSeed)SwitchSystem(State->SystemSeed);
    if(!State->bTransitioning&&QueueHead<Queue.Num())
    {
        const FVoyagerExcavationSettings& S=Settings();
        const double Started=FPlatformTime::Seconds();int32 Done=0;
        while(QueueHead<Queue.Num()&&Done<S.CutsPerFrame&&(FPlatformTime::Seconds()-Started)*1000.0<S.CutBudgetMs)
        {
            FVoyagerExcavationCutOutcome Outcome;ApplyCut(Queue[QueueHead++],Outcome);++Done;
        }
        if(QueueHead>=Queue.Num()){Queue.Reset();QueueHead=0;}
        else if(QueueHead>=256){Queue.RemoveAt(0,QueueHead,EAllowShrinking::No);QueueHead=0;}
    }
    FlushActors(Now,false);
    if(bSaveOwed&&(!bDebounce||Now-LastSave>=Settings().SaveDebounceSeconds))RequestSave(Now);
    if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(World))Terrain->TickExcavationPresenter(DeltaSeconds);
}

// ---------------------------------------------------------------- queries on every peer
int32 UVoyagerExcavationSubsystem::PrimitiveCount() const
{
    int32 Count=0;for(const auto& Entry:Registry)Count+=Entry.Value.PrimitiveCount();return Count;
}
uint64 UVoyagerExcavationSubsystem::SystemDigest(int32 System) const
{
    TArray<uint32> Keys;for(const auto& Entry:Registry)if(Entry.Value.System==System)Keys.Add(Entry.Value.Key);
    Keys.Sort();
    uint64 Hash=1469598103934665603ull;
    for(uint32 Key:Keys){const FVoyagerExcavationCellData& Cell=Registry[DedupKey(System,Key)];Hash=Fnv(Fnv(Hash,Key),Cell.Digest);}
    return Hash;
}
void UVoyagerExcavationSubsystem::GatherNearby(int32 System,int32 Planet,const FBox& Bounds,TArray<lc::ExcavationPrimitive>& Out) const
{
    for(const auto& Entry:Registry)
    {
        const FVoyagerExcavationCellData& Cell=Entry.Value;
        if(Cell.System!=System||lc::ExcavationKeyPlanet(Cell.Key)!=Planet||!Cell.Fields.IsValid()||!Cell.Bounds.Intersect(Bounds))continue;
        const TArray<int32>& Fields=*Cell.Fields;
        for(int32 Slot=0;Slot+5<=Fields.Num();Slot+=5)
        {
            const lc::ExcavationPrimitive P=lc::UnpackExcavationPrimitive(Fields.GetData()+Slot);
            std::array<lc::i32,3> Lo,Hi;lc::ExcavationBounds(P,Lo,Hi);
            if(FBox(FVector(Lo[0],Lo[1],Lo[2]),FVector(Hi[0],Hi[1],Hi[2])).Intersect(Bounds))Out.Add(P);
        }
    }
}
bool UVoyagerExcavationSubsystem::IsCarved(int32 System,int32 Planet,const FVector& P) const
{
    if(P.ContainsNaN()||P.GetAbsMax()>2.0e9)return false;
    const lc::i32 X=lc::i32(FMath::RoundToInt64(P.X)),Y=lc::i32(FMath::RoundToInt64(P.Y)),Z=lc::i32(FMath::RoundToInt64(P.Z));
    for(const auto& Entry:Registry)
    {
        const FVoyagerExcavationCellData& Cell=Entry.Value;
        if(Cell.System!=System||lc::ExcavationKeyPlanet(Cell.Key)!=Planet||!Cell.Fields.IsValid()||!Cell.Bounds.IsInsideOrOn(P))continue;
        const TArray<int32>& Fields=*Cell.Fields;
        for(int32 Slot=0;Slot+5<=Fields.Num();Slot+=5)
            if(lc::ExcavationInside(lc::UnpackExcavationPrimitive(Fields.GetData()+Slot),X,Y,Z))return true;
    }
    return false;
}

// ---------------------------------------------------------------- protection
double UVoyagerExcavationSubsystem::ProtectionDistanceCm(int32 System,int32 Planet,const FVector& P) const
{
    if(Voyager::IsCityPlanet(System,Planet))return 0;
    const double R=Voyager::PlanetRadius(System,Planet);const double Len=P.Size();if(!(Len>1.0))return 0;
    const FVoyagerExcavationSettings& S=Settings();
    const FVector Dir=P/Len;
    // The north-pole clearing: a cap of arc radius ProtectedPoleRadiusCm around +Z, from
    // R - ProtectedPoleDepthCm upward. Each term is a lower bound; their maximum is one too.
    const double Arc=FMath::Acos(FMath::Clamp(Dir.Z,-1.0,1.0))*R;
    const double Lateral=FMath::Max(0.0,(Arc-S.ProtectedPoleRadiusCm)*FMath::Min(1.0,Len/R)-1.0);
    const double Radial=FMath::Max(0.0,(R-S.ProtectedPoleDepthCm)-Len);
    double Best=FMath::Max(Lateral,Radial);
    if(Voyager::IsHostilePlanet(System,Planet))
    {
        const FVector WorldPoint=Voyager::PlanetCenter(System,Planet)+P;
        Best=FMath::Min(Best,AVoyagerRedoubt::ProtectionDistance(WorldPoint));
        Best=FMath::Min(Best,VoyagerEosSites::FoundationDistance(WorldPoint));
    }
    Best=FMath::Min(Best,AVoyagerSettlement::SiteProtectionDistanceCm(System,Planet,P,S.ProtectedSitePaddingCm,S.ProtectedSlabDepthCm));
    return FMath::Max(0.0,Best);
}

// ---------------------------------------------------------------- authority: cuts
bool UVoyagerExcavationSubsystem::QueueCut(const FVoyagerExcavationCutRequest& Request)
{
    if(!IsAuthority())return false;
    if(Queue.Num()-QueueHead>=Settings().QueueCapacity)
    {
        ++Dropped;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION QUEUE FULL dropped=%d"),Dropped);return false;
    }
    Queue.Add(Request);return true;
}
bool UVoyagerExcavationSubsystem::CutNow(const FVoyagerExcavationCutRequest& Request,FVoyagerExcavationCutOutcome& Outcome)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Cut);
    Outcome=FVoyagerExcavationCutOutcome();
    if(!IsAuthority())return false;
    return ApplyCut(Request,Outcome);
}
bool UVoyagerExcavationSubsystem::ConstructMetroSegment(int32 Segment)
{
    if(!IsAuthority()||ActiveSystem!=Voyager::HomeSystem)return false;
    FVoyagerExcavationCutRequest Cut;double Radius;
    if(!VoyagerMetroLayout::Cut(Segment,Cut.WorldCentre,Radius))return false;
    Cut.RadiusCm=Radius;Cut.Kind=1;FVoyagerExcavationCutOutcome Result;
    return ApplyCut(Cut,Result,true)||(Result.Outcome==2&&!Result.bRecordFull&&!Result.bUnreadable&&!Result.bProtected);
}
bool UVoyagerExcavationSubsystem::ApplyCut(const FVoyagerExcavationCutRequest& Request,FVoyagerExcavationCutOutcome& Outcome,bool bMetro)
{
    const double Started=FPlatformTime::Seconds();
    Outcome=FVoyagerExcavationCutOutcome();
    UWorld* World=GetWorld();auto* State=World?World->GetGameState<AVoyagerState>():nullptr;
    auto Finish=[&](bool bChanged){Outcome.Milliseconds=(FPlatformTime::Seconds()-Started)*1000.0;WorstCutMs=FMath::Max(WorstCutMs,Outcome.Milliseconds);Last=Outcome;return bChanged;};
    if(!State||State->bTransitioning||State->SystemSeed!=ActiveSystem||Request.WorldCentre.ContainsNaN()||!FMath::IsFinite(Request.RadiusCm))return Finish(false);
    const int32 System=ActiveSystem;
    if(Unreadable.Contains(System)){Outcome.bUnreadable=true;return Finish(false);}
    const int32 Planet=Voyager::NearestPlanet(System,Request.WorldCentre);Outcome.Planet=Planet;
    if(Voyager::IsCityPlanet(System,Planet)&&!bMetro){Outcome.bProtected=true;++Protected;return Finish(false);}
    const FVector Relative=Request.WorldCentre-Voyager::PlanetCenter(System,Planet);
    if(Relative.GetAbsMax()>2.0e9||Request.Kind>uint8(lc::ExcavationKind::Tunnel))return Finish(false);
    // The protected-volume shrink (§4.2), then the host's quantization (§2.6).
    double Radius=FMath::Min(Request.RadiusCm,double(lc::ExcavationMaxCutRadiusCm));
    const double Distance=bMetro?1.e12:ProtectionDistanceCm(System,Planet,Relative);
    if(Distance<Radius){Radius=FMath::Floor(Distance);Outcome.bProtected=true;}
    if(Radius<lc::ExcavationMinRadiusCm){if(Outcome.bProtected)++Protected;return Finish(false);}
    const int32 PlanetRadius=PlanetRadiusCm(System,Planet);
    lc::ExcavationCut Cut;
    Cut.x=lc::i32(FMath::RoundToInt64(Relative.X));Cut.y=lc::i32(FMath::RoundToInt64(Relative.Y));Cut.z=lc::i32(FMath::RoundToInt64(Relative.Z));
    Cut.radiusCm=int32(FMath::Floor(Radius));
    Cut.surfaceRadiusCm=int32(FMath::RoundToInt64(Voyager::PlanetRadius(System,Planet)+Voyager::TerrainHeight(System,Planet,Relative.GetSafeNormal())));
    Cut.kind=lc::ExcavationKind(Request.Kind);
    Outcome.RadiusCm=Cut.radiusCm;
    uint32 Key=0;if(!lc::ExcavationCellOf(Planet,Cut.x,Cut.y,Cut.z,Key))return Finish(false);
    Outcome.CellKey=Key;
    const uint64 Dedup=DedupKey(System,Key);
    lc::ExcavationCell Cell;Cell.key=Key;
    if(const FVoyagerExcavationCellData* Existing=Registry.Find(Dedup))
    {
        if(!Existing->Fields.IsValid()||!lc::RestoreExcavationCell(Cell,PlanetRadius,Key,std::span<const lc::i32>(Existing->Fields->GetData(),Existing->Fields->Num())))
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION RECORD CORRUPT system=%d key=%u"),System,Key);return Finish(false);
        }
    }
    else
    {
        int32 SystemCells=0;for(const auto& Entry:Registry)if(Entry.Value.System==System)++SystemCells;
        if(SystemCells>=Settings().MaxCellsPerSystem)
        {
            Outcome.bRecordFull=true;++Full;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION RECORD FULL system=%d cells=%d"),System,SystemCells);return Finish(false);
        }
    }
    const int32 CountBefore=Cell.count;
    TArray<lc::ExcavationPrimitive> Nearby;
    const double Reach=double(Cut.radiusCm)+2.0;
    GatherNearby(System,Planet,FBox(Relative-FVector(Reach),Relative+FVector(Reach)),Nearby);
    for(lc::i32 Slot=0;Slot<Cell.count;++Slot)Nearby.AddUnique(lc::ExcavationSlot(Cell,Slot));
    // Every candidate cover of this cell lies within about 730 m of the cut centre (cell
    // diagonal, 400 m of depth, half a capsule) and has a bounding radius of at most 140 m, so
    // a cut more than 900 m from every protected volume needs no per-candidate test.
    const bool bNearProtection=Distance<=90000.0;
    auto Protect=[&](const lc::ExcavationPrimitive& P)
    {
        if(!bNearProtection)return false;
        FVector Centre;double Radius2;BoundingSphere(P,Centre,Radius2);
        return ProtectionDistanceCm(System,Planet,Centre)<=Radius2;
    };
    const lc::ExcavationCutResult Result=lc::ApplyExcavationCut(Cell,std::span<const lc::ExcavationPrimitive>(Nearby.GetData(),Nearby.Num()),PlanetRadius,Limits(),Cut,Protect);
    Outcome.Outcome=uint8(Result.outcome);Outcome.RadiusCm=Result.radiusCm;Outcome.RemovedSolidCm3=Result.removedSolidCm3;
    if(Result.outcome==lc::ExcavationOutcome::Saturated)
    {
        Outcome.bRecordFull=true;++Full;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION RECORD FULL system=%d key=%u cell saturated"),System,Key);return Finish(false);
    }
    if(!Outcome.Changed())return Finish(false);
    if(Result.outcome==lc::ExcavationOutcome::Applied&&CountBefore==lc::ExcavationMaxPrimitives)++Merges;
    TArray<int32> Fields;Fields.SetNumUninitialized(Cell.count*lc::ExcavationFieldsPerPrimitive);
    lc::PackExcavationCell(Cell,std::span<lc::i32>(Fields.GetData(),Fields.Num()));
    const FBox CutBounds(Relative-FVector(double(Result.radiusCm)+2.0),Relative+FVector(double(Result.radiusCm)+2.0));
    const FBox Touched=SetCell(System,Key,MoveTemp(Fields),NextRevision++,true,&CutBounds);
    ++Applied;
    if(PrimitiveCount()>Settings().SoftPrimitiveCap)CompactOnce(System,Planet,Key);
    if(bMetro)return Finish(true); // Seed-derived infrastructure is reconstructed, never a player edit.
    UndermineCrystals(System,Planet,Touched);
    bSaveOwed=true;
    const double Now=FPlatformTime::Seconds();
    if(!bDebounce||Now-LastSave>=Settings().SaveDebounceSeconds)RequestSave(Now);
    return Finish(true);
}
void UVoyagerExcavationSubsystem::CompactOnce(int32 System,int32 Planet,uint32 PreferredKey)
{
    // One merge per cut past the soft cap: in the target cell when it has a pair, else in the
    // lowest-revision cell of the system that has one (lowest key on ties).
    uint32 Key=0;bool bFound=false;
    if(const FVoyagerExcavationCellData* Target=Registry.Find(DedupKey(System,PreferredKey)))if(Target->PrimitiveCount()>=2){Key=PreferredKey;bFound=true;}
    if(!bFound)
    {
        int32 BestRevision=MAX_int32;
        for(const auto& Entry:Registry)
        {
            const FVoyagerExcavationCellData& Cell=Entry.Value;
            if(Cell.System!=System||Cell.PrimitiveCount()<2)continue;
            if(Cell.Revision<BestRevision||(Cell.Revision==BestRevision&&Cell.Key<Key)){BestRevision=Cell.Revision;Key=Cell.Key;bFound=true;}
        }
    }
    if(!bFound)return;
    const FVoyagerExcavationCellData& Data=Registry[DedupKey(System,Key)];
    const int32 CellPlanet=lc::ExcavationKeyPlanet(Key);
    const int32 PlanetRadius=PlanetRadiusCm(System,CellPlanet);
    lc::ExcavationCell Cell;
    if(!lc::RestoreExcavationCell(Cell,PlanetRadius,Key,std::span<const lc::i32>(Data.Fields->GetData(),Data.Fields->Num())))return;
    const bool bNearProtection=ProtectionDistanceCm(System,CellPlanet,Data.Bounds.GetCenter())<=Data.Bounds.GetExtent().Size()+30000.0;
    auto Protect=[&](const lc::ExcavationPrimitive& P)
    {
        if(!bNearProtection)return false;
        FVector Centre;double Radius;BoundingSphere(P,Centre,Radius);
        return ProtectionDistanceCm(System,CellPlanet,Centre)<=Radius;
    };
    lc::ExcavationWrites Writes;
    if(!lc::MergeCheapestExcavationPair(Cell,PlanetRadius,Protect,Writes))return;
    ++Merges;
    TArray<int32> Fields;Fields.SetNumUninitialized(Cell.count*lc::ExcavationFieldsPerPrimitive);
    lc::PackExcavationCell(Cell,std::span<lc::i32>(Fields.GetData(),Fields.Num()));
    // A merge's cover can carve past both parts; crystals there settle like any others.
    UndermineCrystals(System,CellPlanet,SetCell(System,Key,MoveTemp(Fields),NextRevision++,true));
    (void)Planet;
}
FBox UVoyagerExcavationSubsystem::SetCell(int32 System,uint32 Key,TArray<int32>&& Fields,int32 Revision,bool bBroadcast,const FBox* Changed)
{
    const int32 Planet=lc::ExcavationKeyPlanet(Key);
    lc::ExcavationCell Cell;
    if(!lc::RestoreExcavationCell(Cell,PlanetRadiusCm(System,Planet),Key,std::span<const lc::i32>(Fields.GetData(),Fields.Num())))
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION SET CELL REJECTED system=%d key=%u fields=%d"),System,Key,Fields.Num());return FBox(ForceInit);
    }
    FVoyagerExcavationCellData& Data=Registry.FindOrAdd(DedupKey(System,Key));
    const TSharedPtr<const TArray<int32>> Before=Data.Fields;
    Data.System=System;Data.Key=Key;Data.Revision=Revision;Data.Digest=lc::ExcavationCellDigest(Cell);
    Data.Fields=MakeShared<const TArray<int32>>(MoveTemp(Fields));Data.Bounds=BoundsOf(Cell);Data.bStale=false;
    ++GlobalRevision;
    if(IsAuthority())PublishCell(Data);
    // Listeners hear what the edit newly carved, not the whole record cell: a dig updates the
    // ground around it, not two hundred metres of it (D-067).
    FBox Touched=NewPrimitiveBounds(Before.Get(),*Data.Fields);
    if(Changed&&Changed->IsValid)Touched+=*Changed;
    if(!Touched.IsValid)Touched=Data.Bounds;
    if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld()))Terrain->MarkExcavationDirty(Planet,Touched);
    if(bBroadcast)OnExcavationChanged.Broadcast(System,Planet,Touched);
    return Touched;
}
void UVoyagerExcavationSubsystem::UndermineCrystals(int32 System,int32 Planet,const FBox& Touched)
{
    UWorld* World=GetWorld();if(!World||!Touched.IsValid)return;
    // A surface crystal's footing is 1.2 m under its centre and a buried one is carved at its
    // centre: nothing further than that from what the edit newly carved can have changed.
    const FBox Reach=Touched.ExpandBy(AVoyagerResource::StandHeightCm+20.0);
    const FVector Centre=Voyager::PlanetCenter(System,Planet);
    for(TActorIterator<AVoyagerResource> It(World);It;++It)
    {
        if(It->bHarvested||!Reach.IsInsideOrOn(It->GetActorLocation()-Centre))continue;
        if(Voyager::NearestPlanet(System,It->GetActorLocation())!=Planet)continue;
        It->Undermine();
    }
}
void UVoyagerExcavationSubsystem::RequestSave(double Now)
{
    LastSave=Now;bSaveOwed=false;
    if(auto* GM=GetWorld()?GetWorld()->GetAuthGameMode<AVoyagerGameMode>():nullptr){++SaveRequests;GM->SaveExpedition(false);}
}

// ---------------------------------------------------------------- authority: actors
void UVoyagerExcavationSubsystem::PublishCell(const FVoyagerExcavationCellData& Cell)
{
    UWorld* World=GetWorld();if(!World||!Cell.Fields.IsValid())return;
    const int32 Planet=lc::ExcavationKeyPlanet(Cell.Key);
    const FVector Centre=Voyager::PlanetCenter(Cell.System,Planet);
    TObjectPtr<AVoyagerExcavationCell>& Slot=Actors.FindOrAdd(Cell.Key);
    if(!IsValid(Slot))
    {
        FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Slot=World->SpawnActor<AVoyagerExcavationCell>(Centre+Cell.Bounds.GetCenter(),FRotator::ZeroRotator,Params);
        if(!Slot)return;
    }
    Slot->System=Cell.System;Slot->CellKey=Cell.Key;Slot->Digest=Cell.Digest;Slot->Fields=*Cell.Fields;Slot->Revision=Cell.Revision;
    Slot->WorldBounds=Cell.Bounds.ShiftBy(Centre);
    Slot->SetActorLocation(Centre+Cell.Bounds.GetCenter());
    PendingFlush.Add(Cell.Key);
}
void UVoyagerExcavationSubsystem::FlushActors(double Now,bool bForce)
{
    if(PendingFlush.IsEmpty())return;
    if(!bForce&&Now-LastFlush<Settings().FlushIntervalSeconds)return;
    for(uint32 Key:PendingFlush)if(const TObjectPtr<AVoyagerExcavationCell>* Actor=Actors.Find(Key))if(IsValid(*Actor)){(*Actor)->FlushNetDormancy();(*Actor)->ForceNetUpdate();}
    PendingFlush.Reset();LastFlush=Now;
}
void UVoyagerExcavationSubsystem::DestroyActors()
{
    for(auto& Entry:Actors)if(IsValid(Entry.Value))Entry.Value->Destroy();
    Actors.Reset();PendingFlush.Reset();
}
void UVoyagerExcavationSubsystem::SwitchSystem(int32 NewSystem)
{
    if(ActiveSystem!=INDEX_NONE&&ActiveSystem!=NewSystem)
    {
        if(!Unreadable.Contains(ActiveSystem))
        {
            TArray<FVoyagerExcavationCellData> Cells;
            for(const auto& Entry:Registry)if(Entry.Value.System==ActiveSystem&&!Voyager::IsCityPlanet(ActiveSystem,lc::ExcavationKeyPlanet(Entry.Value.Key)))Cells.Add(Entry.Value);
            Cells.Sort([](const FVoyagerExcavationCellData& A,const FVoyagerExcavationCellData& B){return A.Key<B.Key;});
            if(Cells.Num()>0)Archived.Add(ActiveSystem,MakeShared<const FString>(EncodeSystem(ActiveSystem,TerrainSignature(ActiveSystem),Cells)));
            else Archived.Remove(ActiveSystem);
        }
        DestroyActors();Registry.Reset();Queue.Reset();QueueHead=0;++GlobalRevision;
    }
    ActiveSystem=NewSystem;
    if(const TSharedPtr<const FString>* Packed=Archived.Find(NewSystem))
    {
        if(!Unreadable.Contains(NewSystem)&&Packed->IsValid())
        {
            FDecoded Decoded;int32 RejectedCells=0;FString Why;
            const double Started=FPlatformTime::Seconds();
            if(Decode(**Packed,NewSystem,Decoded,RejectedCells,Why))
            {
                LastDecodeMs=(FPlatformTime::Seconds()-Started)*1000.0;RestoreRejected+=RejectedCells;
                InstallDecoded(NewSystem,Decoded);Archived.Remove(NewSystem);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION SYSTEM system=%d cells=%d primitives=%d rejected=%d decode_ms=%.3f"),NewSystem,CellCount(),PrimitiveCount(),RejectedCells,LastDecodeMs);
            }
            else
            {
                Unreadable.Add(NewSystem);
                UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION RECORD UNREADABLE system=%d why=%s; kept opaque, excavation disabled there this session"),NewSystem,*Why);
            }
        }
    }
}
void UVoyagerExcavationSubsystem::InstallDecoded(int32 System,FDecoded& Decoded)
{
    const FVoyagerExcavationSettings& S=Settings();
    int32 Installed=0,Primitives=0,Dropped2=0;
    for(FVoyagerExcavationCellData& Cell:Decoded.Cells)
    {
        if(Installed>=S.MaxCellsPerSystem||Primitives+Cell.PrimitiveCount()>S.HardPrimitiveCap){++RestoreRejected;continue;}
        // Restore re-checks protection: a violating primitive can come only from tampering or a
        // retuned site, and is dropped and logged.
        const int32 Planet=lc::ExcavationKeyPlanet(Cell.Key);
        TArray<int32> Fields=*Cell.Fields;
        // A cell whose bounds stay clear of every protected volume by more than its own extent
        // plus the largest cover cannot hold a violating primitive.
        const bool bNearProtection=ProtectionDistanceCm(System,Planet,Cell.Bounds.GetCenter())<=Cell.Bounds.GetExtent().Size()+30000.0;
        for(int32 Slot=0;bNearProtection&&Slot+5<=Fields.Num();)
        {
            const lc::ExcavationPrimitive P=lc::UnpackExcavationPrimitive(Fields.GetData()+Slot);
            FVector Centre;double Radius;BoundingSphere(P,Centre,Radius);
            if(ProtectionDistanceCm(System,Planet,Centre)<=Radius){Fields.RemoveAt(Slot,5,EAllowShrinking::No);++Dropped2;continue;}
            Slot+=5;
        }
        if(Fields.IsEmpty()){++RestoreRejected;continue;}
        Primitives+=Fields.Num()/5;++Installed;
        SetCell(System,Cell.Key,MoveTemp(Fields),Cell.Revision,false);
        NextRevision=FMath::Max(NextRevision,Cell.Revision+1);
    }
    ArchivedSignatures.Add(System,Decoded.TerrainSignature);
    if(Dropped2>0)UE_LOG(LogTemp,Warning,TEXT("VOYAGER EXCAVATION RESTORE dropped %d primitive(s) inside protected volumes system=%d"),Dropped2,System);
    if(Decoded.TerrainSignature!=TerrainSignature(System))
        UE_LOG(LogTemp,Warning,TEXT("VOYAGER EXCAVATION RESTORE terrain signature differs system=%d archive=%llx now=%llx; records are absolute and kept"),System,Decoded.TerrainSignature,TerrainSignature(System));
    if(Installed>0)OnExcavationChanged.Broadcast(System,INDEX_NONE,FBox(ForceInit));
}

// ---------------------------------------------------------------- persistence
uint64 UVoyagerExcavationSubsystem::TerrainSignature(int32 System)
{
    static const FVector Directions[]={
        FVector(1,0,0),FVector(-1,0,0),FVector(0,1,0),FVector(0,-1,0),FVector(0,0,1),FVector(0,0,-1),
        FVector(1,1,0),FVector(1,-1,0),FVector(-1,1,0),FVector(-1,-1,0),FVector(1,0,1),FVector(1,0,-1),FVector(-1,0,1),FVector(-1,0,-1),
        FVector(0,1,1),FVector(0,1,-1),FVector(0,-1,1),FVector(0,-1,-1),
        FVector(1,1,1),FVector(1,1,-1),FVector(1,-1,1),FVector(1,-1,-1),FVector(-1,1,1),FVector(-1,1,-1),FVector(-1,-1,1),FVector(-1,-1,-1)};
    uint64 Hash=1469598103934665603ull;
    Hash=Fnv(Hash,uint64(uint32(System)));
    for(int32 Planet=0;Planet<Voyager::PlanetCount;++Planet)
    {
        Hash=Fnv(Hash,uint64(int64(Voyager::PlanetRadius(System,Planet))));
        for(const FVector& D:Directions)Hash=Fnv(Hash,uint64(FMath::RoundToInt64(Voyager::TerrainHeight(System,Planet,D.GetSafeNormal()))));
    }
    return Hash;
}
FString UVoyagerExcavationSubsystem::EncodeSystem(int32 System,uint64 Signature,const TArray<FVoyagerExcavationCellData>& Cells)
{
    TArray<uint8> Raw;Raw.Reserve(RecordHeaderBytes+Cells.Num()*64);
    uint32 Primitives=0;for(const FVoyagerExcavationCellData& Cell:Cells)Primitives+=uint32(Cell.PrimitiveCount());
    Raw.Add('V');Raw.Add('E');Raw.Add('X');Raw.Add('1');Put32(Raw,RecordFormat);Put32(Raw,uint32(System));Put32(Raw,uint32(Cells.Num()));Put32(Raw,Primitives);Put64(Raw,Signature);Put32(Raw,0);
    for(const FVoyagerExcavationCellData& Cell:Cells)
    {
        Put32(Raw,Cell.Key);Put32(Raw,uint32(Cell.Revision));
        const int32 Count=Cell.PrimitiveCount();Raw.Add(uint8(Count&0xFF));Raw.Add(uint8((Count>>8)&0xFF));
        if(Cell.Fields.IsValid())for(int32 I=0;I<Count*5;++I)Put32(Raw,uint32((*Cell.Fields)[I]));
    }
    const uint32 Crc=FCrc::MemCrc32(Raw.GetData()+RecordHeaderBytes,Raw.Num()-RecordHeaderBytes);
    for(int32 I=0;I<4;++I)Raw[RecordHeaderBytes-4+I]=uint8(Crc>>(I*8));
    if(Raw.Num()>MaxArchiveBytes){UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION SAVE rejected oversized archive system=%d bytes=%d"),System,Raw.Num());return FString();}
    int32 Capacity=FCompression::CompressMemoryBound(NAME_Zlib,Raw.Num());
    TArray<uint8> Packed;Packed.SetNumUninitialized(Capacity+PackedHeaderBytes);
    Packed[0]='V';Packed[1]='X';Packed[2]='Z';Packed[3]='1';
    for(int32 I=0;I<4;++I)Packed[4+I]=uint8(uint32(Raw.Num())>>(I*8));
    if(!FCompression::CompressMemory(NAME_Zlib,Packed.GetData()+PackedHeaderBytes,Capacity,Raw.GetData(),Raw.Num(),COMPRESS_BiasSpeed))
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION SAVE compression failed system=%d"),System);return FString();
    }
    Packed.SetNum(Capacity+PackedHeaderBytes,EAllowShrinking::No);
    return FBase64::Encode(Packed);
}
bool UVoyagerExcavationSubsystem::Decode(const FString& PackedText,int32 ExpectedSystem,FDecoded& Out,int32& RejectedCells,FString& Why)
{
    Out=FDecoded();RejectedCells=0;
    TArray<uint8> Packed;
    if(PackedText.IsEmpty()||PackedText.Len()>MaxArchiveBytes*2||!FBase64::Decode(PackedText,Packed)){Why=TEXT("base64");return false;}
    if(Packed.Num()<=PackedHeaderBytes||Packed[0]!='V'||Packed[1]!='X'||Packed[2]!='Z'||Packed[3]!='1'){Why=TEXT("wrapper");return false;}
    const uint32 RawSize=Get32(Packed.GetData()+4);
    if(RawSize<uint32(RecordHeaderBytes)||RawSize>uint32(MaxArchiveBytes)){Why=TEXT("size");return false;}
    TArray<uint8> Raw;Raw.SetNumUninitialized(int32(RawSize));
    if(!FCompression::UncompressMemory(NAME_Zlib,Raw.GetData(),int64(RawSize),Packed.GetData()+PackedHeaderBytes,int64(Packed.Num()-PackedHeaderBytes))){Why=TEXT("zlib");return false;}
    if(Raw[0]!='V'||Raw[1]!='E'||Raw[2]!='X'||Raw[3]!='1'||Get32(Raw.GetData()+4)!=RecordFormat){Why=TEXT("format");return false;}
    if(int32(Get32(Raw.GetData()+8))!=ExpectedSystem){Why=TEXT("system");return false;}
    const uint32 CellCount=Get32(Raw.GetData()+12),PrimitiveCount=Get32(Raw.GetData()+16);
    if(CellCount>4096u||PrimitiveCount>65536u){Why=TEXT("counts");return false;}
    Out.TerrainSignature=Get64(Raw.GetData()+20);
    const uint32 Crc=Get32(Raw.GetData()+28);
    if(Crc!=FCrc::MemCrc32(Raw.GetData()+RecordHeaderBytes,Raw.Num()-RecordHeaderBytes)){Why=TEXT("crc");return false;}
    int32 Offset=RecordHeaderBytes;TSet<uint32> Seen;uint32 Primitives=0;
    for(uint32 C=0;C<CellCount;++C)
    {
        if(Offset+10>Raw.Num()){Why=TEXT("truncated");return false;}
        const uint32 Key=Get32(Raw.GetData()+Offset);const int32 Revision=int32(Get32(Raw.GetData()+Offset+4));
        const int32 Count=int32(Raw[Offset+8])|(int32(Raw[Offset+9])<<8);Offset+=10;
        if(Count>lc::ExcavationMaxPrimitives||Offset+Count*20>Raw.Num()){Why=TEXT("cell size");return false;}
        TArray<int32> Fields;Fields.SetNumUninitialized(Count*5);
        for(int32 I=0;I<Count*5;++I)Fields[I]=int32(Get32(Raw.GetData()+Offset+I*4));
        Offset+=Count*20;Primitives+=uint32(Count);
        const int32 Planet=lc::ExcavationKeyPlanet(Key);
        lc::ExcavationCell Cell;
        if(!lc::ValidExcavationKey(Key)||Planet>=Voyager::PlanetCount||Count==0||Seen.Contains(Key)||
            !lc::RestoreExcavationCell(Cell,PlanetRadiusCm(ExpectedSystem,Planet),Key,std::span<const lc::i32>(Fields.GetData(),Fields.Num()))){++RejectedCells;continue;}
        Seen.Add(Key);
        FVoyagerExcavationCellData Data;Data.System=ExpectedSystem;Data.Key=Key;Data.Revision=Revision;Data.Digest=lc::ExcavationCellDigest(Cell);
        Data.Fields=MakeShared<const TArray<int32>>(MoveTemp(Fields));Data.Bounds=BoundsOf(Cell);
        Out.Cells.Add(MoveTemp(Data));
    }
    if(Primitives!=PrimitiveCount){Why=TEXT("primitive count");return false;}
    Out.Cells.Sort([](const FVoyagerExcavationCellData& A,const FVoyagerExcavationCellData& B){return A.Key<B.Key;});
    return true;
}
void UVoyagerExcavationSubsystem::RestoreFrom(const UVoyagerSave* Save,int32 SystemSeed)
{
    if(!IsAuthority())return;
    DestroyActors();Registry.Reset();Archived.Reset();Unreadable.Reset();ArchivedSignatures.Reset();Queue.Reset();QueueHead=0;
    ActiveSystem=SystemSeed;++GlobalRevision;
    if(!Save)return;
    int32 Systems=0,Rejected2=0;
    for(const FVoyagerExcavationArchive& Archive:Save->ExcavationArchives)
    {
        if(Archive.System<1||Archive.Packed.IsEmpty()||Archived.Contains(Archive.System)||Unreadable.Contains(Archive.System))continue;
        Archived.Add(Archive.System,MakeShared<const FString>(Archive.Packed));++Systems;
        if(Archive.System!=SystemSeed)continue;
        FDecoded Decoded;int32 RejectedCells=0;FString Why;
        const double Started=FPlatformTime::Seconds();
        if(Decode(Archive.Packed,Archive.System,Decoded,RejectedCells,Why))
        {
            LastDecodeMs=(FPlatformTime::Seconds()-Started)*1000.0;RestoreRejected+=RejectedCells;Rejected2+=RejectedCells;
            InstallDecoded(Archive.System,Decoded);Archived.Remove(Archive.System);
        }
        else
        {
            Unreadable.Add(Archive.System);
            UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION RECORD UNREADABLE system=%d why=%s; kept opaque, excavation disabled there this session"),Archive.System,*Why);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION RESTORE schema=%d systems=%d active=%d cells=%d primitives=%d rejected=%d decode_ms=%.3f"),
        Save->Schema(),Systems,SystemSeed,CellCount(),PrimitiveCount(),Rejected2,LastDecodeMs);
}
void UVoyagerExcavationSubsystem::CaptureSaveInput(FVoyagerExcavationSaveInput& Out) const
{
    Out=FVoyagerExcavationSaveInput();
    Out.ActiveSystem=ActiveSystem;
    if(ActiveSystem!=INDEX_NONE&&!Unreadable.Contains(ActiveSystem))
    {
        if(const uint64* Cached=SignatureCache.Find(ActiveSystem))Out.ActiveTerrainSignature=*Cached;
        else{Out.ActiveTerrainSignature=TerrainSignature(ActiveSystem);SignatureCache.Add(ActiveSystem,Out.ActiveTerrainSignature);}
        for(const auto& Entry:Registry)if(Entry.Value.System==ActiveSystem&&!Voyager::IsCityPlanet(ActiveSystem,lc::ExcavationKeyPlanet(Entry.Value.Key)))Out.ActiveCells.Add(Entry.Value);
        Out.ActiveCells.Sort([](const FVoyagerExcavationCellData& A,const FVoyagerExcavationCellData& B){return A.Key<B.Key;});
    }
    for(const auto& Entry:Archived)if(Entry.Key!=ActiveSystem||Unreadable.Contains(Entry.Key))Out.Archives.Add(Entry.Key,Entry.Value);
}
TArray<FVoyagerExcavationArchive> UVoyagerExcavationSubsystem::Encode(const FVoyagerExcavationSaveInput& Input)
{
    TArray<FVoyagerExcavationArchive> Out;
    for(const auto& Entry:Input.Archives)if(Entry.Value.IsValid()&&!Entry.Value->IsEmpty())
    {
        FVoyagerExcavationArchive Archive;Archive.System=Entry.Key;Archive.Packed=*Entry.Value;Out.Add(MoveTemp(Archive));
    }
    if(Input.ActiveSystem!=INDEX_NONE&&Input.ActiveCells.Num()>0&&!Input.Archives.Contains(Input.ActiveSystem))
    {
        FVoyagerExcavationArchive Archive;Archive.System=Input.ActiveSystem;
        Archive.Packed=EncodeSystem(Input.ActiveSystem,Input.ActiveTerrainSignature,Input.ActiveCells);
        if(!Archive.Packed.IsEmpty())Out.Add(MoveTemp(Archive));
    }
    Out.Sort([](const FVoyagerExcavationArchive& A,const FVoyagerExcavationArchive& B){return A.System<B.System;});
    return Out;
}

// ---------------------------------------------------------------- clients
void UVoyagerExcavationSubsystem::ApplyReplica(AVoyagerExcavationCell* Cell)
{
    if(!Cell||IsAuthority()||Cell->Fields.IsEmpty())return;
    auto* State=GetWorld()?GetWorld()->GetGameState<AVoyagerState>():nullptr;
    if(!State||State->SystemSeed!=Cell->System){Parked.AddUnique(Cell);return;}
    const int32 Planet=lc::ExcavationKeyPlanet(Cell->CellKey);
    lc::ExcavationCell Work;
    if(!lc::ValidExcavationKey(Cell->CellKey)||Planet>=Voyager::PlanetCount||
        !lc::RestoreExcavationCell(Work,PlanetRadiusCm(Cell->System,Planet),Cell->CellKey,std::span<const lc::i32>(Cell->Fields.GetData(),Cell->Fields.Num()))||
        lc::ExcavationCellDigest(Work)!=Cell->Digest)
    {
        ++Rejected;UE_LOG(LogTemp,Warning,TEXT("VOYAGER EXCAVATION REMOTE CELL REJECTED system=%d key=%u fields=%d"),Cell->System,Cell->CellKey,Cell->Fields.Num());return;
    }
    FVoyagerExcavationCellData& Data=Registry.FindOrAdd(DedupKey(Cell->System,Cell->CellKey));
    if(Data.Fields.IsValid()&&Data.Revision==Cell->Revision&&Data.Digest==Cell->Digest){Data.bStale=false;return;}
    const TSharedPtr<const TArray<int32>> Before=Data.Fields;
    Data.System=Cell->System;Data.Key=Cell->CellKey;Data.Revision=Cell->Revision;Data.Digest=Cell->Digest;
    Data.Fields=MakeShared<const TArray<int32>>(Cell->Fields);Data.Bounds=BoundsOf(Work);Data.bStale=false;
    ActiveSystem=State->SystemSeed;++GlobalRevision;
    // A replica tells listeners what it newly carves, as the authority does (D-067).
    FBox Touched=NewPrimitiveBounds(Before.Get(),*Data.Fields);
    if(!Touched.IsValid)Touched=Data.Bounds;
    if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld()))Terrain->MarkExcavationDirty(Planet,Touched);
    OnExcavationChanged.Broadcast(Cell->System,Planet,Touched);
}
void UVoyagerExcavationSubsystem::ForgetReplica(AVoyagerExcavationCell* Cell)
{
    if(!Cell)return;
    Parked.Remove(Cell);
    if(FVoyagerExcavationCellData* Data=Registry.Find(DedupKey(Cell->System,Cell->CellKey)))Data->bStale=true;
}
void UVoyagerExcavationSubsystem::RescanParked()
{
    TArray<TObjectPtr<AVoyagerExcavationCell>> Cells=MoveTemp(Parked);Parked.Reset();
    for(const TObjectPtr<AVoyagerExcavationCell>& Cell:Cells)if(IsValid(Cell))ApplyReplica(Cell);
}
