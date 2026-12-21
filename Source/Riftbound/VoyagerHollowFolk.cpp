#include "VoyagerHollow.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerHollowRooms.h"
#include "VoyagerResidential.h"
#include "VoyagerCharacter.h"
#include "livingcity/sim/PlanetaryCity.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"

// A bounded visual projection of the server's resident records. The worker
// owns schedules, income, purchases, needs and housing. Nothing in this pool
// writes back a transaction or invents a resident when a street is empty.
struct FHollowFolk
{
    enum { Capacity=20, Idle=0, Talk=1, Walk=2, Sit=3, Sleep=4, ClipCount=5 };
    struct FPose
    {
        FVector Position;
        double Heading;
        double Distance;
        int32 Clip;
    };
    struct FStreet
    {
        double X,Y,Width,Height,Radius;
        int32 Count;
        double Speed;

        // Arc length along a rounded city block. Straight spans and corner
        // arcs share a tangent and a stride even when the circuit wraps.
        FPose At(double Time,int32 N) const
        {
            const double A=Width-2*Radius,B=Height-2*Radius,Turn=Radius*UE_PI*.5;
            const double Length=2*(A+B)+4*Turn;
            const double Travel=Time*Speed+(N+.17*FMath::Sin(N*11.+Y))*Length/Count;
            double S=FMath::Fmod(Travel,Length);
            if(S<0)S+=Length;
            FVector P(X+Radius,Y,0);
            FVector Forward(1,0,0);
            for(int32 Corner=0;Corner<4;++Corner)
            {
                const double Span=(Corner&1)?B:A;
                P+=Forward*FMath::Min(S,Span);
                S-=Span;
                if(S<=0)break;
                const FVector Left(-Forward.Y,Forward.X,0);
                const double Angle=FMath::Min(S,Turn)/Radius;
                P+=Radius*(Forward*FMath::Sin(Angle)+Left*(1.-FMath::Cos(Angle)));
                S-=Turn;
                if(S<=0)
                {
                    Forward=Forward*FMath::Cos(Angle)+Left*FMath::Sin(Angle);
                    break;
                }
                Forward=Left;
            }
            return {P,Forward.Rotation().Yaw+(Speed<0?180.:0.),Time*FMath::Abs(Speed),Walk};
        }
    };

    // The two market circuits join the west concourse to the central
    // crossing. Longer loops use the two public promenades and east arcades.
    static constexpr FStreet Streets[]={
        {-16340, 1400,16600, 9800,300,15, 128},
        {-15860, 3450,15600, 8200,280,13,-109},
        {-16340,-11200,16600,9800,300,14,-125},
        {-15860,-11650,15600,8200,280,13, 116},
        {-17000,-440,56500,880,420,29, 134},
        {-920,-29000,1840,58000,800,25,-122},
        {1700,10820,23200,1160,540,11,-120},
        {1700,-11980,23200,1160,540,12,114}
    };
    // Cache positions and clips per visible person, never per apartment.
    struct FPlace
    {
        FVoyagerHollowResident Row;
        int32 Rank=0;
        int32 Floor=0;
        FPose Anchor{};
    };
    struct FSlot
    {
        TWeakObjectPtr<USkeletalMeshComponent> Body;
        int32 Id=INDEX_NONE;
        int32 Tier=INDEX_NONE;
        FPlace Place;
        float UntilUpdate=0.f;
        double Heading=0.;
    };
    FSlot Slots[Capacity];
    struct FCostume
    {
        FSoftObjectPath Mesh;
        FSoftObjectPath Clips[ClipCount];
    };
    FCostume Costumes[2];
    TSharedPtr<FStreamableHandle> Assets;
    float Refresh=0;
    bool bActive=false;

    static int32 VariantFor(int32 Ordinal)
    {
        // Use the same identity seed as the contact card. Ordinal parity
        // alone would give every worker at the same firm the same mesh.
        const uint32 Seed=Voyager::Hash(uint32(Voyager::PlanetSeed(Voyager::HomeSystem,5))^
                                       (uint32(Ordinal)*104729u+5371u));
        return (Seed&1u)?0:1;
    }

