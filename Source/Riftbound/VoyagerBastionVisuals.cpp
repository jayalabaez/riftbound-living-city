#include "VoyagerBastionVisuals.h"
#include "VoyagerHumanMesh.h"
#include "VoyagerGuardKit.h"
#include "VoyagerArsenal.h"
#include "VoyagerItems.h"
#include "VoyagerBastion.h"
#include "VoyagerAirframe.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace BastionArt
{
    using namespace VoyagerDeck::Geometry;
    enum EPose { Rest, Jog, Ready, Fall };

    // Use the same panel UVs and hard-edge normals as the fleet. Each
    // articulated assembly is one mesh, irrespective of its number of ribs.
    struct FKit
    {
        AActor* Owner;
        UMaterialInstanceDynamic* Skin[Count]{};
        explicit FKit(AActor* Host,int32 Slot) : Owner(Host)
        {
            auto Coat=[&](EFinish Kind,const TCHAR* Name,FLinearColor Color)
            {
                const FString Path=FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Name,Name);
                if(auto* Source=LoadObject<UMaterialInterface>(nullptr,*Path))
                {
                    auto* M=UMaterialInstanceDynamic::Create(Source,Host);
                    M->SetVectorParameterValue(TEXT("Tint"),Color);
                    if(Kind==Amber)M->SetScalarParameterValue(TEXT("Glow"),2.f);
                    Skin[Kind]=M;
                }
            };
            Coat(Charcoal,TEXT("DarkPanels"),{.038f,.046f,.055f});
            Coat(Alloy,TEXT("BrushedMetal"),{.28f,.32f,.36f});
            Coat(Teal,TEXT("Livery"),Slot%2?FLinearColor(.85f,.108f,.018f):FLinearColor(.73f,.063f,.014f));
            Coat(Amber,TEXT("Instrument"),{1.f,.14f,.018f});
        }

        UProceduralMeshComponent* Mount(FBuilder& B,USceneComponent* Parent,float Distance,
                                         FTransform Local=FTransform::Identity,FName Socket=NAME_None)const
        {
            auto* M=NewObject<UProceduralMeshComponent>(Owner);
            Owner->AddInstanceComponent(M);
            M->SetupAttachment(Parent,Socket);
            M->SetRelativeTransform(Local);
            M->SetGenerateOverlapEvents(false);
            M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            M->SetCanEverAffectNavigation(false);
            M->SetCullDistance(Distance);
            for(int32 I=0;I<Count;++I)
            {
                auto& P=B.Parts[I];
                if(P.V.IsEmpty())continue;
                M->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
                if(Skin[I])M->SetMaterial(I,Skin[I]);
            }
            M->RegisterComponent();
            return M;
        }
    };

    // A pair of horizontal ellipses. Changing the radii and centre between
    // sections forms armoured bevels, a swept helmet or a tapered foundation.
    void Band(FBuilder& B,EFinish Material,FVector Origin,double Height,FVector2D Bottom,
              FVector2D Top,int32 Sides=12,double Sweep=0.)
    {
        const FVector Upper=Origin+FVector(Sweep,0,Height);
        for(int32 I=0;I<Sides;++I)
        {
            auto Rim=[Sides](int32 J,FVector2D Size)
            {
                const double A=UE_TWO_PI*(J-.5)/Sides;
                return FVector(Size.X*FMath::Cos(A),Size.Y*FMath::Sin(A),0);
            };
            const FVector A=Rim(I,Bottom),C=Rim(I+1,Bottom);
            B.Face(Material,Origin+A,Origin+C,Upper+Rim(I+1,Top),Upper+Rim(I,Top),A+C);
        }
    }
    void Drum(FBuilder& B,EFinish Material,double Base,double Height,double Start,double End)
    {
        Band(B,Material,{0,0,Base},Height,{Start,Start},{End,End},16);
    }

    void Battery(FBuilder& Base,FBuilder& Mast,FBuilder& Gun,int32 Slot)
    {
        // Ground anchors, recessed ribs, warning lights and split armour.
        // Batch all barriers with the wreck that remains after a kill.
        for(int32 I=0;Slot!=12&&I<AVoyagerBastion::BarrierCount;++I)
        {
            const FQuat R=AVoyagerBastion::BarrierFacing(I).Quaternion();
            const double H=AVoyagerBastion::BarrierHeight(I);
            auto Plate=[&](EFinish Finish,double X,double Y,double Z,FVector Size)
            {
                Base.Block(Finish,R.RotateVector({AVoyagerBastion::BarrierDistance(I)+X,Y,Z}),Size,R);
            };
            Plate(Charcoal,0,0,H*.5-5.,{82,470,H+4});
            Plate(Alloy,0,0,12,{114,492,28});
            Plate(Charcoal,0,0,H-5,{105,490,10});
            for(double Side:{-1.,1.})
            {
                Plate(Alloy,0,Side*231.,H*.5,{104,27,H});
                Plate(Teal,0,Side*231.,H-24.,{108,30,24});
                for(int32 J=-1;J<=1;++J)
                {
                    Plate(Alloy,Side*44.,141.*J,H*.5+4.,{9,131,H-54.});
                    Plate(Teal,Side*49.,141.*J,H-23.,{4,131,10});
                    Plate(Charcoal,Side*50.,141.*J,38.,{6,75,10});
                }
                Plate(Amber,Side*54.,0,H-10.,{3,92,4});
            }
        }
        if(Slot==12)Drum(Base,Charcoal,-650,702,705,650);
        else Drum(Base,Charcoal,-170,222,650,650);
        Drum(Base,Alloy,52,92,650,490);
        Drum(Base,Charcoal,144,173,490,368);
        Drum(Base,Charcoal,317,8,368,0);
        for(int32 I=0;I<8;++I)
        {
            const FQuat Turn(FVector::UpVector,UE_TWO_PI*I/8.);
            const FVector Foot=Turn.GetAxisX();
            Base.Beam(Charcoal,Foot*598.+FVector(0,0,31),Foot*343.+FVector(0,0,319),108,120);
            Base.Block(Teal,Foot*611.+FVector(0,0,71),{66,118,99},Turn);
            // Torn spars protrude from the plinth after the upper mast is lost.
            Base.Beam(Alloy,Foot*214.+FVector(0,0,283),Foot*236.+FVector(0,0,384.+(I*19)%103),49,46);
        }
        Drum(Mast,Alloy,288,265,378,308);
        Drum(Mast,Charcoal,553,1410,308,242);
        Drum(Mast,Alloy,1963,186,242,401);
        Drum(Mast,Teal,2149,69,401,394);
        Drum(Mast,Charcoal,2218,172,394,340);
        Drum(Mast,Amber,2390,42,340,340);
        Drum(Mast,Alloy,2432,146,340,222);
        Drum(Mast,Charcoal,2578,28,222,0);
        for(int32 I=0;I<8;++I)
        {
            const FQuat R(FVector::UpVector,UE_TWO_PI*I/8.);
            const FVector X=R.GetAxisX();
            Mast.Beam(Alloy,X*358.+FVector(0,0,294),X*274.+FVector(0,0,1104),118,76);
            Mast.Beam(I%2?Charcoal:Teal,X*274.+FVector(0,0,1102),X*251.+FVector(0,0,1870),116,61);
            Mast.Beam(Charcoal,X*242.+FVector(0,0,1768),X*400.+FVector(0,0,2168),141,99);
            Mast.Block(Amber,X*392.+FVector(0,0,2254),{16,162,31},R);
            for(int32 J=0;J<=Slot%3;++J)
                Mast.Block(Amber,X*(307.-J*4.)+FVector(0,0,707.+J*66.),{28,201,27},R);
        }
        for(int32 I=0;I<5;++I)
        {
            const double Height=1860.+I*48.,Radius=320.+I*15.;
            Drum(Mast,Charcoal,Height,13,232,Radius);
            Drum(Mast,Alloy,Height+13,12,Radius,232);
        }
        Gun.Block(Charcoal,{0,0,0},{376,392,296});
        Gun.Block(Teal,{-22,0,142},{330,294,51});
        Gun.Block(Amber,{191,0,42},{16,207,47});
        for(double Sign:{-1.,1.})
        {
            const double Y=Sign*212.;
            Gun.Block(Alloy,{-55,Y,0},{442,137,232});
            Gun.Block(Teal,{-69,Y+Sign*66.,15},{396,31,157});
            Gun.Ring(Charcoal,{130,Y,0},625,84,42,16);
            for(int32 I=0;I<5;++I)
            {
                const double X=187.+I*69.,Radius=95.-I*5.;
                Gun.Ring(Alloy,{X,Y,0},37,Radius,Radius-20,16);
                Gun.Ring(Amber,{X+37,Y,0},14,Radius-19,Radius-20,16);
            }
            Gun.Ring(Alloy,{668,Y,0},89,60,69,16);
            Gun.Ring(Teal,{757,Y,0},48,69,63,16);
            Gun.Ring(Amber,{805,Y,0},2,63,39,16);
            Gun.Ring(Charcoal,{807,Y,0},-79,39,38,16,true);
            Gun.Ring(Amber,{728,Y,0},1,39,0,16);
            Gun.Beam(Alloy,{-160,Y,50},{-288,Y,223},48,57);
            Gun.Block(Amber,{-290,Y,221},{62,52,44});
        }
    }

    void PatrolKit(FBuilder& Vest,FBuilder& Helm,int32 Slot)
    {
        Band(Vest,Charcoal,{0,0,99},35,{15,17},{17,23},10);
        Band(Vest,Charcoal,{0,0,134},11,{17,23},{10,16},10);
        Band(Vest,Teal,{0,0,119},6,{17,21},{18,22},10);
        Vest.Block(Alloy,{15.7,0,131},{4,21,16});
        Vest.Block(Teal,{18,0,131},{2,19,13});
        Vest.Block(Amber,{19,0,131},{1.5,13,2});
        for(double S:{-1.,1.})
        {
            Vest.Beam(Charcoal,{-12,S*12.,134},{0,S*12.,149},8,6);
            Vest.Beam(Teal,{0,S*12.,149},{13,S*12.,133},7,5);
            Vest.Block(Teal,{13,S*11.,104},{9,9,13});
            Vest.Block(Alloy,{18,S*11.,106},{1.5,9,2});
        }
        // Vented rebreather and faceplate on the head, independent of the
        // chest lean. Eye height for CitizenGuard in its bind pose is 167 cm.
        Band(Helm,Charcoal,{4,0,154},11,{11,9},{14,12},12);
        Band(Helm,Alloy,{4,0,165},8,{14,12},{14,12},12);
        Band(Helm,Teal,{4,0,173},6,{15,13},{11,10},12,-2.);
        Band(Helm,Charcoal,{2,0,179},3,{11,10},{0,0});
        Helm.Block(Charcoal,{17,0,168},{4,17,7});
        Helm.Block(Amber,{19,0,168},{1.5,15,2});
        for(double S:{-1.,1.})
        {
            Helm.Block(Charcoal,{1,11.5*S,165},{10,4,14});
            Helm.Block(Teal,{2,13.5*S,165},{6,1,9});
            Helm.Beam(Alloy,{10,8*S,157},{16,4*S,162},4,4);
        }
        if(Slot%2)Helm.Beam(Charcoal,{-2,12,170},{-5,12,188},1,1);
    }

    void Firearm(FBuilder& Rifle,EVoyagerItem Kind)
    {
        // The grip and forward handguard meet the authored Aim pose at
        // (44,13,123) and (52,13,128.5), in the actor's local frame.
        Rifle.Block(Charcoal,{16,0,-10},{6,4,15},FRotator(-12,0,0).Quaternion());
        if(Kind==EVoyagerItem::Pistol)
        {
            Rifle.Block(Alloy,{22,0,.5},{23,4,5});
            Rifle.Block(Charcoal,{22,0,-3},{20,4.6,3.5});
            Rifle.Block(Teal,{14,0,-17},{7,5,2.5});
            Rifle.Block(Charcoal,{14,0,3.6},{4,3.5,1.5});
            Rifle.Block(Amber,{31,0,3.6},{2,1.2,1.4});
            Rifle.Beam(Alloy,{19,0,-10},{25,0,-10},1,1);
            Rifle.Beam(Alloy,{25,0,-10},{26,0,-4},1,1);
            for(double S:{-1.,1.})for(int32 I=0;I<5;++I)
                Rifle.Block(Charcoal,{13.+I*1.2,S*2.,.5},{.6,.5,3},FRotator(-15,0,0).Quaternion());
            Rifle.Ring(Charcoal,{33,0,.3},5,1.9,1.8,10);
            Rifle.Ring(Alloy,{38,0,.3},.1,1.8,.95,10);
            Rifle.Ring(Amber,{38,0,.3},.1,.95,0,10);
            return;
        }
        Rifle.Block(Charcoal,{11,0,0},{32,6,9});
        Rifle.Block(Alloy,{-13,0,-2},{18,5,8});
        Rifle.Block(Charcoal,{-21,0,-2},{4,6,12});
        Rifle.Block(Teal,{22,0,0},{10,7,8});
        if(Kind==EVoyagerItem::Shotgun)
        {
            // A shrouded twin tube under a vented rib, with a fluted pump.
            for(double H:{-3.,2.})
            {
                Rifle.Ring(Alloy,{26,0,H},43,2.4,2.25,10);
                Rifle.Ring(Charcoal,{64,0,H},6,2.75,2.7,10);
                Rifle.Ring(Alloy,{70,0,H},.1,2.7,1.65,10);
                Rifle.Ring(H>0?Amber:Charcoal,{70,0,H},.1,1.65,0,10);
            }
            Rifle.Block(Charcoal,{47,0,5},{42,2,1.4});
            Rifle.Block(Amber,{66,0,6},{2,1,1});
            Rifle.Ring(Charcoal,{24,0,-3},18,4.3,4.,10);
            for(int32 I=0;I<7;++I)Rifle.Ring(Alloy,{26.+2.2*I,0,-3},.8,4.4,4.4,10);
            for(int32 I=0;I<4;++I)
                Rifle.Block(Teal,{3.+I*3.6,-3.5,0},{2.4,2.4,7},FRotator(-15,0,0).Quaternion());
            return;
        }
        if(Kind==EVoyagerItem::Sniper)
        {
            Rifle.Block(Alloy,{39,0,1},{30,6,7});
            Rifle.Block(Charcoal,{44,0,4.6},{42,2.8,1.3});
            Rifle.Block(Charcoal,{8,0,-8},{10,5,12},FRotator(-12,0,0).Quaternion());
            Rifle.Block(Charcoal,{-12,0,3},{16,6,4});
            for(double X:{10.,22.})Rifle.Block(Alloy,{X,0,7},{3,4,6});
            Rifle.Ring(Charcoal,{-2,0,11},31,3.2,3.2,12);
            Rifle.Ring(Alloy,{27,0,11},6,3.3,5,12);
            Rifle.Ring(Charcoal,{33,0,11},7,5,5,12);
            Rifle.Ring(Alloy,{40,0,11},.05,5,3.9,12);
            Rifle.Ring(Teal,{40,0,11},.05,3.9,0,12);
            Rifle.Ring(Alloy,{-2,0,11},-.1,3.2,0,12);
            Rifle.Ring(Charcoal,{53,0,1},33,1.95,1.45,10);
            Rifle.Ring(Alloy,{79,0,1},12,2.6,2.6,10);
            Rifle.Ring(Charcoal,{91,0,1},.05,2.6,1.4,10);
            Rifle.Ring(Amber,{91,0,1},.05,1.4,0,10);
            for(double S:{-1.,1.})
            {
                Rifle.Beam(Charcoal,{47,S*3.,0},{64,S*4.,-4},1.8,1.8);
                for(int32 I=0;I<6;++I)Rifle.Block(Charcoal,{30.+I*3.,S*3.,1},{2,.4,3});
            }
            return;
        }
        // Keep the same hand anchors but carry the first-person silhouette
        // through to the physical drop. All ribs share the existing sections.
        Rifle.Block(Charcoal,{9,0,5.5},{13,4,3});
        Rifle.Ring(Alloy,{26,0,1},15,3.7,3.3,10);
        Rifle.Beam(Charcoal,{28,0,-1},{24,0,-10},4.2,4.3);
        Rifle.Block(Charcoal,{25,0,4.4},{29,2.9,1.1});
        for(int32 I=0;I<8;++I)
            Rifle.Block(Alloy,{16.+I*2.8,0,5.1},{1.1,3.6,.55});
        for(double S:{-1.,1.})
        {
            Rifle.Beam(Alloy,{-3,S*2.,2},{-19,S*2.,1},1.2,1.2);
            Rifle.Block(Alloy,{8.,S*3.05,.25},{12,.35,4.7});
            Rifle.Block(Charcoal,{10.,S*3.27,1.1},{5,.24,1.2});
            for(int32 I=0;I<5;++I)
                Rifle.Block(Charcoal,{28.+I*2.36,S*3.27,1.},{1,.57,2.44},FRotator(-23,0,0).Quaternion());
        }
        Rifle.Ring(Alloy,{41,0,1},9.4,1.6,1.44,10);
        for(int32 I=0;I<4;++I)Rifle.Ring(Charcoal,{42.+I*1.27,0,1},.66,1.99,1.97,10);
        Rifle.Ring(Teal,{48.7,0,1},.9,1.53,1.53,10);
        Rifle.Ring(Charcoal,{50,0,1},8.,2.29,2.06,10);
        Rifle.Ring(Alloy,{58,0,1},.01,2.06,1.37,10);
        Rifle.Ring(Amber,{58,0,1},.01,1.37,0.,10);
    }

    FTransform BindSpace(const USkeletalMeshComponent* Mesh,FName Name)
    {
        const auto& Bones=Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
        FTransform Bind=FTransform::Identity;
        for(int32 I=Bones.FindBoneIndex(Name);I!=INDEX_NONE;I=Bones.GetParentIndex(I))
            Bind=Bind*Bones.GetRefBonePose()[I];
        return Mesh->GetRelativeTransform().Inverse()*Bind.Inverse();
    }

    UProceduralMeshComponent* Arm(const FKit& Kit,UVoyagerHumanMesh* Mesh,FName Role)
    {
        const EVoyagerItem Kind=VoyagerArsenal::Weapon(Kit.Owner);
        FBuilder Rifle;
        Firearm(Rifle,Kind);
        const FName Spine(TEXT("spine02"));
        const auto Bind=BindSpace(Mesh,Spine);
        auto* Gun=Kit.Mount(Rifle,Mesh,46000.f,Bind,Spine);
        Gun->ComponentTags.Add(TEXT("VoyagerWeapon"));
        if(!Role.IsNone())Gun->ComponentTags.Add(Role);
        Mesh->BindWeapon(Gun,Bind,uint8(Kind));
        return Gun;
    }
}

