#include "VoyagerBreakage.h"
#include "VoyagerDestruction.h"
#include "VoyagerGameMode.h"
#include "VoyagerLaw.h"
#include "VoyagerVegetation.h"
#include "VoyagerSettlement.h"
#include "VoyagerWorld.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "livingcity/world/Breakage.h"

namespace
{
    constexpr int32 MaxPartialEntries=4096;
    constexpr int32 MaxSavedRecords=8192;
    constexpr int32 KindSlots=lc::BreakKindCount+1; // one extra for scorches
    uint64 PartialKey(int32 System,int32 Planet,uint8 Kind,uint64 Key)
    {
        // Instance keys already carry their cell and index; mixing in the scope keeps two
        // planets' trees apart in one map.
        return Key^(uint64(uint32(System))<<40)^(uint64(uint32(Planet))<<37)^(uint64(Kind)<<34)^0x9E3779B97F4A7C15ull;
    }
}

bool FVoyagerBreakagePayload::NetSerialize(FArchive& Ar,UPackageMap* Map,bool& bOutSuccess)
{
    uint32 KeyCount=uint32(Keys.Num()),FieldCount=uint32(Fields.Num());
    Ar.SerializeIntPacked(KeyCount);Ar.SerializeIntPacked(FieldCount);
    if(Ar.IsLoading())
    {
        if(Ar.IsError()||KeyCount>uint32(lc::BreakageSliceCapacity)||FieldCount>uint32(lc::BreakageScorchCapacity*lc::BreakageScorchFields))
        {Ar.SetError();bOutSuccess=false;return false;}
        Keys.SetNumUninitialized(int32(KeyCount));Fields.SetNumUninitialized(int32(FieldCount));
    }
    if(KeyCount>0)Ar.Serialize(Keys.GetData(),int64(KeyCount)*sizeof(uint64));
    if(FieldCount>0)Ar.Serialize(Fields.GetData(),int64(FieldCount)*sizeof(int32));
    bOutSuccess=!Ar.IsError();
    return bOutSuccess;
}

AVoyagerBreakageShard::AVoyagerBreakageShard()
{
    bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);SetNetUpdateFrequency(2);
    PrimaryActorTick.bCanEverTick=false;
}
void AVoyagerBreakageShard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AVoyagerBreakageShard,System,COND_InitialOnly);DOREPLIFETIME_CONDITION(AVoyagerBreakageShard,Planet,COND_InitialOnly);
    DOREPLIFETIME_CONDITION(AVoyagerBreakageShard,Kind,COND_InitialOnly);DOREPLIFETIME_CONDITION(AVoyagerBreakageShard,Slice,COND_InitialOnly);
    DOREPLIFETIME(AVoyagerBreakageShard,Payload);
}
void AVoyagerBreakageShard::BeginPlay()
{
    Super::BeginPlay();
    if(HasAuthority())return;
    if(auto* Breakage=AVoyagerBreakage::Find(GetWorld()))Breakage->NotifyShard(this);
}
void AVoyagerBreakageShard::OnRep_Payload()
{
    if(auto* Breakage=AVoyagerBreakage::Find(GetWorld()))Breakage->NotifyShard(this);
}

