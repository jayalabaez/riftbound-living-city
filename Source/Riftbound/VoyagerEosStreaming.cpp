#include "VoyagerGameMode.h"
#include "VoyagerBastion.h"
#include "VoyagerEosSites.h"
#include "VoyagerGarrison.h"
#include "VoyagerRedoubt.h"
#include "VoyagerData.h"
#include "VoyagerBleed.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

void AVoyagerGameMode::EosLost(int32 Site,uint8 Unit,bool Airborne)
{
    auto& Loss=EosLosses.FindOrAdd(Site);
    Loss=lc::bastion::loss(Loss,Unit,Airborne);
}

namespace EosDefense
{
    template<class T>
    void Retire(TWeakObjectPtr<T>& Object)
    {
        if(auto* Actor=Object.Get())Actor->Destroy();
        Object.Reset();
    }

    struct FDemand
    {
        FVector Point;
        bool Staff=false;
    };
}

void AVoyagerGameMode::StreamPosts()
{
    using namespace EosDefense;
    namespace B=lc::bastion;
    constexpr int32 System=Voyager::HomeSystem,Planet=Voyager::BastionPlanet;
    auto* World=GetWorld();
    const auto* State=GetGameState<AVoyagerState>();
    const bool Active=State&&State->SystemSeed==System&&!State->bTransitioning&&Valid();
    const double Now=World->GetTimeSeconds();
    // Share posts across pilots. Stream only the nearest flight line for
    // each observer, but admit every battery inside the weapons envelope.
    TMap<int32,FDemand> Wanted;
    TArray<VoyagerEosSites::FSite> Sites;
    if(Active)for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
    {
        const auto* PC=It->Get();
        const APawn* Pawn=PC?PC->GetPawn():nullptr;
        if(!Pawn)continue;
        const FVector P=Pawn->GetActorLocation();
        if(FMath::Abs(FVector::Distance(P,Voyager::PlanetCenter(System,Planet))-Voyager::PlanetRadius(System,Planet))>500000.)continue;
        if(Voyager::SurfaceAltitude(System,Planet,P)>185000.)continue;
        const FVector Pole=AVoyagerBastion::Center();
        const double Polar=FVector::DistSquared(P,Pole);
        if(Polar<FMath::Square(146000.))Wanted.Add(0,{Pole,true});
        if(Polar<FMath::Square(25000.))continue;
        VoyagerEosSites::Nearby(P,162000.,Sites);
        bool Assigned=false;
        for(const auto& Site:Sites)
        {
            const double Range=FVector::DistSquared(P,Site.Point);
            if(Range>FMath::Square(186000.))continue;
            auto& Need=Wanted.FindOrAdd(Site.Id);
            Need.Point=Site.Point;
            if(!Assigned&&Range<FMath::Square(139000.)&&Polar>FMath::Square(66000.))
            {
                Need.Staff=true;
                Assigned=true;
            }
        }
    }
    for(auto It=Posts.CreateIterator();It;++It)
    {
        auto& P=It.Value();
        const auto* Need=Wanted.Find(It.Key());
        if(Need&&Need->Staff)P.LastActive=Now;
        if(Active&&(Now-P.LastActive<4.||
            (P.Pilot.IsValid()&&P.Pilot->FindComponentByClass<UVoyagerBleed>())))continue;
        Retire(P.Pilot);Retire(P.Hunter);Retire(P.Fighter);
        if(Need)continue;
        Retire(P.Battery);Retire(P.Vault);
        for(auto& Guard:P.Bunks)Retire(Guard);
        It.RemoveCurrent();
    }

    // Stage construction across polls when a fast craft crosses many cells.
    int32 Budget=5;
    TArray<int32> Keys;
    Wanted.GetKeys(Keys);
    Keys.Sort([&](int32 A,int32 C)
    {
        if(Wanted[A].Staff!=Wanted[C].Staff)return Wanted[A].Staff;
        return A<C;
    });
    for(int32 Site:Keys)
    {
        const auto& Need=Wanted[Site];
        auto& P=Posts.FindOrAdd(Site);
        if(Need.Staff)P.LastActive=Now;
        if(Budget<=0)break;
        const uint8 Missing=EosLosses.FindRef(Site);
        const FVector At=Need.Point;
        const FVector Up=Voyager::SurfaceNormal(System,Planet,At);
        const FRotator Facing=Voyager::TangentRotation(Up);
        auto Guard=[&](TWeakObjectPtr<AVoyagerBastion>& Slot,int32 Code,uint8 Loss,FVector Location)
        {
            if(Budget<=0||Slot.IsValid()||(Missing&Loss))return;
            const FTransform Pose(Facing,Location);
            auto* A=World->SpawnActorDeferred<AVoyagerBastion>(AVoyagerBastion::StaticClass(),Pose,nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
            if(!A)return;
            A->Slot=uint8(Code);
            A->Post=Site;
            A->FinishSpawning(Pose);
            Slot=A;
            --Budget;
        };
        if(Site==0)
        {
            if(!P.Vault.IsValid())
            {
                P.Vault=World->SpawnActor<AVoyagerRedoubt>(AVoyagerRedoubt::SurfaceDoor(),FRotator::ZeroRotator);
                --Budget;
            }
            if(P.Vault.IsValid())
            {
                Guard(P.Bunks[0],9,B::bunk_a,AVoyagerRedoubt::Station(0,0));
                Guard(P.Bunks[1],10,B::bunk_b,AVoyagerRedoubt::Station(1,1));
            }
        }
        else Guard(P.Battery,12,B::battery,At);
        if(!Need.Staff||Budget<=0)continue;
        const auto GroundAt=[&](FVector Offset,double Height)
        {
            return Voyager::SurfacePoint(System,Planet,Voyager::SurfaceNormal(System,Planet,At+Facing.RotateVector(Offset)),Height);
        };
        const FVector Pad=GroundAt(Site?FVector(1960,0,0):FVector(17400,-8100,0),180.);
        const auto Machine=[&](TWeakObjectPtr<AVoyagerGarrison>& Ref,FVector Location,bool Ship)
        {
            if(Budget<=0||Ref.IsValid()||(Missing&(Ship?B::fighter:B::hunter)))return;
            const FTransform Pose(Facing,Location);
            auto* A=World->SpawnActorDeferred<AVoyagerGarrison>(AVoyagerGarrison::StaticClass(),Pose,nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
            if(!A)return;
            A->bShip=Ship;
            A->Post=Site;
            A->FinishSpawning(Pose);
            Ref=A;
            --Budget;
        };
        Machine(P.Hunter,GroundAt(Site?FVector(-1900,1000,0):FVector(16400,3600,0),620.),false);
        Machine(P.Fighter,Pad,true);
        if(!P.Fighter.IsValid()||!P.Fighter->Flying())
        {
            Guard(P.Pilot,11,B::pilot,GroundAt((Site?FVector(1960,0,0):FVector(17400,-8100,0))+FVector(150,-1120,0),2.));
            if(P.Fighter.IsValid()&&P.Pilot.IsValid())P.Fighter->Link(P.Pilot.Get());
        }
    }
}