    FHollowFolk()
    {
        TArray<FSoftObjectPath> Paths;
        for(int32 I=0;I<2;++I)
        {
            const TCHAR* Variant=I?TEXT("Female"):TEXT("Male");
            const FString Folder=FString::Printf(TEXT("/Game/Characters/Import/%s/Citizen%s/SkeletalMeshes/"),Variant,Variant);
            const FString Name=FString(TEXT("Citizen"))+Variant;
            auto& Suit=Costumes[I];
            Suit.Mesh=FSoftObjectPath(Folder+Name+TEXT(".")+Name);
            Paths.Add(Suit.Mesh);
            const TCHAR* Clips[]={TEXT("Idle"),TEXT("Talk"),TEXT("Walk"),TEXT("Sit"),TEXT("Sleep")};
            for(int32 J=0;J<ClipCount;++J)
            {
                const FString Clip=Name+TEXT("A_")+Name+TEXT("_")+Clips[J];
                Suit.Clips[J]=FSoftObjectPath(Folder+Clip+TEXT(".")+Clip);
                Paths.Add(Suit.Clips[J]);
            }
        }
        Assets=UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
    }

    // Bed and seat anchors match the Asterion home animation convention.
    static bool HomePose(FPlace& Place,const FVoyagerBuildingInfo& Tower)
    {
        const auto& R=Place.Row;
        const int32 Apt=R.HomeSlot/VoyagerResidential::TenanciesPerUnit;
        const int32 Tenant=R.HomeSlot%VoyagerResidential::TenanciesPerUnit;
        Place.Floor=1+Apt/VoyagerResidential::UnitsPerFloor;
        if(Place.Floor>=Tower.FloorCount)return false;
        const bool Asleep=R.Activity==int32(lc::PlanetaryActivity::Resting);
        if(Asleep||Tenant<2)
        {
            FVoyagerHomeMotion Motion;
            const auto Fixture=Asleep?lc::HomeFixture::Bed:lc::HomeFixture::Seat;
            if(!Motion.Begin(VoyagerHollow::ApartmentFrame(Tower),Apt,uint8(Fixture),
                             uint8(Asleep?Tenant:Tenant*4),0.f,10.f))return false;
            Place.Anchor={Motion.Anchor-VoyagerHollow::Origin,Motion.Facing.Yaw,0.,Asleep?Sleep:Sit};
        }
        else
        {
            const auto Unit=VoyagerResidential::Unit(Tower.Width,Tower.Depth,Apt%VoyagerResidential::UnitsPerFloor);
            const double Side=Unit.Index<4?-1.:1.;
            const double X=Tenant==2?-99.:99.;
            const FVector P(Unit.X()+X,Unit.DoorY()+Side*(Tenant==2?435.:565.),Place.Floor*Tower.FloorHeight);
            Place.Anchor={Tower.Floor-VoyagerHollow::Origin+Tower.Rotation.RotateVector(P),
                Tower.Rotation.Rotator().Yaw+(Tenant==2?Side*32.:180.+Side*32.),0.,Idle};
        }
        return true;
    }