AVoyagerBreakage::AVoyagerBreakage(){bReplicates=true;bAlwaysRelevant=true;SetNetUpdateFrequency(2);PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.2f;}
AVoyagerBreakage* AVoyagerBreakage::Find(const UWorld* World){if(World)for(TActorIterator<AVoyagerBreakage> It(World);It;++It)return *It;return nullptr;}
void AVoyagerBreakage::BeginPlay()
{
    Super::BeginPlay();
    // Slices that arrived before this actor register now.
    if(!HasAuthority())for(TActorIterator<AVoyagerBreakageShard> It(GetWorld());It;++It)NotifyShard(*It);
}
void AVoyagerBreakage::GatherSources(const UWorld* World,TArray<IVoyagerBreakableSource*>& Out)
{
    if(!World)return;
    for(TActorIterator<AVoyagerVegetation> It(World);It;++It)Out.Add(*It);
    for(TActorIterator<AVoyagerSettlement> It(World);It;++It)Out.Add(*It);
    for(TActorIterator<AVoyagerWorld> It(World);It;++It)Out.Add(*It);
}
uint64 AVoyagerBreakage::RecordKey(int32 System,int32 Planet,uint8 Kind,uint8 Slice)
{
    return (uint64(uint32(System))<<32)|(uint64(uint32(Planet))<<16)|(uint64(Kind)<<8)|uint64(Slice);
}
uint32 AVoyagerBreakage::PlanetKey(int32 System,int32 Planet){return (uint32(System)<<3)|uint32(Planet&7);}
int32 AVoyagerBreakage::ShardIndex(int32 Planet,uint8 Kind,uint8 Slice) const
{
    const int32 KindSlot=Kind==AVoyagerBreakageShard::ScorchKind?lc::BreakKindCount:int32(Kind);
    if(Planet<0||Planet>=Voyager::PlanetCount||KindSlot<0||KindSlot>=KindSlots||Slice>=lc::BreakageSlices)return INDEX_NONE;
    return (Planet*KindSlots+KindSlot)*lc::BreakageSlices+int32(Slice);
}
const TArray<uint64>* AVoyagerBreakage::KeysOf(int32 System,int32 Planet,uint8 Kind,uint8 Slice) const
{
    const uint64 Key=RecordKey(System,Planet,Kind,Slice);
    if(const FRecord* Record=(HasAuthority()?Records:ClientRecords).Find(Key))return &Record->Keys;
    return nullptr;
}
const TArray<int32>* AVoyagerBreakage::ScorchFieldsOf(int32 System,int32 Planet) const
{
    if(const FScorchRecord* Record=(HasAuthority()?Scorches:ClientScorches).Find(PlanetKey(System,Planet)))return &Record->Fields;
    return nullptr;
}
bool AVoyagerBreakage::IsBroken(int32 System,int32 Planet,uint8 Kind,uint64 Key) const
{
    const TArray<uint64>* Keys=KeysOf(System,Planet,Kind,uint8(lc::BreakageSliceOf(Key)));
    return Keys&&lc::BrokenContains(std::span<const lc::u64>(Keys->GetData(),Keys->Num()),Key);
}
bool AVoyagerBreakage::IsScorched(int32 System,int32 Planet,const FVector& Relative) const
{
    const TArray<int32>* Fields=ScorchFieldsOf(System,Planet);
    if(!Fields||Fields->IsEmpty()||Relative.ContainsNaN())return false;
    auto Cm=[](double V){return int32(FMath::RoundToInt(FMath::Clamp(V,-double(lc::BreakageMaxScorchCoordCm),double(lc::BreakageMaxScorchCoordCm))));};
    const int32 X=Cm(Relative.X),Y=Cm(Relative.Y),Z=Cm(Relative.Z);
    for(int32 Index=0;Index+lc::BreakageScorchFields<=Fields->Num();Index+=lc::BreakageScorchFields)
    {
        const lc::Scorch S=lc::UnpackScorch(&(*Fields)[Index]);
        if(lc::ScorchDistanceSq(S,X,Y,Z)<=lc::i64(S.radiusCm)*S.radiusCm)return true;
    }
    return false;
}
void AVoyagerBreakage::GetScorches(int32 System,int32 Planet,TArray<lc::Scorch>& Out) const
{
    Out.Reset();
    if(const TArray<int32>* Fields=ScorchFieldsOf(System,Planet))
        for(int32 Index=0;Index+lc::BreakageScorchFields<=Fields->Num();Index+=lc::BreakageScorchFields)Out.Add(lc::UnpackScorch(&(*Fields)[Index]));
}
int32 AVoyagerBreakage::BrokenCount(int32 System,int32 Planet,uint8 Kind) const
{
    int32 Count=0;
    for(uint8 Slice=0;Slice<lc::BreakageSlices;++Slice)if(const TArray<uint64>* Keys=KeysOf(System,Planet,Kind,Slice))Count+=Keys->Num();
    return Count;
}
int32 AVoyagerBreakage::ScorchCount(int32 System,int32 Planet) const
{
    const TArray<int32>* Fields=ScorchFieldsOf(System,Planet);return Fields?Fields->Num()/lc::BreakageScorchFields:0;
}

