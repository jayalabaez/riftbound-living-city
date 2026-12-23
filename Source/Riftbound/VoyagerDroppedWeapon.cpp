#include "VoyagerDroppedWeapon.h"
#include "VoyagerTrauma.h"
#include "VoyagerCharacter.h"
#include "VoyagerCitizen.h"
#include "VoyagerGameMode.h"
#include "VoyagerPolice.h"
#include "VoyagerBastion.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace VoyagerDroppedWeapon
{
const lc::salvage::Rules& Settings()
{
    static const auto Config=[](){
        lc::salvage::Rules S{};
        FString Text;
        TSharedPtr<FJsonObject> Row;
        if(FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/salvage.json")))&&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Row)&&Row&&
            Row->TryGetNumberField(TEXT("cells"),S.cells)&&Row->TryGetNumberField(TEXT("reach_cm"),S.reach_cm)&&
            Row->TryGetNumberField(TEXT("recovery_cm"),S.recovery_cm)&&Row->TryGetNumberField(TEXT("settle_ticks"),S.settle_ticks)&&
            Row->TryGetNumberField(TEXT("grace_ticks"),S.grace_ticks)&&Row->TryGetNumberField(TEXT("return_ticks"),S.return_ticks)&&
            Row->TryGetNumberField(TEXT("lifetime_ticks"),S.lifetime_ticks)&&lc::salvage::valid(S))return S;
        UE_LOG(LogTemp,Error,TEXT("Invalid CityData/salvage.json. Disabling weapon salvage."));
        return lc::salvage::Rules{};
    }();
    return Config;
}

namespace
{
    const FName Released(TEXT("VoyagerDroppedWeapon"));
    const FName Settled(TEXT("VoyagerDroppedRest"));
    const FName Sling(TEXT("VoyagerSlung"));
    const FName Chest(TEXT("spine02"));

    float Clock(UWorld* World)
    {
        auto* State=World->GetGameState();
        return State?float(State->GetServerWorldTimeSeconds()):float(World->GetTimeSeconds());
    }
    FVoyagerTrauma* StateOf(AActor* Owner)
    {
        if(auto* Unit=Cast<AVoyagerBastion>(Owner))return &Unit->Trauma;
        if(auto* Unit=Cast<AVoyagerCitizen>(Owner))return &Unit->Trauma;
        if(auto* Unit=Cast<AVoyagerPoliceUnit>(Owner))return &Unit->Trauma;
        return nullptr;
    }
    USceneComponent* Weapon(AActor* Owner)
    {
        if(!IsValid(Owner)||Owner->GetNetMode()==NM_DedicatedServer)return nullptr;
        auto* Rifle=Cast<USceneComponent>(Owner->FindComponentByTag(USceneComponent::StaticClass(),TEXT("VoyagerWeapon")));
        return Rifle&&Rifle->IsRegistered()?Rifle:nullptr;
    }

    // Only presentation follows the animated hand. Both peers land at the
    // authoritative point, including when the owner died or left cover.
    struct FToss
    {
        TWeakObjectPtr<USceneComponent> Rifle;
        FVector Origin,Floor,Up;
        FQuat Start,Rest;
        double Flight=0.;
        float Time=0.f;
        bool Advance(float Now)
        {
            auto* Gun=Rifle.Get();
            if(!Gun||!Gun->IsRegistered()||!Gun->ComponentHasTag(Released))return false;
            const double Age=FMath::Max(0.f,Now-Time);
            if(Age<Flight)
            {
                const double T=Age/Flight;
                const FVector Point=FMath::Lerp(Origin,Floor,T)+Up*(490.*Age*(Flight-Age));
                Gun->SetWorldLocationAndRotation(Point,FQuat::Slerp(Start,Rest,T));
            }
            else if(Age<Flight+.22)
            {
                const double T=Age-Flight;
                const double Lift=490.*T*(.22-T);
                Gun->SetWorldLocationAndRotation(Floor+Up*Lift,FQuat(Rest.GetAxisX(),.032*Lift)*Rest);
            }
            else
            {
                Gun->SetWorldLocationAndRotation(Floor,Rest);
                Gun->ComponentTags.AddUnique(Settled);
                return false;
            }
            return true;
        }
    };
    struct FLoose
    {
        TWeakObjectPtr<AActor> Owner;
        float Time=0.f;
        FToss Motion;
        bool Moving=false;
    };
    struct FDrops
    {
        TMap<UWorld*,TArray<FLoose>> Scenes;
        FDelegateHandle Step,End;
        FDrops()
        {
            Step=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FDrops::Update);
            End=FWorldDelegates::OnWorldCleanup.AddRaw(this,&FDrops::Clear);
        }
        ~FDrops()
        {
            FWorldDelegates::OnWorldPostActorTick.Remove(Step);
            FWorldDelegates::OnWorldCleanup.Remove(End);
        }
        void Clear(UWorld* World,bool,bool){Scenes.Remove(World);}
        void Update(UWorld* World,ELevelTick Mode,float Dt)
        {
            auto* Items=Scenes.Find(World);
            if(!Items||Dt<=0||Mode==LEVELTICK_PauseTick)return;
            const float Now=Clock(World);
            for(int32 I=Items->Num()-1;I>=0;--I)
            {
                auto& Entry=(*Items)[I];
                auto* Owner=Entry.Owner.Get();
                auto* State=Owner?StateOf(Owner):nullptr;
                if(!State||State->DropTime!=Entry.Time){Items->RemoveAtSwap(I);continue;}
                if(Now-Entry.Time>=Settings().lifetime_ticks*.05f)
                {
                    Items->RemoveAtSwap(I);
                    if(Owner->HasAuthority())State->RetireWeapon(Owner,false);
                    else if(auto* Gun=Weapon(Owner))Gun->SetVisibility(false,true);
                    continue;
                }
                if(Entry.Moving)Entry.Moving=Entry.Motion.Advance(Now);
            }
            if(Items->IsEmpty())Scenes.Remove(World);
        }
    };
    FDrops& Pool(){static FDrops Drops;return Drops;}

    FLoose& Register(AActor* Owner,float Time)
    {
        auto& Entries=Pool().Scenes.FindOrAdd(Owner->GetWorld());
        if(auto* Old=Entries.FindByPredicate([Owner](const FLoose& E){return E.Owner.Get()==Owner;}))
        {
            if(Old->Time!=Time){Old->Time=Time;Old->Moving=false;}
            return *Old;
        }
        Entries.RemoveAll([](const FLoose& E){
            const auto* T=VoyagerTrauma::Find(E.Owner.Get());
            return !T||T->DropTime!=E.Time;
        });
        if(Entries.Num()>=16)
        {
            int32 Index=0;
            for(int32 I=1;I<Entries.Num();++I)if(Entries[I].Time<Entries[Index].Time)Index=I;
            auto* Previous=Entries[Index].Owner.Get();
            Entries.RemoveAtSwap(Index);
            if(Previous&&Previous->HasAuthority())StateOf(Previous)->RetireWeapon(Previous,false);
            else if(auto* Rifle=Weapon(Previous))Rifle->SetVisibility(false,true);
        }
        auto& Entry=Entries.AddDefaulted_GetRef();
        Entry.Owner=Owner;
        Entry.Time=Time;
        return Entry;
    }
}