    static FPose Sample(const FPlace& Place,double Time)
    {
        using namespace VoyagerHollow;
        const auto& R=Place.Row;
        const uint32 Key=Voyager::Hash(uint32(R.Ordinal)+38771u);
        const double Clock=Time+double(Key%10000u)*.083;
        if(R.bAtHome)return Place.Anchor;
        if(R.Goal==INDEX_NONE)
        {
            // Only residents actually on a public walk use this network.
            // An ordinal always maps to the same lane and stride, even if
            // another peer is currently showing a different set of people.
            const int32 Lane=int32(Key%UE_ARRAY_COUNT(Streets));
            const auto& Street=Streets[Lane];
            return Street.At(Clock,int32((Key>>12)%uint32(Street.Count)));
        }
        const auto& B=*Tower(R.Goal);
        const int32 Rank=Place.Rank;
        const double Side=Rank%2?-1.:1.;
        const double Glance=FMath::Sin(Clock*.81);
        auto Pose=[&](double X,double Y,double Yaw,int32 Clip,double Travel=0.)
        {
            return FPose{B.Floor-Origin+B.Rotation.RotateVector({X,Y,2.}),
                B.Rotation.Rotator().Yaw+Yaw,Travel,Clip};
        };
        if(R.Activity!=int32(lc::PlanetaryActivity::Working))
        {
            // Leave the middle register for the player.
            const double Offset=Rank%4<2?295.:485.;
            return Pose(Side*Offset,CustomerY-(Rank/4)*161.,90.+Glance*7.,Glance>.45?Talk:Idle);
        }
        if(!Rank)return Pose(0,ClerkY,-90.+Glance*11.,Glance>.58?Talk:Idle);
        if(Rank<3)
        {
            // The two assistants face the stock wall for part of their shift.
            const double Turn=FMath::SmoothStep(-.7,-.34,FMath::Cos(Clock*.27));
            return Pose(Side*353.,ClerkY,90.-Turn*180.+Glance*9.,Turn>.96&&Glance>.38?Talk:Idle);
        }
        // Staff carry out a round from their service bay to the public
        // entrance and back. Segments skirt the counter and lift wells.
        const double X=Side*(B.Width*.5-385.);
        const double Centre=Side*87.;
        const double Y=-670.;
        const double Span=FMath::Abs(X-Centre);
        const double Depth=B.Depth*.5+204.+Y;
        const double Length=Span+Depth;
        const double Speed=112.+double(Key%21u);
        const double Phase=FMath::Fmod(Clock*Speed,2.*Length+1770.);
        if(Phase>2.*Length+610.)return Pose(X,Y,Side>0?0.:180.,Idle);
        const bool Return=Phase>Length+610.;
        const double Distance=Return?2.*Length+610.-Phase:Phase;
        if(Distance<Span)
            return Pose(X-Side*Distance,Y,(Side>0)!=Return?180.:0.,Walk,Phase);
        if(Distance<Length)
            return Pose(Centre,Y-(Distance-Span),Return?90.:-90.,Walk,Phase);
        return Pose(Centre,Y-Depth,-90.+Glance*28.,Idle);
    }

    void Hide()
    {
        if(!bActive)return;
        for(auto& Slot:Slots)if(auto* Body=Slot.Body.Get())
        {
            Body->SetVisibility(false);
            Body->SetComponentTickEnabled(false);
            Slot.Id=INDEX_NONE;
        }
        bActive=false;
        Refresh=0;
    }

