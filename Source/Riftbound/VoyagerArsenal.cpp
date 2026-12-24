#include "VoyagerArsenal.h"
#include "VoyagerBastion.h"
#include "VoyagerRedoubt.h"
#include "VoyagerCitizen.h"
#include "VoyagerCharacter.h"
#include "VoyagerPolice.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    struct FArsenalData
    {
        lc::arsenal::Profile Rows[int32(EVoyagerItem::Count)-VoyagerItems::SupplyCount]{};
        FArsenalData()
        {
            static const TCHAR* Keys[]={TEXT("carbine"),TEXT("shotgun"),TEXT("sniper"),TEXT("pistol")};
            static_assert(UE_ARRAY_COUNT(Keys)==UE_ARRAY_COUNT(Rows));
            FString Text;
            TSharedPtr<FJsonObject> Root;
            const bool Loaded=FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/arsenal.json")))&&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Root)&&Root;
            for(int32 I=0;I<UE_ARRAY_COUNT(Keys);++I)
            {
                const TSharedPtr<FJsonObject>* Object=nullptr;
                auto& P=Rows[I];
                if(Loaded&&Root->TryGetObjectField(Keys[I],Object)&&Object&&Object->IsValid()&&
                    (*Object)->TryGetNumberField(TEXT("player_damage"),P.player_damage)&&
                    (*Object)->TryGetNumberField(TEXT("player_ticks"),P.player_ticks)&&
                    (*Object)->TryGetNumberField(TEXT("cell_cost"),P.cell_cost)&&
                    (*Object)->TryGetNumberField(TEXT("pellets"),P.pellets)&&
                    (*Object)->TryGetNumberField(TEXT("spread_mdeg"),P.spread_mdeg)&&
                    (*Object)->TryGetNumberField(TEXT("range_cm"),P.range_cm)&&
                    (*Object)->TryGetNumberField(TEXT("zoom_deg"),P.zoom_deg)&&
                    (*Object)->TryGetNumberField(TEXT("magazine"),P.magazine)&&
                    (*Object)->TryGetNumberField(TEXT("reload_ticks"),P.reload_ticks)&&
                    (*Object)->TryGetNumberField(TEXT("drop_cells"),P.drop_cells)&&
                    (*Object)->TryGetNumberField(TEXT("npc_damage"),P.npc_damage)&&
                    (*Object)->TryGetNumberField(TEXT("npc_range_cm"),P.npc_range_cm)&&
                    (*Object)->TryGetNumberField(TEXT("charge_ticks"),P.charge_ticks)&&
                    (*Object)->TryGetNumberField(TEXT("cooldown_ticks"),P.cooldown_ticks)&&
                    (*Object)->TryGetNumberField(TEXT("flank_cm"),P.flank_cm)&&
                    lc::arsenal::valid(P))continue;
                UE_LOG(LogTemp,Error,TEXT("Invalid CityData/arsenal.json profile %s. Using patrol defaults."),Keys[I]);
                P={40,3,1,1,0,120000,50,4,46,18,9,8000,13,29,380};
            }
        }
    };

    const FVoyagerTactics* StateFor(const AActor* Owner)
    {
        if(const auto* B=Cast<AVoyagerBastion>(Owner))return B->Health>0&&!B->IsTower()?&B->Tactics:nullptr;
        if(const auto* C=Cast<AVoyagerCitizen>(Owner))return C->IsAlive()&&C->IsSecurityGuard()?&C->Tactics:nullptr;
        if(const auto* U=Cast<AVoyagerPoliceUnit>(Owner))return U->GetHealth()>0&&!U->IsVehicle()&&!U->IsDrone()?&U->Tactics:nullptr;
        return nullptr;
    }

    double ServerSeconds(const AActor* Owner)
    {
        const auto* World=Owner->GetWorld();
        const auto* State=World->GetGameState();
        return State?State->GetServerWorldTimeSeconds():World->GetTimeSeconds();
    }
}

namespace VoyagerArsenal
{
    const lc::arsenal::Profile& Profile(EVoyagerItem Item)
    {
        static const FArsenalData Data;
        return Data.Rows[VoyagerItems::IsWeapon(Item)?int32(Item)-VoyagerItems::SupplyCount:0];
    }