void AVoyagerBreakage::Tick(float D)
{
    Super::Tick(D);if(!HasAuthority())return;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(ActiveSystem!=State->SystemSeed)
    {
        // Records of every system stay in memory; only the active system is published.
        ActiveSystem=State->SystemSeed;Partial.Reset();
        for(AVoyagerBreakageShard* Shard:Shards)if(IsValid(Shard))Shard->Destroy();
        Shards.Reset();PublishAll();++AuthorityRevision;
    }
}
void AVoyagerBreakage::PublishShard(int32 System,int32 Planet,uint8 Kind,uint8 Slice)
{
    if(!HasAuthority()||System!=ActiveSystem)return;
    const int32 Index=ShardIndex(Planet,Kind,Slice);if(Index<0)return;
    if(Shards.Num()<Voyager::PlanetCount*KindSlots*lc::BreakageSlices)Shards.SetNum(Voyager::PlanetCount*KindSlots*lc::BreakageSlices);
    FVoyagerBreakagePayload Payload;
    if(Kind==AVoyagerBreakageShard::ScorchKind){if(const FScorchRecord* Record=Scorches.Find(PlanetKey(System,Planet)))Payload.Fields=Record->Fields;}
    else if(const FRecord* Record=Records.Find(RecordKey(System,Planet,Kind,Slice)))Payload.Keys=Record->Keys;
    AVoyagerBreakageShard* Shard=Shards[Index];
    if(!IsValid(Shard))
    {
        if(Payload.Keys.IsEmpty()&&Payload.Fields.IsEmpty())return;
        FActorSpawnParameters Parameters;Parameters.Owner=this;Parameters.bDeferConstruction=true;
        Shard=GetWorld()->SpawnActor<AVoyagerBreakageShard>(AVoyagerBreakageShard::StaticClass(),FTransform::Identity,Parameters);
        if(!Shard)return;
        Shard->System=System;Shard->Planet=Planet;Shard->Kind=Kind;Shard->Slice=Slice;Shard->FinishSpawning(FTransform::Identity);Shards[Index]=Shard;
    }
    Shard->Payload=MoveTemp(Payload);Shard->ForceNetUpdate();
}
void AVoyagerBreakage::PublishAll()
{
    if(!HasAuthority())return;
    for(const auto& Pair:Records)
    {
        const int32 System=int32(uint32(Pair.Key>>32));if(System!=ActiveSystem)continue;
        PublishShard(System,int32((Pair.Key>>16)&0xffff),uint8((Pair.Key>>8)&0xff),uint8(Pair.Key&0xff));
    }
    for(const auto& Pair:Scorches)
    {
        const int32 System=int32(Pair.Key>>3);if(System!=ActiveSystem)continue;
        PublishShard(System,int32(Pair.Key&7),AVoyagerBreakageShard::ScorchKind,0);
    }
}
void AVoyagerBreakage::NotifyShard(AVoyagerBreakageShard* Shard)
{
    if(!Shard||HasAuthority())return;
    ++ClientRevision;
    if(Shard->Kind==AVoyagerBreakageShard::ScorchKind)
    {
        const uint32 Key=PlanetKey(Shard->System,Shard->Planet);
        FScorchRecord* Existing=ClientScorches.Find(Key);
        const bool bFresh=Existing!=nullptr;
        const int32 Had=Existing?Existing->Fields.Num()/lc::BreakageScorchFields:0;
        TArray<int32> Previous;if(Existing)Previous=Existing->Fields;
        ClientScorches.FindOrAdd(Key).Fields=Shard->Payload.Fields;
        const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        if(!State||State->SystemSeed!=Shard->System)return;
        // Every scorch the previous copy did not hold is new here. A merge reorders the record, so
        // compare by value rather than by slot.
        for(int32 Index=0;Index+lc::BreakageScorchFields<=Shard->Payload.Fields.Num();Index+=lc::BreakageScorchFields)
        {
            const lc::Scorch S=lc::UnpackScorch(&Shard->Payload.Fields[Index]);
            bool bKnown=false;
            for(int32 Old=0;Old+lc::BreakageScorchFields<=Previous.Num()&&!bKnown;Old+=lc::BreakageScorchFields)bKnown=lc::UnpackScorch(&Previous[Old])==S;
            if(bKnown)continue;
            PresentScorch(Shard->Planet,Voyager::PlanetCenter(Shard->System,Shard->Planet)+FVector(S.x,S.y,S.z),S.radiusCm,bFresh&&Had>0);
        }
        return;
    }
    const uint64 Key=RecordKey(Shard->System,Shard->Planet,Shard->Kind,Shard->Slice);
    FRecord* Existing=ClientRecords.Find(Key);
    const bool bFresh=Existing!=nullptr;
    TArray<uint64> Previous;if(Existing)Previous=Existing->Keys;
    if(!lc::ValidBrokenKeys(std::span<const lc::u64>(Shard->Payload.Keys.GetData(),Shard->Payload.Keys.Num())))
    {UE_LOG(LogTemp,Warning,TEXT("VOYAGER BREAKAGE REMOTE SLICE REJECTED system=%d planet=%d kind=%d slice=%d"),Shard->System,Shard->Planet,int32(Shard->Kind),int32(Shard->Slice));return;}
    ClientRecords.FindOrAdd(Key).Keys=Shard->Payload.Keys;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->SystemSeed!=Shard->System)return;
    // Both sorted: one pass finds the keys this machine had not seen.
    int32 Old=0;
    for(const uint64 New:Shard->Payload.Keys)
    {
        while(Old<Previous.Num()&&Previous[Old]<New)++Old;
        if(Old<Previous.Num()&&Previous[Old]==New)continue;
        Present(Shard->Planet,Shard->Kind,New,bFresh);
    }
}
void AVoyagerBreakage::Present(int32 Planet,uint8 Kind,uint64 Key,bool bFresh)
{
    if(bBatching){for(IVoyagerBreakableSource* Source:BatchSources)Source->PresentBroken(Planet,Kind,Key,bFresh);return;}
    TArray<IVoyagerBreakableSource*> Sources;GatherSources(GetWorld(),Sources);
    for(IVoyagerBreakableSource* Source:Sources)Source->PresentBroken(Planet,Kind,Key,bFresh);
}
void AVoyagerBreakage::PresentScorch(int32 Planet,const FVector& Centre,double Radius,bool bFresh)
{
    if(bBatching){for(IVoyagerBreakableSource* Source:BatchSources)Source->PresentScorch(Planet,Centre,Radius,bFresh);return;}
    TArray<IVoyagerBreakableSource*> Sources;GatherSources(GetWorld(),Sources);
    for(IVoyagerBreakableSource* Source:Sources)Source->PresentScorch(Planet,Centre,Radius,bFresh);
}