    void Select(AVoyagerHollow* Owner,const FVector& Eye,double Time,const TArray<FVoyagerHollowResident>& Rows)
    {
        using namespace VoyagerHollow;
        struct FPick { double D; FPlace Place; };
        TArray<FPick,TInlineAllocator<72>> Picks;
        int32 Workers[BuildingCount()]={},Visitors[BuildingCount()]={};
        int32 Level=0;
        const int32 Here=FindTower(Eye+Origin,Level);
        for(const auto& Row:Rows)
        {
            if(Row.Ordinal<0)continue;
            FPlace Place;
            Place.Row=Row;
            if(Row.bAtHome)
            {
                const auto* B=Tower(Row.Home);
                if(!B||Row.Home!=Here||Row.HomeSlot<0||!HomePose(Place,*B)||
                   Level!=Place.Floor||!Owner->HasRooms(Here,Level))continue;
            }
            else if(Row.Goal!=INDEX_NONE)
            {
                if(!Tower(Row.Goal)||!Owner->HasRooms(Row.Goal,0))continue;
                if(Row.Activity==int32(lc::PlanetaryActivity::Working))
                {
                    Place.Rank=Workers[Row.Goal]++;
                    if(Place.Rank>=5)continue;
                }
                else
                {
                    Place.Rank=Visitors[Row.Goal]++;
                    if(Place.Rank>=8)continue;
                }
            }
            else if(Row.Activity!=int32(lc::PlanetaryActivity::Socializing))continue;
            if(!Place.Floor&&Eye.Z>650.)continue;
            double D=FVector::DistSquared(Eye,Sample(Place,Time).Position);
            if(D>=FMath::Square(14500.))continue;
            for(const auto& Slot:Slots)if(Slot.Id==Row.Ordinal){D*=.8;break;}
            Picks.Add({D,Place});
        }
        Picks.Sort([](const FPick& A,const FPick& B)
        {
            return A.D==B.D?A.Place.Row.Ordinal<B.Place.Row.Ordinal:A.D<B.D;
        });
        const int32 Count=FMath::Min<int32>(Capacity,Picks.Num());
        bool Assigned[Capacity]={};
        for(auto& Slot:Slots)if(Slot.Id>=0)
        {
            bool Keep=false;
            for(int32 I=0;I<Count;++I)if(Picks[I].Place.Row.Ordinal==Slot.Id)
            {
                Slot.Place=Picks[I].Place;
                Assigned[I]=true;
                Keep=true;
                break;
            }
            if(Keep)continue;
            if(auto* Body=Slot.Body.Get())
            {
                Body->SetVisibility(false);
                Body->SetComponentTickEnabled(false);
            }
            Slot.Id=INDEX_NONE;
        }
        int32 Added=0;
        for(int32 I=0;I<Count;++I)
        {
            if(Assigned[I])continue;
            const int32 Id=Picks[I].Place.Row.Ordinal;
            auto* Mesh=Cast<USkeletalMesh>(Costumes[VariantFor(Id)].Mesh.ResolveObject());
            if(!Mesh)continue;
            FSlot* Slot=nullptr;
            for(auto& Free:Slots)if(Free.Id==INDEX_NONE)
            {
                Slot=&Free;
                if(Free.Body.IsValid()&&Free.Body->GetSkeletalMeshAsset()==Mesh)break;
            }
            if(!Slot)break;
            auto* Body=Slot->Body.Get();
            if(!Body)
            {
                Body=NewObject<USkeletalMeshComponent>(Owner);
                Owner->AddInstanceComponent(Body);
                Body->SetupAttachment(Owner->GetRootComponent());
                Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Body->SetGenerateOverlapEvents(false);
                Body->SetCanEverAffectNavigation(false);
                Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
                Body->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
                Body->ComponentTags.Add(TEXT("HollowPedestrian"));
                Body->SetSkeletalMeshAsset(Mesh);
                Body->RegisterComponent();
                Body->AddTickPrerequisiteActor(Owner);
                Slot->Body=Body;
            }
            else if(Body->GetSkeletalMeshAsset()!=Mesh)
            {
                Body->EmptyOverrideMaterials();
                Body->SetSkeletalMeshAsset(Mesh);
            }
            static const FLinearColor Tints[]={{.67f,.88f,.89f},{1.f,.74f,.52f},{.98f,.96f,.86f},{.53f,.7f,.84f},{.72f,.84f,.68f}};
            for(int32 J=0;J<Mesh->GetMaterials().Num();++J)
            {
                auto* Base=Mesh->GetMaterials()[J].MaterialInterface.Get();
                if(!Base||!Base->GetName().EndsWith(TEXT("_Cloth")))continue;
                if(auto* Fabric=Body->CreateDynamicMaterialInstance(J))
                    Fabric->SetVectorParameterValue(TEXT("Tint"),Tints[Id%UE_ARRAY_COUNT(Tints)]);
            }
            Slot->Id=Id;
            Slot->Place=Picks[I].Place;
            Slot->Heading=Sample(Slot->Place,Time).Heading;
            Slot->UntilUpdate=0;
            Slot->Tier=INDEX_NONE;
            Body->SetVisibility(true);
            Body->SetComponentTickEnabled(true);
            // Spread creation and wardrobe changes over multiple frames.
            if(++Added>=2){Refresh=0;break;}
        }
        bActive=true;
    }