FVector Location(const AActor* Owner)
{
    const auto* State=VoyagerTrauma::Find(Owner);
    return State&&State->DropTime>0.f?State->DropAt:FVector::ZeroVector;
}

void Track(AActor* Owner)
{
    if(const auto* T=StateOf(Owner))Register(Owner,T->DropTime);
}

void Synchronize(AActor* Owner)
{
    const auto* State=VoyagerTrauma::Find(Owner);
    if(!State)return;
    auto* Gun=Weapon(Owner);
    if(!Gun)
    {
        if(State->DropTime>0.f)Track(Owner);
        return;
    }
    if(!State->bDisarmed)
    {
        if(!Gun->ComponentHasTag(Released))return;
        auto* Body=Owner->FindComponentByClass<USkeletalMeshComponent>();
        if(!Body)return;
        Gun->ComponentTags.Remove(Released);
        Gun->ComponentTags.Remove(Settled);
        Gun->ComponentTags.AddUnique(Sling);
        Gun->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform,Chest);
        Stow(Owner,false);
        Gun->SetVisibility(true,true);
        return;
    }
    const bool Already=Gun->ComponentHasTag(Released);
    Gun->ComponentTags.AddUnique(Released);
    Gun->ComponentTags.Remove(Sling);
    if(!Already)Gun->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    if(State->DropTime<=0.f){Gun->SetVisibility(false,true);return;}
    auto& Entry=Register(Owner,State->DropTime);
    if(Already&&Entry.Motion.Rifle.Get()==Gun&&Entry.Motion.Time==Entry.Time)return;
    Gun->ComponentTags.Remove(Settled);
    Gun->SetVisibility(true,true);
    auto& Shot=Entry.Motion;
    Shot.Rifle=Gun;
    Shot.Start=Gun->GetComponentQuat();
    Shot.Origin=Gun->GetComponentLocation();
    Shot.Up=Owner->GetActorUpVector();
    Shot.Floor=State->DropAt;
    Shot.Time=State->DropTime;
    const double Side=State->Part==2?-1.:1.;
    const FVector Forward=Owner->GetActorForwardVector()+Owner->GetActorRightVector()*Side*.48;
    FHitResult Hit;
    const FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerRifleTilt),false,Owner);
    const bool Surface=Owner->GetWorld()->LineTraceSingleByObjectType(Hit,Shot.Floor+Shot.Up*16.,Shot.Floor-Shot.Up*28.,
        FCollisionObjectQueryParams(ECC_WorldStatic),Q);
    Shot.Rest=FRotationMatrix::MakeFromYX(Surface?Hit.ImpactNormal:Shot.Up,Forward).ToQuat();
    const double Height=FMath::Max(0.,(Shot.Origin-Shot.Floor).Dot(Shot.Up));
    Shot.Flight=(64.+FMath::Sqrt(4096.+1960.*Height))/980.;
    Entry.Moving=Shot.Advance(Clock(Owner->GetWorld()));
}