USceneComponent* VoyagerGuardKit::Build(USkeletalMeshComponent* Body,FName Role)
{
    if(auto* Mesh=Cast<UVoyagerHumanMesh>(Body))
        return BastionArt::Arm(BastionArt::FKit(Mesh->GetOwner(),0),Mesh,Role);
    return nullptr;
}

void VoyagerGuardKit::Present(USkeletalMeshComponent* Body)
{
    if(auto* Mesh=Cast<UVoyagerHumanMesh>(Body))Mesh->PresentWeapon();
}

void VoyagerGuardKit::Reskin(USceneComponent* Gun,EVoyagerItem Kind)
{
    // A replicated loadout may arrive after BeginPlay. Reuse the same mesh,
    // materials and drop handle, replacing geometry only on an actual change.
    using namespace VoyagerDeck::Geometry;
    auto* Model=CastChecked<UProceduralMeshComponent>(Gun);
    FBuilder Rifle;
    BastionArt::Firearm(Rifle,Kind);
    for(int32 I=0;I<Count;++I)
    {
        auto& P=Rifle.Parts[I];
        if(!P.V.IsEmpty())Model->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
    }
}

void FVoyagerBastionVisuals::Build(AActor* Owner,bool Tower,int32 Slot)
{
    using namespace BastionArt;
    if(!Owner||Owner->GetNetMode()==NM_DedicatedServer||Column.IsValid()||Body.IsValid())return;
    FKit Kit(Owner,Slot);
    Light=Kit.Skin[Amber];
    Pulse=Slot*.93f;
    auto* Root=Owner->GetRootComponent();
    if(Tower)
    {
        FBuilder Base,Mast,Gun;
        Battery(Base,Mast,Gun,Slot);
        Kit.Mount(Base,Root,330000.f);
        Column=Kit.Mount(Mast,Root,330000.f);
        Turret=Kit.Mount(Gun,Root,330000.f,FTransform(FRotator(17,0,0),FVector(0,0,2700)));
        return;
    }
    auto* Model=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuard.CitizenGuard"));
    if(!Model){UE_LOG(LogTemp,Error,TEXT("Bastion patrol is missing CitizenGuard"));return;}
    auto* Mesh=NewObject<UVoyagerHumanMesh>(Owner);
    Owner->AddInstanceComponent(Mesh);
    Mesh->SetupAttachment(Root);
    Mesh->SetRelativeRotation(FRotator(0,-90,0));
    Mesh->SetSkeletalMeshAsset(Model);
    Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetCullDistance(46000.f);
    Mesh->bEnableUpdateRateOptimizations=true;
    Mesh->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
    for(int32 I=0;I<Mesh->GetNumMaterials();++I)
    {
        auto* M=Mesh->GetMaterial(I);
        if(M&&M->GetName().EndsWith(TEXT("_Cloth")))
            if(auto* Cloth=Mesh->CreateDynamicMaterialInstance(I))
                Cloth->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.37f,.38f,.39f));
    }
    Mesh->RegisterComponent();
    Mesh->AddTickPrerequisiteActor(Owner);
    Body=Mesh;
    const TCHAR* Names[]={TEXT("Idle"),TEXT("Run"),TEXT("Aim"),TEXT("Death")};
    for(int32 I=0;I<4;++I)
    {
        const FString Path=FString::Printf(TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuardA_CitizenGuard_%s.CitizenGuardA_CitizenGuard_%s"),Names[I],Names[I]);
        Clips[I].Reset(LoadObject<UAnimationAsset>(nullptr,*Path));
    }
    FBuilder Vest,Helm;
    PatrolKit(Vest,Helm,Slot);
    const FName Spine(TEXT("spine02")),Head(TEXT("head"));
    Kit.Mount(Vest,Mesh,46000.f,BindSpace(Mesh,Spine),Spine);
    Kit.Mount(Helm,Mesh,46000.f,BindSpace(Mesh,Head),Head);
    Weapon=Arm(Kit,Mesh,NAME_None);
    Present(0.f,false,false,false,FVector::ZeroVector);
}