    void Update(AVoyagerHollow* Owner,const FVector& Eye,double Time,float Delta,const TArray<FVoyagerHollowResident>& Rows)
    {
        if(!Assets||!Assets->HasLoadCompleted())return;
        Refresh-=Delta;
        if(Refresh<=0)
        {
            Refresh=.27f;
            Select(Owner,Eye,Time,Rows);
        }
        for(auto& Slot:Slots)
        {
            auto* Body=Slot.Body.Get();
            if(!Body||Slot.Id<0)continue;
            Slot.UntilUpdate-=Delta;
            if(Slot.UntilUpdate>0.)continue;
            const auto Pose=Sample(Slot.Place,Time);
            const double D=FVector::DistSquared(Eye,Pose.Position);
            const int32 Tier=D<FMath::Square(2800.)?0:D<FMath::Square(6500.)?1:2;
            if(Tier!=Slot.Tier)
            {
                Slot.Tier=Tier;
                Body->SetCastShadow(Tier==0);
                Body->SetComponentTickInterval(Tier==0?0.f:Tier==1?.0667f:.15f);
            }
            const double Elapsed=FMath::Max(double(Delta),-double(Slot.UntilUpdate)+(Tier==0?0.:Tier==1?.033:.066));
            Slot.UntilUpdate=Tier==0?0.f:Tier==1?.033f:.066f;
            // Ease turns at the end of a clerk's round, but never slide a
            // body across the aisle or rotate it while in a seat or bunk.
            Slot.Heading=Slot.Place.Row.bAtHome?Pose.Heading:
                Slot.Heading+FMath::Clamp(FRotator::NormalizeAxis(Pose.Heading-Slot.Heading),-Elapsed*340.,Elapsed*340.);
            const double Size=Pose.Clip==Sit||Pose.Clip==Sleep?1.:.94+.012*((Slot.Id*7)%11);
            Body->SetRelativeTransform(FTransform(FRotator(0,Slot.Heading-90.,0),Pose.Position,FVector(Size)));
            auto* Asset=Cast<UAnimationAsset>(Costumes[VariantFor(Slot.Id)].Clips[Pose.Clip].ResolveObject());
            auto* Node=Body->GetSingleNodeInstance();
            if(!Node||!Asset)continue;
            if(Node->GetAnimationAsset()!=Asset)Node->SetAnimationAsset(Asset,true,0.f);
            Node->SetPlaying(false);
            const double Length=FMath::Max(.01,double(Node->GetLength()));
            const double Phase=Slot.Id*.61803399;
            const double Cycle=Pose.Clip==Walk?Pose.Distance/(124.*Body->GetRelativeScale3D().Z):
                Time*(.89+.016*(Slot.Id%15))/Length;
            const double Moment=Pose.Clip==Sleep?2.+FMath::Fmod(Time+Phase,4.):
                Pose.Clip==Sit?1.5+FMath::Fmod(Time+Phase,3.5):FMath::Fmod(Cycle+Phase,1.)*Length;
            Node->SetPosition(float(FMath::Min(Length,Moment)),false);
        }
    }
};

void AVoyagerHollow::UpdateFolk(float Delta,const FVector& LocalViewer)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    const auto* PC=Cast<AVoyagerController>(GetWorld()->GetFirstPlayerController());
    if(!PC||!PC->IsLocalController()||PC->HollowResidents.IsEmpty()||
       LocalViewer.SizeSquared()>FMath::Square(72000.)||FMath::Abs(LocalViewer.Z)>23000.)
    {
        if(Folk)Folk->Hide();
        return;
    }
    if(!Folk)Folk=MakeShared<FHollowFolk>();
    const auto* State=GetWorld()->GetGameState();
    const double Time=State?State->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
    Folk->Update(this,LocalViewer,Time,Delta,PC->HollowResidents);
}

bool AVoyagerHollow::NearbyResident(const FVector& WorldPosition,int32& Ordinal) const
{
    Ordinal=INDEX_NONE;
    if(!Folk||!Folk->bActive)return false;
    double Best=FMath::Square(230.);
    for(const auto& Slot:Folk->Slots)
    {
        const auto* Body=Slot.Body.Get();
        if(!Body||Slot.Id==INDEX_NONE||!Body->IsVisible())continue;
        const FVector Chest=Body->GetComponentLocation()+FVector(0,0,115);
        const double D=FVector::DistSquared(Chest,WorldPosition);
        if(D>=Best)continue;
        auto* PC=GetWorld()->GetFirstPlayerController();
        const FVector Eye=WorldPosition+FVector(0,0,51);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(HollowResidentSight),false,PC?PC->GetPawn():nullptr);
        if(GetWorld()->LineTraceTestByChannel(Eye,Chest,ECC_Visibility,Query))continue;
        Ordinal=Slot.Id;
        Best=D;
    }
    return Ordinal!=INDEX_NONE;
}