namespace
{
    struct FPickup
    {
        AActor* Owner=nullptr;
        lc::salvage::Result Award;
    };
    FPickup Nearby(AVoyagerCharacter* Player)
    {
        FPickup Pick;
        if(!Player||Player->Health<=0||Player->InHomeAction())return Pick;
        auto* World=Player->GetWorld();
        const auto* Entries=Pool().Scenes.Find(World);
        if(!Entries||Entries->IsEmpty())return Pick;
        const auto* PS=Player->GetPlayerState<AVoyagerPlayerState>();
        const auto* State=World->GetGameState<AVoyagerState>();
        if(!PS||!State||State->bTransitioning)return Pick;
        const auto& Rules=Settings();
        const float Now=Clock(World);
        double Best=double(Rules.reach_cm)+.01;
        for(const auto& Entry:*Entries)
        {
            AActor* Owner=Entry.Owner.Get();
            const auto* T=VoyagerTrauma::Find(Owner);
            if(!T||T->DropTime!=Entry.Time||!T->bDisarmed)continue;
            const double Range=FVector::Distance(Player->GetActorLocation(),T->DropAt);
            if(Range>=Best)continue;
            const int32 Age=FMath::FloorToInt((Now-Entry.Time)*20.f);
            const auto Offer=lc::salvage::claim(Rules,Age,FMath::CeilToInt(Range),true,true,false,0,
                PS->ItemCount(EVoyagerItem::Carbine)>0,PS->ItemCount(EVoyagerItem::EnergyCell));
            if(Offer.action!=lc::salvage::Transfer::collect)continue;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerClaim),false,Player);
            Query.AddIgnoredActor(Owner);
            if(World->LineTraceTestByChannel(Player->GetPawnViewLocation(),
                T->DropAt+Owner->GetActorUpVector()*8.,ECC_Visibility,Query))continue;
            Best=Range;
            Pick={Owner,Offer};
        }
        return Pick;
    }
}
FString Prompt(AVoyagerCharacter* Player)
{
    const auto Pick=Nearby(Player);
    if(!Pick.Owner)return FString();
    if(Pick.Award.give_carbine&&!Pick.Award.cells)return TEXT("E  TAKE PATROL CARBINE");
    return Pick.Award.give_carbine?FString::Printf(TEXT("E  TAKE CARBINE + %d CELLS"),Pick.Award.cells):
        FString::Printf(TEXT("E  SALVAGE %d CELLS"),Pick.Award.cells);
}