    EVoyagerItem Weapon(const AActor* Owner)
    {
        using E=EVoyagerItem;
        if(const auto* Explorer=Cast<AVoyagerCharacter>(Owner))
        {
            if(!Explorer->bWeaponMode)return E::Count;
            return Explorer->EquippedWeapon()==E::Count?E::Pistol:Explorer->EquippedWeapon();
        }
        if(const auto* B=Cast<AVoyagerBastion>(Owner))
        {
            constexpr E Loadout[]={E::Carbine,E::Shotgun,E::Carbine,E::Sniper,E::Pistol,E::Shotgun};
            if(B->Slot==9)return E::Carbine;
            if(B->Slot==10)return E::Shotgun;
            if(B->Slot==11)return E::Pistol;
            return B->Slot>=3&&B->Slot<9?Loadout[B->Slot-3]:E::Count;
        }
        if(const auto* C=Cast<AVoyagerCitizen>(Owner);C&&C->IsSecurityGuard())
            return (uint32(C->OrdinalIndex())*2654435761u>>30)==0?E::Carbine:E::Pistol;
        if(const auto* U=Cast<AVoyagerPoliceUnit>(Owner);U&&!U->IsDrone()&&!U->IsVehicle())
        {
            constexpr E Response[]={E::Carbine,E::Shotgun,E::Pistol,E::Sniper};
            return Response[uint32(U->OfficerSlot())%UE_ARRAY_COUNT(Response)];
        }
        return E::Count;
    }

    int32 Tick(const AActor* Owner){return FMath::FloorToInt(ServerSeconds(Owner)*20.);}
    bool Ready(const AActor* Owner)
    {
        if(const auto* Explorer=Cast<AVoyagerCharacter>(Owner))return Explorer->Health>0&&Explorer->bWeaponMode&&!Explorer->InHomeAction();
        const auto* S=StateFor(Owner);
        const auto* T=S&&S->bReady?VoyagerTrauma::Find(Owner):nullptr;
        return T&&!T->Suppressed(Owner);
    }
    bool Moving(const AActor* Owner)
    {
        if(const auto* Explorer=Cast<AVoyagerCharacter>(Owner))return !Explorer->GetVelocity().IsNearlyZero(25.f);
        const auto* S=StateFor(Owner);
        return S&&S->bStrafing;
    }
    float Reload(const AActor* Owner)
    {
        if(const auto* Explorer=Cast<AVoyagerCharacter>(Owner))return Explorer->WeaponReloadProgress();
        const auto* S=StateFor(Owner);
        if(!S||S->ReloadEnd<=0.f||!Ready(Owner))return -1.f;
        const double Left=S->ReloadEnd-ServerSeconds(Owner);
        return Left>0.?float(FMath::Max(0.,1.-20.*Left/Profile(Weapon(Owner)).reload_ticks)):-1.f;
    }

    FVector Ray(FVector Aim,FVector Up,int32 Index,const lc::arsenal::Profile& P)
    {
        Aim=Aim.GetSafeNormal();
        if(Index<=0||P.pellets<=1)return Aim;
        const FVector Right=FRotationMatrix::MakeFromXZ(Aim,Up).GetUnitAxis(EAxis::Y);
        const double Angle=360.*(Index-1)/(P.pellets-1);
        return (Aim+Right.RotateAngleAxis(Angle,Aim)*FMath::Tan(FMath::DegreesToRadians(.001*P.spread_mdeg))).GetSafeNormal();
    }

    bool Fire(AActor* Owner,APawn* Target,FVector Start,FVector Point,FVector& Impact,float Scale)
    {
        const auto& P=Profile(Weapon(Owner));
        const FVector Aim=(Point-Start).GetSafeNormal();
        const FVector Up=Owner->GetActorUpVector();
        FCollisionQueryParams Q(SCENE_QUERY_STAT(PatrolShot),false,Owner);
        FHitResult First;
        int32 Hits=0;
        for(int32 I=0;I<P.pellets;++I)
        {
            const FVector End=Start+Ray(Aim,Up,I,P)*P.npc_range_cm;
            FHitResult Hit;
            const bool Blocked=Owner->GetWorld()->LineTraceSingleByChannel(Hit,Start,End,ECC_Visibility,Q);
            if(!I)Impact=Blocked?Hit.ImpactPoint:End;
            if(Blocked&&Hit.GetActor()==Target)
            {
                if(!Hits)First=Hit;
                ++Hits;
            }
        }
        return Hits&&UGameplayStatics::ApplyPointDamage(Target,Hits*P.npc_damage*Scale,Aim,First,nullptr,Owner,nullptr)>0;
    }
}

