#include "VoyagerHollow.h"
#include "VoyagerHollowSite.h"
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

// Local street scenery only. These figures never enter the planetary citizen
// registry, block a ship, or manufacture jobs, money or legal identities.
struct FHollowFolk
{
    enum { Capacity=20, Idle=0, Talk=1, Walk=2 };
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
    static inline const FVector2D Pairs[]={
        {-16900,1900},{-16800,-3100},{-15500,12100},{-15200,-12100},
        {-9200,10600},{-6700,-10600},{-2100,2200},{2400,-2500},
        {14500,1880},{20800,-2030},{31400,-3950}
    };
    static constexpr auto& Counters=VoyagerHollow::Counters;
    static constexpr int32 Total=[]
    {
        int32 N=2*(UE_ARRAY_COUNT(Pairs)+UE_ARRAY_COUNT(Counters));
        for(const auto& Street:Streets)N+=Street.Count;
        return N;
    }();
    struct FSlot
    {
        TWeakObjectPtr<USkeletalMeshComponent> Body;
        int32 Id=INDEX_NONE;
        int32 Tier=INDEX_NONE;
    };
    FSlot Slots[Capacity];
    struct FCostume
    {
        FSoftObjectPath Mesh;
        FSoftObjectPath Clips[3];
    };
    FCostume Costumes[2];
    TSharedPtr<FStreamableHandle> Assets;
    float Refresh=0;
    bool bActive=false;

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
            const TCHAR* Clips[]={TEXT("Idle"),TEXT("Talk"),TEXT("Walk")};
            for(int32 J=0;J<3;++J)
            {
                const FString Clip=Name+TEXT("A_")+Name+TEXT("_")+Clips[J];
                Suit.Clips[J]=FSoftObjectPath(Folder+Clip+TEXT(".")+Clip);
                Paths.Add(Suit.Clips[J]);
            }
        }
        Assets=UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
    }

    static FPose Sample(int32 Id,double Time)
    {
        for(const auto& Street:Streets)
        {
            if(Id<Street.Count)return Street.At(Time,Id);
            Id-=Street.Count;
        }
        if(Id<int32(2*UE_ARRAY_COUNT(Counters)))
        {
            // Face the market from the far side of each stall, outside the
            // counter mesh and between its two supports.
            const double Side=(Id&1)?-1.:1.;
            const double X=Counters[Id/2];
            const double Turn=FMath::Sin(Time*.5+X);
            return {{X,Side*13640.,0},-Side*90.+Turn*12.,0.,Turn>.52?Talk:Idle};
        }
        Id-=int32(2*UE_ARRAY_COUNT(Counters));
        const FVector2D Centre=Pairs[Id/2];
        const double Side=(Id&1)?-1.:1.;
        const double Heading=Id/2*73.+13.+((Id&1)?180.:0.);
        const FVector P=FVector(Centre,0)-FRotator(0,Heading,0).Vector()*75.;
        const double Turn=FMath::Sin(Time*.68+Id/2);
        return {P,Heading+5.*FMath::Sin(Time*.91+Id),0.,Side*Turn>.08?Talk:Idle};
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

    void Select(AVoyagerHollow* Owner,const FVector& Eye,double Time)
    {
        struct FPick{double D;int32 Id;};
        TArray<FPick,TInlineAllocator<Total>> Picks;
        bool Visible[Total]={};
        for(const auto& Slot:Slots)if(Slot.Id>=0)Visible[Slot.Id]=true;
        for(int32 Id=0;Id<Total;++Id)
        {
            const double D=FVector::DistSquared(Eye,Sample(Id,Time).Position);
            if(D<FMath::Square(14500.))Picks.Add({Visible[Id]?D*.8:D,Id});
        }
        Picks.Sort([](const FPick& A,const FPick& B){return A.D==B.D?A.Id<B.Id:A.D<B.D;});
        bool Wanted[Total]={};
        const int32 Count=FMath::Min<int32>(Capacity,Picks.Num());
        for(int32 I=0;I<Count;++I)Wanted[Picks[I].Id]=true;
        for(auto& Slot:Slots)if(Slot.Id>=0&&!Wanted[Slot.Id])
        {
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
            const int32 Id=Picks[I].Id;
            if(Visible[Id])continue;
            auto* Mesh=Cast<USkeletalMesh>(Costumes[Id%2].Mesh.ResolveObject());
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
            Slot->Tier=INDEX_NONE;
            Body->SetRelativeScale3D(FVector(.94+.012*((Id*7)%11)));
            Body->SetVisibility(true);
            Body->SetComponentTickEnabled(true);
            // Spread creation and wardrobe changes over multiple frames.
            if(++Added>=2){Refresh=0;break;}
        }
        bActive=true;
    }

    void Update(AVoyagerHollow* Owner,const FVector& Eye,double Time,float Delta)
    {
        if(!Assets||!Assets->HasLoadCompleted())return;
        Refresh-=Delta;
        if(Refresh<=0)
        {
            Refresh=.27f;
            Select(Owner,Eye,Time);
        }
        for(auto& Slot:Slots)
        {
            auto* Body=Slot.Body.Get();
            if(!Body||Slot.Id<0)continue;
            const auto Pose=Sample(Slot.Id,Time);
            const double D=FVector::DistSquared(Eye,Pose.Position);
            const int32 Tier=D<FMath::Square(2800.)?0:D<FMath::Square(6500.)?1:2;
            if(Tier!=Slot.Tier)
            {
                Slot.Tier=Tier;
                Body->SetCastShadow(Tier==0);
                Body->SetComponentTickInterval(Tier==0?0.f:Tier==1?.0667f:.15f);
            }
            Body->SetRelativeLocationAndRotation(Pose.Position,FRotator(0,Pose.Heading-90.,0));
            auto* Asset=Cast<UAnimationAsset>(Costumes[Slot.Id%2].Clips[Pose.Clip].ResolveObject());
            auto* Node=Body->GetSingleNodeInstance();
            if(!Node||!Asset)continue;
            if(Node->GetAnimationAsset()!=Asset)Node->SetAnimationAsset(Asset,true,0.f);
            Node->SetPlaying(false);
            const double Length=FMath::Max(.01,double(Node->GetLength()));
            const double Phase=Slot.Id*.61803399;
            const double Cycle=Pose.Clip==Walk?Pose.Distance/(124.*Body->GetRelativeScale3D().Z):
                Time*(.89+.016*(Slot.Id%15))/Length;
            Node->SetPosition(float(FMath::Fmod(Cycle+Phase,1.)*Length),false);
        }
    }
};

void AVoyagerHollow::UpdateFolk(float Delta,const FVector& LocalViewer)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    if(LocalViewer.SizeSquared()>FMath::Square(72000.)||FMath::Abs(LocalViewer.Z)>23000.)
    {
        if(Folk)Folk->Hide();
        return;
    }
    if(!Folk)Folk=MakeShared<FHollowFolk>();
    const auto* State=GetWorld()->GetGameState();
    const double Time=State?State->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
    Folk->Update(this,LocalViewer,Time,Delta);
}