bool AVoyagerBreakage::ApplyDamage(const FVoyagerBreakTarget& Target,float Damage,AController* DamageInstigator,const FVector& From)
{
    if(!HasAuthority()||ActiveSystem<1||!FMath::IsFinite(Damage)||Damage<=0||Target.Kind>=uint8(lc::BreakKindCount)||
        Target.Planet<0||Target.Planet>=Voyager::PlanetCount||Target.Position.ContainsNaN())return false;
    if(IsBroken(ActiveSystem,Target.Planet,Target.Kind,Target.Key))return false;
    const int32 Threshold=lc::BreakThreshold(AVoyagerDestruction::BreakLimits(),lc::BreakKind(Target.Kind),Target.ThresholdSizeCm);
    const uint64 Key=PartialKey(ActiveSystem,Target.Planet,Target.Kind,Target.Key);
    float& Taken=Partial.FindOrAdd(Key);
    Taken+=FMath::Min(Damage,float(lc::BreakageMaxDamage));
    if(Taken<float(Threshold))
    {
        if(Partial.Num()>MaxPartialEntries)Partial.Reset();
        return false;
    }
    Partial.Remove(Key);
    return Break(Target,DamageInstigator,From);
}
bool AVoyagerBreakage::Break(const FVoyagerBreakTarget& Target,AController* DamageInstigator,const FVector& From)
{
    const uint8 Slice=uint8(lc::BreakageSliceOf(Target.Key));
    FRecord& Record=Records.FindOrAdd(RecordKey(ActiveSystem,Target.Planet,Target.Kind,Slice));
    int32 Count=Record.Keys.Num();
    Record.Keys.SetNumUninitialized(FMath::Min(Count+1,lc::BreakageSliceCapacity));
    const lc::BrokenInsert Result=lc::InsertBrokenKey(std::span<lc::u64>(Record.Keys.GetData(),Record.Keys.Num()),Count,Target.Key);
    Record.Keys.SetNum(Count);
    if(Result==lc::BrokenInsert::Full)
    {
        ++Refused;
        UE_LOG(LogTemp,Warning,TEXT("VOYAGER BREAKAGE RECORD FULL system=%d planet=%d kind=%d slice=%d"),ActiveSystem,Target.Planet,int32(Target.Kind),int32(Slice));
        return false;
    }
    if(Result==lc::BrokenInsert::Present)return false;
    ++AuthorityRevision;PublishShard(ActiveSystem,Target.Planet,Target.Kind,Slice);
    // Present first, so the instance's collision is gone before its body starts where it stood.
    Present(Target.Planet,Target.Kind,Target.Key,true);
    Emit(Target,From);
    ++LastBroken;
    if(DamageInstigator&&(Target.Kind==uint8(lc::BreakKind::Fixture)||Target.Kind==uint8(lc::BreakKind::Landmark)))
        if(auto* Law=AVoyagerLaw::Find(GetWorld()))Law->ReportCrime(DamageInstigator,Target.Position,15,TEXT("property destruction"));
    if(bBatching)bSaveOwed=true;
    else if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
    return true;
}
void AVoyagerBreakage::Emit(const FVoyagerBreakTarget& Target,const FVector& From)
{
    auto* Destruction=bBatching&&BatchDestruction.IsValid()?BatchDestruction.Get():AVoyagerDestruction::Find(GetWorld());if(!Destruction)return;
    // Rubble frozen on the piece that just broke falls with it (D-066).
    Destruction->WakeDebris(FTransform(Target.Rotation,Target.Position),Target.SizeCm.GetAbs()*.5+FVector(150.));
    FVector Away=Target.Position-From;Away-=Target.Up*FVector::DotProduct(Away,Target.Up);
    Away=Away.GetSafeNormal(UE_SMALL_NUMBER,Target.Rotation.GetAxisX());
    FRandomStream Random(int32(Voyager::Hash(uint32(Target.Key)^uint32(Target.Key>>32)^uint32(AuthorityRevision)*2654435761u)));
    if(Target.Pieces<=1)
    {
        // One body of the whole piece. A toppling piece gets a slow turn about its base away from
        // the blast; anything else is thrown.
        FVoyagerDebrisSpec Spec;Spec.World=FTransform(Target.Rotation,Target.Position,Target.SizeCm/100.0);
        Spec.Tint=Target.Tint;Spec.System=ActiveSystem;Spec.Planet=Target.Planet;Spec.Material=EVoyagerDebrisMaterial(Target.Material);
        Spec.Visual=EVoyagerDebrisVisual(Target.VisualMesh);Spec.VisualScale=Target.VisualScale;Spec.VisualOffsetCm=Target.VisualOffsetCm;Spec.bGlow=Target.bGlow;
        if(Target.bTopple)
        {
            // Angular velocity in the body frame: about the horizontal axis perpendicular to the
            // fall direction, so the top leans away and gravity finishes the fall.
            const FVector Axis=Target.Rotation.UnrotateVector(FVector::CrossProduct(Target.Up,Away)).GetSafeNormal(UE_SMALL_NUMBER,FVector::RightVector);
            Spec.AngularDegrees=Axis*Random.FRandRange(28.f,44.f);
            Spec.Velocity=Away*Random.FRandRange(15.f,45.f);
        }
        else
        {
            Spec.Impulse=(Away+Target.Up*.6).GetSafeNormal()*Random.FRandRange(.7f,1.3f)*(Target.Material==uint8(EVoyagerDebrisMaterial::Metal)?6000.f:9000.f);
            Spec.AngularDegrees=FVector(Random.FRandRange(-90.f,90.f),Random.FRandRange(-90.f,90.f),Random.FRandRange(-40.f,40.f));
        }
        if(Destruction->EmitBody(Spec))++LastBodies;
        return;
    }
    // Shatter: chunks of the piece's material, each a fraction of its box, thrown from its centre.
    const int32 Pieces=FMath::Clamp(Target.Pieces,2,12);
    const double Fraction=1.0/FMath::Pow(double(Pieces),1.0/3.0);
    for(int32 Index=0;Index<Pieces;++Index)
    {
        const FVector Side=Random.VRand();
        FVoyagerDebrisSpec Spec;
        const FVector Size=Target.SizeCm*Fraction*FVector(Random.FRandRange(.55f,1.05f),Random.FRandRange(.55f,1.05f),Random.FRandRange(.55f,1.05f));
        Spec.World=FTransform(Target.Rotation*FQuat(Side,Random.FRandRange(0.f,1.f)),Target.Position+Side*(Target.SizeCm.GetAbsMin()*.25),Size/100.0);
        Spec.Tint=Target.Tint;Spec.System=ActiveSystem;Spec.Planet=Target.Planet;Spec.Material=EVoyagerDebrisMaterial(Target.Material);
        Spec.Impulse=(Side+Target.Up*.5+Away*.4).GetSafeNormal()*Random.FRandRange(.6f,1.3f)*12000.f;
        Spec.AngularDegrees=FVector(Random.FRandRange(-120.f,120.f),Random.FRandRange(-120.f,120.f),Random.FRandRange(-60.f,60.f));
        if(Destruction->EmitBody(Spec))++LastBodies;
    }
}
void AVoyagerBreakage::ApplyBlast(const FVector& Centre,float Radius,float Damage,AController* DamageInstigator)
{
    if(!HasAuthority()||ActiveSystem<1||Centre.ContainsNaN()||!FMath::IsFinite(Radius)||Radius<1||!FMath::IsFinite(Damage)||Damage<=0)return;
    const double Started=FPlatformTime::Seconds();
    LastBroken=0;LastBodies=0;bBatching=true;bSaveOwed=false;
    const int32 Planet=Voyager::NearestPlanet(ActiveSystem,Centre);
    const double Reach=FMath::Min(double(Radius)*AVoyagerDestruction::StructuralReachFraction(),100000.0);
    BatchSources.Reset();GatherSources(GetWorld(),BatchSources);BatchDestruction=AVoyagerDestruction::Find(GetWorld());
    TArray<FVoyagerBreakTarget> Targets;
    for(IVoyagerBreakableSource* Source:BatchSources)Source->CollectBreakables(Planet,Centre,Reach,Targets);
    const double Collected=FPlatformTime::Seconds();LastCollectMs=(Collected-Started)*1000.0;
    // Nearest first, so the pool spends its bodies on what the blast touched most.
    Targets.Sort([&](const FVoyagerBreakTarget& A,const FVoyagerBreakTarget& B)
    {
        const double DA=FVector::DistSquared(A.Position,Centre),DB=FVector::DistSquared(B.Position,Centre);
        return DA==DB?A.Key<B.Key:DA<DB;
    });
    for(const FVoyagerBreakTarget& Target:Targets)
    {
        // Distance to the piece's box, so a wide boulder counts from its face and a tree from its trunk.
        const FVector Local=Target.Rotation.UnrotateVector(Centre-Target.Position).GetAbs()-Target.SizeCm*.5;
        const double Distance=FVector(FMath::Max(Local.X,0.),FMath::Max(Local.Y,0.),FMath::Max(Local.Z,0.)).Size();
        const int32 Dealt=lc::BlastDamageAt(FMath::RoundToInt(FMath::Min(Damage,float(lc::BreakageMaxDamage))),lc::i64(FMath::RoundToInt(Distance)),lc::i64(FMath::RoundToInt(Reach)));
        if(Dealt<=0)continue;
        ApplyDamage(Target,float(Dealt),DamageInstigator,Centre);
    }
    const double Applied=FPlatformTime::Seconds();LastApplyMs=(Applied-Collected)*1000.0;
    // The ground cover inside the scorch burns, whatever stood on it.
    const int32 ScorchRadius=FMath::Clamp(FMath::RoundToInt(Radius*AVoyagerDestruction::ScorchReachFraction()),lc::BreakageMinScorchRadiusCm,lc::BreakageMaxScorchRadiusCm);
    const FVector Relative=Centre-Voyager::PlanetCenter(ActiveSystem,Planet);
    if(Relative.GetAbsMax()<double(lc::BreakageMaxScorchCoordCm))
    {
        lc::Scorch S{int32(FMath::RoundToInt(Relative.X)),int32(FMath::RoundToInt(Relative.Y)),int32(FMath::RoundToInt(Relative.Z)),ScorchRadius};
        FScorchRecord& Record=Scorches.FindOrAdd(PlanetKey(ActiveSystem,Planet));
        TArray<lc::Scorch> Unpacked;Unpacked.Reserve(Record.Fields.Num()/lc::BreakageScorchFields+1);
        for(int32 Index=0;Index+lc::BreakageScorchFields<=Record.Fields.Num();Index+=lc::BreakageScorchFields)Unpacked.Add(lc::UnpackScorch(&Record.Fields[Index]));
        int32 Count=Unpacked.Num(),Merged=-1;
        Unpacked.SetNum(FMath::Min(Count+1,lc::BreakageScorchCapacity));
        const lc::ScorchAdd Result=lc::AddScorch(std::span<lc::Scorch>(Unpacked.GetData(),Unpacked.Num()),Count,S,Merged);
        if(Result==lc::ScorchAdd::Added||Result==lc::ScorchAdd::Merged)
        {
            bSaveOwed=true;
            Record.Fields.SetNumUninitialized(Count*lc::BreakageScorchFields);
            for(int32 Index=0;Index<Count;++Index)lc::PackScorch(Unpacked[Index],&Record.Fields[Index*lc::BreakageScorchFields]);
            ++AuthorityRevision;PublishShard(ActiveSystem,Planet,AVoyagerBreakageShard::ScorchKind,0);
            PresentScorch(Planet,Centre,ScorchRadius,true);
        }
        else if(Result==lc::ScorchAdd::Full){++Refused;UE_LOG(LogTemp,Warning,TEXT("VOYAGER BREAKAGE SCORCH RECORD FULL system=%d planet=%d"),ActiveSystem,Planet);}
    }
    LastScorchMs=(FPlatformTime::Seconds()-Applied)*1000.0;
    bBatching=false;BatchSources.Reset();BatchDestruction=nullptr;
    if(bSaveOwed)if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
    LastBlastMs=(FPlatformTime::Seconds()-Started)*1000.0;
    if(LastBroken>0)UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE BLAST planet=%d reach_cm=%.0f candidates=%d broken=%d bodies=%d ms=%.3f collect_ms=%.3f apply_ms=%.3f scorch_ms=%.3f"),
        Planet,Reach,Targets.Num(),LastBroken,LastBodies,LastBlastMs,LastCollectMs,LastApplyMs,LastScorchMs);
}
bool AVoyagerBreakage::DamageHit(const FHitResult& Hit,float Damage,AController* DamageInstigator)
{
    if(!HasAuthority()||!Hit.GetComponent())return false;
    TArray<IVoyagerBreakableSource*> Sources;GatherSources(GetWorld(),Sources);
    FVoyagerBreakTarget Target;
    for(IVoyagerBreakableSource* Source:Sources)
        if(Source->ResolveBreakableHit(Hit,Target))
        {
            LastBroken=0;LastBodies=0;
            ApplyDamage(Target,Damage,DamageInstigator,Hit.TraceStart);
            return true;
        }
    return false;
}