namespace
{
    struct FLane
    {
        UWorld* World;
        FVector Up;
        FCollisionQueryParams Q;
        FCollisionObjectQueryParams Walls{ECC_WorldStatic};
        explicit FLane(AActor* Owner):World(Owner->GetWorld()),Up(Owner->GetActorUpVector()),
            Q(SCENE_QUERY_STAT(GuardLane),false,Owner){}
        bool Clear(FVector From,FVector& To) const
        {
            FHitResult Floor;
            if(!World->LineTraceSingleByObjectType(Floor,To+Up*72.,To-Up*72.,Walls,Q)||
                Floor.bStartPenetrating||Floor.ImpactNormal.Dot(Up)<.78)return false;
            To=Floor.ImpactPoint+Up*2.;
            const FVector Lift=Up*90.;
            return !World->SweepTestByChannel(From+Lift,To+Lift,FQuat::FindBetweenNormals(FVector::UpVector,Up),
                ECC_Visibility,FCollisionShape::MakeCapsule(34.f,78.f),Q);
        }
    };
}

void FVoyagerTactics::Stop()
{
    bReady=bStrafing=false;
    Move=lc::arsenal::Move::idle;
}

void FVoyagerTactics::Reposition(AActor* Owner,APawn* Target,int32 Slot,int32 Tick)
{
    using namespace lc::arsenal;
    const auto& P=VoyagerArsenal::Profile(VoyagerArsenal::Weapon(Owner));
    const bool Reloading=Mag.reloading(Tick);
    if(Reloading)ReloadEnd=Mag.reload_until*.05f;
    Origin=Owner->GetActorLocation();
    // Use the sighting from before the hit, even if it triggered a rescue.
    if(!IsValid(Target))return;
    Move=lc::arsenal::Move::idle;
    const FLane Lane(Owner);
    const FVector Forward=FVector::VectorPlaneProject(Threat-Origin,Lane.Up).GetSafeNormal();
    if(Forward.IsNearlyZero())return;
    const double Hand=side(Slot,Mag.shots);
    const double Distance=FVector::Distance(Origin,Threat);
    // Cross the enemy's sightline. Close on distant targets but don't run
    // through them. Search a larger fan only on the last round in a magazine.
    const double Angle=Distance<550.?98.:Distance>P.npc_range_cm*.6?52.:74.;
    const double Reach=FMath::Min(double(P.flank_cm),double(P.cooldown_ticks-3)*14.);
    bool Screen=false,Open=false;
    const auto* B=Cast<AVoyagerBastion>(Owner);
    for(double Sweep:{Angle,-Angle,114.,-114.,58.,-58.,135.,-135.,88.,-88.,32.,-32.})
    {
        const double Length=Reloading?P.flank_cm*(FMath::Abs(Sweep)==Angle?1.:1.55):Reach;
        FVector At=Origin+Forward.RotateAngleAxis(Hand*Sweep,Lane.Up)*Length;
        if(B&&B->InVault())
        {
            if(!AVoyagerRedoubt::Inside(At))continue;
        }
        else if(B)
        {
            if(B->Slot<9&&FVector::DistSquared(At,B->Site((B->Slot-3)/2))>FMath::Square(15500.))continue;
            if(FVector::DistSquared(At,B->Center())<FMath::Square(9000.))continue;
        }
        if(!Lane.Clear(Origin,At))continue;
        const bool Hidden=Lane.World->LineTraceTestByObjectType(Threat,At+Lane.Up*146.,Lane.Walls,Lane.Q);
        if(Hidden&&Reloading)
        {
            Goal=At;
            Screen=true;
            break;
        }
        if(!Hidden&&!Open)
        {
            Goal=At;
            Open=true;
            if(!Reloading)break;
        }
    }
    Move=lc::arsenal::select(Reloading,Screen,Open);
    if(Moving())++Moves;
    if(Screen)++Covers;
    StartTick=Tick+(Reloading?0:3);
    bStrafing=false;
    Owner->ForceNetUpdate();
}

bool FVoyagerTactics::Travel(AActor* Owner,int32 Tick,float Delta,double Speed)
{
    using namespace lc::arsenal;
    bStrafing=false;
    if(!Moving())return false;
    if(Tick<StartTick)return true;
    const FVector From=Owner->GetActorLocation();
    Move=advance(Move,Mag.reloading(Tick),FVector::DistSquared(From,Goal)<12.*12.,false);
    if(!Moving())return false;
    if(Move==lc::arsenal::Move::return_to_fire)Goal=Origin;
    if(FVector::DistSquared(From,Goal)<12.*12.)return true;
    const FLane Lane(Owner);
    FVector Next=From+(Goal-From).GetClampedToMaxSize(Speed*FMath::Min(Delta,.15f));
    if(!Lane.Clear(From,Next))
    {
        Move=advance(Move,false,false,true);
        return false;
    }
    Owner->SetActorLocationAndRotation(Next,FRotationMatrix::MakeFromZX(Lane.Up,Threat-Next).Rotator());
    bStrafing=true;
    return true;
}