bool TryPickup(AVoyagerCharacter* Player)
{
    if(!IsValid(Player)||!Player->HasAuthority())return false;
    auto* PC=Cast<AVoyagerController>(Player->GetController());
    auto* PS=Player->GetPlayerState<AVoyagerPlayerState>();
    if(!PC||PC->GetPawn()!=Player||!PS)return false;
    // Serialized on the game thread. A second E or rearm sees DropTime==0.
    const auto Pick=Nearby(Player);
    if(!Pick.Owner)return false;
    auto* T=StateOf(Pick.Owner);
    if(!T||T->DropTime<=0.f||!PS->GrantSalvage(Pick.Award.give_carbine,Pick.Award.cells))return false;
    T->RetireWeapon(Pick.Owner,false);
    if(Pick.Award.give_carbine)Player->EquipCarbine();
    const FString Amount=Pick.Award.cells?FString::Printf(TEXT("+%d energy cells"),Pick.Award.cells):TEXT("Cell pack full");
    PC->Notify(Pick.Award.give_carbine?FString(TEXT("Patrol carbine equipped  /  9  /  "))+Amount:Amount);
    return true;
}
void Stow(AActor* Owner,bool Stowed)
{
    auto* Gun=Weapon(Owner);
    if(!Gun||Gun->ComponentHasTag(Released)||Gun->ComponentHasTag(Sling)==Stowed)return;
    const auto* Trauma=VoyagerTrauma::Find(Owner);
    if(!Trauma||Trauma->bFatal||Trauma->bDisarmed)return;
    auto* Body=Owner->FindComponentByClass<USkeletalMeshComponent>();
    if(!Body||!Body->GetSkeletalMeshAsset())return;
    const auto& Bones=Body->GetSkeletalMeshAsset()->GetRefSkeleton();
    const int32 Joint=Bones.FindBoneIndex(Chest);
    if(Joint==INDEX_NONE)return;
    FTransform Bind=FTransform::Identity;
    for(int32 I=Joint;I!=INDEX_NONE;I=Bones.GetParentIndex(I))Bind=Bind*Bones.GetRefBonePose()[I];
    const FTransform Shoulder(FRotator(-65,90,0),FVector(-20,-6,129));
    const bool City=Gun->ComponentHasTag(TEXT("VoyagerCityCarbine"));
    if(Stowed)
    {
        Gun->ComponentTags.Add(Sling);
        if(City)Gun->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform,Chest);
    }
    else
    {
        Gun->ComponentTags.Remove(Sling);
        if(City&&Body->GetAttachParent())
        {
            Gun->AttachToComponent(Body->GetAttachParent(),FAttachmentTransformRules::KeepRelativeTransform);
            Gun->SetRelativeTransform(Shoulder);
            return;
        }
    }
    const bool Aim=!Stowed&&Gun->ComponentHasTag(TEXT("VoyagerOfficerCarbine"));
    const FTransform Position=Aim?FTransform(FVector(28,13,133)):Shoulder;
    Gun->SetRelativeTransform(Position*FTransform(FRotator(0,-90,0)).Inverse()*Bind.Inverse());
}
}

void FVoyagerTrauma::ReleaseWeapon(AActor* Owner,float Now)
{
    if(bDisarmed||!Owner->HasAuthority())return;
    if(const auto* Citizen=Cast<AVoyagerCitizen>(Owner);Citizen&&!Citizen->IsSecurityGuard())return;
    if(!lc::salvage::valid(VoyagerDroppedWeapon::Settings()))return;
    bDisarmed=true;
    const FVector Up=Owner->GetActorUpVector();
    ReleasePoint=Owner->GetActorLocation();
    const FVector Grip=ReleasePoint+Up*(DownTime>0.f?38.:126.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerDisarm),false,Owner);
    const FCollisionObjectQueryParams Static(ECC_WorldStatic);
    auto* World=Owner->GetWorld();
    FHitResult Hit;
    const double Side=Part==2?-1.:1.;
    // Two alternatives and a last resort at the feet for walls and ledges.
    for(double Offset:{Side,-Side,0.})
    {
        const FVector At=Grip+Owner->GetActorRightVector()*Offset*89.+Owner->GetActorForwardVector()*(Offset?34.:0.);
        if(Offset&&World->LineTraceTestByObjectType(Grip,At,Static,Query))continue;
        if(!World->LineTraceSingleByObjectType(Hit,At+Up*10.,At-Up*300.,Static,Query)||
           Hit.bStartPenetrating||Hit.ImpactNormal.Dot(Up)<.52)continue;
        const FVector Land=Hit.ImpactPoint+Hit.ImpactNormal*(Owner->IsA<AVoyagerPoliceUnit>()?9.8:3.7);
        if(Offset&&World->LineTraceTestByObjectType(Grip,Land+Up*3.,Static,Query))continue;
        DropAt=Land;
        DropTime=FMath::Max(.001f,Now);
        VoyagerDroppedWeapon::Track(Owner);
        return;
    }
}

void FVoyagerTrauma::RetireWeapon(AActor* Owner,bool Recovered)
{
    if(!Owner->HasAuthority()||DropTime<=0.f)return;
    DropTime=RearmAt=0.f;
    DropAt=FVector::ZeroVector;
    bDisarmed=!Recovered;
    Owner->ForceNetUpdate();
    Present(Owner);
}