void AVoyagerBreakage::SaveTo(UVoyagerSave* Save) const
{
    if(!Save)return;
    Save->Broken.Reset();
    TArray<uint64> Keys;Records.GetKeys(Keys);Keys.Sort();
    for(const uint64 Key:Keys)
    {
        const FRecord& Record=Records.FindChecked(Key);if(Record.Keys.IsEmpty())continue;
        FVoyagerBrokenRecord& Out=Save->Broken.AddDefaulted_GetRef();
        Out.System=int32(uint32(Key>>32));Out.Planet=int32((Key>>16)&0xffff);Out.Kind=uint8((Key>>8)&0xff);Out.Slice=uint8(Key&0xff);Out.Keys=Record.Keys;
    }
    TArray<uint32> PlanetKeys;Scorches.GetKeys(PlanetKeys);PlanetKeys.Sort();
    for(const uint32 Key:PlanetKeys)
    {
        const FScorchRecord& Record=Scorches.FindChecked(Key);if(Record.Fields.IsEmpty())continue;
        FVoyagerBrokenRecord& Out=Save->Broken.AddDefaulted_GetRef();
        Out.System=int32(Key>>3);Out.Planet=int32(Key&7);Out.Kind=AVoyagerBreakageShard::ScorchKind;Out.Fields=Record.Fields;
    }
}
void AVoyagerBreakage::RestoreFrom(const UVoyagerSave* Save)
{
    if(!HasAuthority())return;
    Records.Reset();Scorches.Reset();Partial.Reset();
    for(AVoyagerBreakageShard* Shard:Shards)if(IsValid(Shard))Shard->Destroy();
    Shards.Reset();ActiveSystem=INDEX_NONE;
    int32 Rejected=0,Restored=0;
    if(Save)for(const FVoyagerBrokenRecord& Entry:Save->Broken)
    {
        if(Restored>=MaxSavedRecords||Entry.System<1||Entry.Planet<0||Entry.Planet>=Voyager::PlanetCount){++Rejected;continue;}
        if(Entry.Kind==AVoyagerBreakageShard::ScorchKind)
        {
            const uint32 Key=PlanetKey(Entry.System,Entry.Planet);
            if(Entry.Fields.Num()%lc::BreakageScorchFields!=0||Scorches.Contains(Key)){++Rejected;continue;}
            TArray<lc::Scorch> Unpacked;
            for(int32 Index=0;Index+lc::BreakageScorchFields<=Entry.Fields.Num();Index+=lc::BreakageScorchFields)Unpacked.Add(lc::UnpackScorch(&Entry.Fields[Index]));
            if(!lc::ValidScorchRecord(std::span<const lc::Scorch>(Unpacked.GetData(),Unpacked.Num()))){++Rejected;continue;}
            Scorches.Add(Key).Fields=Entry.Fields;++Restored;continue;
        }
        if(Entry.Kind>=uint8(lc::BreakKindCount)||Entry.Slice>=lc::BreakageSlices||!lc::ValidBrokenKeys(std::span<const lc::u64>(Entry.Keys.GetData(),Entry.Keys.Num()))){++Rejected;continue;}
        const uint64 Key=RecordKey(Entry.System,Entry.Planet,Entry.Kind,Entry.Slice);
        if(Records.Contains(Key)&&!(Entry.System==Voyager::HomeSystem&&Entry.Kind==uint8(lc::BreakKind::Fixture))){++Rejected;continue;}
        // Every key must belong to the slice it is filed under, or two machines would disagree.
        bool bSliced=true;for(const uint64 K:Entry.Keys)if(lc::BreakageSliceOf(K)!=int32(Entry.Slice)){bSliced=false;break;}
        if(!bSliced){++Rejected;continue;}
        if(Entry.System==Voyager::HomeSystem&&Entry.Kind==uint8(lc::BreakKind::Fixture))
        {
            // Preserve broken lamps and benches when their city is relocated. Repartition
            // by the new key because the networking slice is a hash of that key.
            for(uint64 Fixture:Entry.Keys)
            {
                if(Entry.Planet>0)
                {
                    const uint64 OldSite=Fixture>>48;
                    if(OldSite>=3){++Rejected;continue;}
                    Fixture=(Fixture&0x0000ffffffffffffull)|((uint64(Entry.Planet*3)+OldSite)<<48);
                }
                auto& Target=Records.FindOrAdd(RecordKey(Entry.System,0,Entry.Kind,uint8(lc::BreakageSliceOf(Fixture)))).Keys;
                Target.AddUnique(Fixture);
            }
            ++Restored;continue;
        }
        Records.Add(Key).Keys=Entry.Keys;++Restored;
    }
    for(auto& Pair:Records)Pair.Value.Keys.Sort();
    if(Rejected>0)UE_LOG(LogTemp,Warning,TEXT("VOYAGER BREAKAGE RESTORE rejected=%d malformed, duplicate or over-budget records"),Rejected);
    ++AuthorityRevision;Tick(0);
    // Presenters already built re-read the records; nothing here is fresh.
    TArray<IVoyagerBreakableSource*> Sources;GatherSources(GetWorld(),Sources);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(State)for(const auto& Pair:Records)
    {
        if(int32(uint32(Pair.Key>>32))!=State->SystemSeed)continue;
        for(const uint64 K:Pair.Value.Keys)for(IVoyagerBreakableSource* Source:Sources)Source->PresentBroken(int32((Pair.Key>>16)&0xffff),uint8((Pair.Key>>8)&0xff),K,false);
    }
    if(State)for(const auto& Pair:Scorches)
    {
        if(int32(Pair.Key>>3)!=State->SystemSeed)continue;
        const int32 Planet=int32(Pair.Key&7);
        for(int32 Index=0;Index+lc::BreakageScorchFields<=Pair.Value.Fields.Num();Index+=lc::BreakageScorchFields)
        {
            const lc::Scorch S=lc::UnpackScorch(&Pair.Value.Fields[Index]);
            for(IVoyagerBreakableSource* Source:Sources)Source->PresentScorch(Planet,Voyager::PlanetCenter(State->SystemSeed,Planet)+FVector(S.x,S.y,S.z),S.radiusCm,false);
        }
    }
}