FVector FVoyagerBastionVisuals::Muzzle(FVector Fallback) const
{
    // The tracer starts at the rendered barrel. Gameplay traces use the
    // authority's stable eye line and do not depend on animation updates.
    const auto* Gun=Weapon.Get();
    if(!Gun||Gun->GetAttachParent()!=Body.Get()||Gun->ComponentHasTag(TEXT("VoyagerSlung")))return Fallback;
    FVector Tip(58,0,1);
    switch(VoyagerArsenal::Weapon(Gun->GetOwner()))
    {
        case EVoyagerItem::Shotgun:Tip={70,0,2};break;
        case EVoyagerItem::Sniper:Tip={91,0,1};break;
        case EVoyagerItem::Pistol:Tip={38,0,.3};break;
        default:break;
    }
    return Gun->GetComponentTransform().TransformPosition(Tip);
}

void FVoyagerBastionVisuals::Present(float DeltaSeconds,bool Dead,bool Moving,bool Charging,const FVector& AimWorld)
{
    using namespace BastionArt;
    if(Dead&&WasDead)return;
    if(auto* Head=Turret.Get())
    {
        if(Dead!=WasDead)
        {
            Head->SetVisibility(!Dead);
            if(Column.IsValid())Column->SetVisibility(!Dead);
        }
        if(Charging&&!Dead&&!AimWorld.Equals(Head->GetComponentLocation(),1.))
        {
            const FVector Aim=AimWorld-Head->GetComponentLocation();
            const FQuat Target=FRotationMatrix::MakeFromXZ(Aim,Head->GetOwner()->GetActorUpVector()).ToQuat();
            Head->SetWorldRotation(FQuat::Slerp(Head->GetComponentQuat(),Target,1.-FMath::Exp(-14.*DeltaSeconds)).GetNormalized());
        }
    }
    else if(auto* Mesh=Body.Get())
    {
        VoyagerGuardKit::Present(Mesh);
        const int32 Pose=Dead?Fall:Moving?Jog:VoyagerArsenal::Ready(Mesh->GetOwner())?Ready:Rest;
        if(Pose!=LastPose)
        {
            if(!Mesh->ComponentHasTag(TEXT("VoyagerRagdoll")))
            if(auto* Clip=Cast<UAnimationAsset>(Clips[Pose].Get()))
            {
                Mesh->PlayAnimation(Clip,!Dead);
                if((Pose==Rest||Pose==Jog)&&Clip->GetPlayLength()>.01f)
                    Mesh->SetPosition(FMath::Fmod(Pulse,Clip->GetPlayLength()),false);
            }
            if(Dead&&Weapon.IsValid()&&!Weapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon")))
                Weapon->SetVisibility(false);
            LastPose=Pose;
        }
    }
    if(Light.IsValid()&&(Charging||WasCharging||Dead!=WasDead))
    {
        Pulse+=DeltaSeconds;
        Light->SetScalarParameterValue(TEXT("Glow"),Dead?0.f:Charging?8.f+4.f*FMath::Sin(Pulse*24.f):2.f);
        if(Charging!=WasCharging)
            Light->SetVectorParameterValue(TEXT("Tint"),Charging?FLinearColor(1,.42f,.07f):FLinearColor(1,.14f,.018f));
    }
    WasDead=Dead;
    WasCharging=Charging;
}
