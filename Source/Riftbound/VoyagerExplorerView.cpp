#include "VoyagerExplorerView.h"
#include "VoyagerCharacter.h"
#include "VoyagerGuardKit.h"
#include "VoyagerArsenal.h"
#include "VoyagerAirframe.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/CapsuleComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace VoyagerExplorer
{
    using namespace VoyagerDeck::Geometry;
    enum EClip {Idle,Walk,Run,Aim};

    // All coordinates are centimetres relative to the soles of the suit.
    // Rows of elliptical sections are bevelled around the oxygen tanks,
    // helmet, collar and jet bells. The visor shares the helmet silhouette.
    struct FRow
    {
        FVector Center;
        double X,Y;
    };

    void Shell(FBuilder& B,EFinish Finish,FRow A,FRow C,bool Glass=false)
    {
        constexpr int32 Steps=24;
        const double Slope=(A.X-C.X)/FMath::Max(.01,FMath::Abs(C.Center.Z-A.Center.Z));
        for(int32 I=0;I<Steps;++I)
        {
            const double U=UE_TWO_PI*I/Steps,V=UE_TWO_PI*(I+1)/Steps;
            const auto Point=[](const FRow& R,double T)
            {return R.Center+FVector(R.X*FMath::Cos(T),R.Y*FMath::Sin(T),0);};
            const FVector N0=FVector(FMath::Cos(U),FMath::Sin(U),Slope).GetSafeNormal();
            const FVector N1=FVector(FMath::Cos(V),FMath::Sin(V),Slope).GetSafeNormal();
            const bool Shield=Glass&&(I<5||I>=Steps-5);
            B.SmoothFace(Shield?Window:Finish,Point(A,U),Point(A,V),Point(C,V),Point(C,U),N0,N1,N1,N0);
        }
    }

    void Helmet(FBuilder& B)
    {
        const FRow Jaw={{4,0,149},10,10},Seal={{5,0,152},13,12},Chin={{6,0,156},15,13};
        const FRow Sill={{6,0,158},15.7,13.6},Eye={{5,0,168},17,14.9},Brow={{4,0,174},16.6,14.4};
        const FRow Lip={{4,0,175},17.1,14.8},Crown={{3,0,180},13,12},Top={{2,0,183},7.6,7.2};
        Shell(B,Charcoal,Jaw,Seal);
        Shell(B,Ivory,Seal,Chin);
        Shell(B,Charcoal,Chin,Sill);
        Shell(B,Ivory,Sill,Eye,true);
        Shell(B,Ivory,Eye,Brow,true);
        Shell(B,Charcoal,Brow,Lip);
        Shell(B,Ivory,Lip,Crown);
        Shell(B,Ivory,Crown,Top);
        Shell(B,Ivory,Top,{{2,0,184.5},0,0});
        B.Block(Charcoal,{-10.4,0,165},{5,14,9});
        B.Block(Alloy,{-13.,0,165},{1.35,12,6});
        B.Block(Ice,{-13.74,0,166},{.34,8.5,.52});
        for(double S:{-1.,1.})
        {
            const auto Tilt=FRotator(8,0,0).Quaternion();
            B.Block(Charcoal,{.1,S*14.,165},{9,3,13},Tilt);
            B.Block(Alloy,{.1,S*15.6,165},{6.7,1.28,10.8},Tilt);
            B.Block(Teal,{.1,S*16.31,165},{2.7,.28,7.9},Tilt);
            B.Beam(Charcoal,{17.,S*5.,154},{5.,S*13.,161},2.3,2.3);
            B.Beam(Teal,{-8.,S*4.,179.7},{.2,S*4.,183.45},2.1,.5);
            B.Beam(Teal,{.2,S*4.,183.45},{9.,S*4.,182.14},2.1,.5);
            B.Block(Ice,{17.65,S*5.,154.9},{.7,2.8,.94});
        }
        for(int32 I=0;I<4;++I)B.Block(Charcoal,{-13.7,I*2.19-3.28,163.83},{.7,.89,1.65});
    }

    void Harness(FBuilder& B,FBuilder& Plume)
    {
        // Collar, chest yoke and curved restraint webbing. A dark gasket
        // sits between the two ceramic pieces at the base of the helmet.
        Shell(B,Charcoal,{{0,0,101},15.,17.},{{0,0,133},17.,21.});
        Shell(B,Ivory,{{0,0,132},17.1,21.2},{{0,0,140},14.,20.});
        Shell(B,Charcoal,{{0,0,140},14.,20.},{{2,0,147},11.5,13.});
        Shell(B,Alloy,{{2,0,147},12.,13.5},{{2,0,151},12.,13.5});
        B.Block(Ivory,{16.4,0,124},{3.,19.,17.});
        B.Block(Charcoal,{18.,0,126},{1.3,11.,6.1});
        B.Block(Ice,{18.71,0,127},{.28,8.6,.85});
        // The waist seal sits below the tanks with cargo latches at each hip.
        Shell(B,Charcoal,{{0,0,91},15.2,19.4},{{0,0,100},15.9,20.});
        Shell(B,Alloy,{{0,0,97},16.,20.2},{{0,0,99},16.,20.3});
        B.Block(Alloy,{-15.5,0,95},{2.2,10.,6.});
        B.Block(Teal,{-16.68,0,95},{.4,6.,2.1});
        for(double Side:{-1.,1.})
        {
            B.Block(Charcoal,{-6.,Side*18.3,93.},{14.,6.8,12.});
            B.Block(Ivory,{-6.,Side*18.3,97.},{14.4,7.2,3.});
            B.Block(Alloy,{-13.2,Side*18.3,94.},{.95,3.1,6.});
            B.Block(Teal,{-13.75,Side*18.3,94.},{.3,2.6,1.85});
        }
        // The central avionics spine has a recessed status window, vent
        // louvers, grab bars, an access latch and a pair of locking bands.
        B.Block(Charcoal,{-17.,0,122},{12.,36.,43.});
        B.Block(Ivory,{-23.,0,124},{10.,24.,42.});
        B.Block(Alloy,{-27.9,0,124},{1.6,18.,35.});
        B.Block(Charcoal,{-28.9,0,126},{1.,16.,26.});
        B.Block(Ice,{-29.48,0,136},{.28,10.8,1.1});
        B.Block(Teal,{-29.3,0,115.3},{.64,13.6,2.8});
        B.Block(Alloy,{-30.1,0,115.3},{1.4,5.,3.9});
        for(int32 I=0;I<6;++I)
            B.Block(Alloy,{-29.5,0,132.-I*2.21},{1.1,12.8,1.08},FRotator(-22,0,0).Quaternion());
        for(double S:{-1.,1.})
        {
            const double Y=S*16.3;
            B.Beam(Charcoal,{-12,S*12.,138},{1.,S*12.,147},5.6,4.);
            B.Beam(Teal,{1.,S*12.,147},{13.,S*12.,133},5.5,3.5);
            B.Beam(Alloy,{13.,S*12.,133},{14.,S*10.,107},4.5,2.8);
            B.Block(Teal,{13.,S*10.,111},{5.,7.,8.});
            B.Block(Charcoal,{15.56,S*10.,111},{.32,4.87,4.6});
            B.Beam(Alloy,{-22.,S*10.,139},{-22.,S*10.,148},1.7,1.7);
            B.Beam(Alloy,{-22.,S*10.,148},{-22.,0.,148},1.7,1.7);
            B.Beam(Charcoal,{-27.,S*10.3,139},{-27.,S*10.3,108},2.4,1.3);
            B.Beam(Teal,{-29.08,S*10.,137},{-29.08,S*10.,123},1.17,.43);
            for(double H:{110.,140.})
                B.Block(Alloy,{-28.5,S*10.,H},{1.8,3.,1.83});
            const auto Tank=[Y](double Height,double R)->FRow{return {{-20.6,Y,Height},R,R};};
            Shell(B,Charcoal,Tank(99,6.),Tank(106,4.35));
            Shell(B,Alloy,Tank(106,4.35),Tank(109,6.));
            Shell(B,Ivory,Tank(109,6.),Tank(136,6.));
            Shell(B,Alloy,Tank(136,6.),Tank(140,4.7));
            Shell(B,Charcoal,Tank(140,4.7),Tank(142,0.));
            for(double H:{110.,131.})
            {
                Shell(B,Charcoal,Tank(H,6.24),Tank(H+4.,6.24));
                Shell(B,Teal,Tank(H+1.,6.33),Tank(H+3.,6.33));
            }
            Shell(B,Ice,Tank(98.86,4.67),Tank(99.,6.));
            Shell(B,Charcoal,Tank(98.8,0.),Tank(98.86,4.67));
            Shell(Plume,Ice,Tank(56,.1),Tank(99,4.62));
        }
    }

    struct FKit
    {
        AVoyagerCharacter* Owner;
        UMaterialInstanceDynamic* Finish[Count]{};
        explicit FKit(AVoyagerCharacter* InOwner):Owner(InOwner)
        {
            auto Paint=[&](EFinish Kind,const TCHAR* Base,FLinearColor Color)
            {
                const FString Path=FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Base,Base);
                auto* Parent=LoadObject<UMaterialInterface>(nullptr,*Path);
                if(!Parent)return;
                auto* Material=UMaterialInstanceDynamic::Create(Parent,Owner);
                Material->SetVectorParameterValue(TEXT("Tint"),Color);
                if(Kind==Ice)Material->SetScalarParameterValue(TEXT("Glow"),2.4f);
                Finish[Kind]=Material;
            };
            Paint(Ivory,TEXT("HullPaint"),{.7f,.73f,.68f});
            Paint(Teal,TEXT("Livery"),{.91f,.229f,.047f});
            Paint(Alloy,TEXT("BrushedMetal"),{.28f,.33f,.35f});
            Paint(Charcoal,TEXT("DarkPanels"),{.046f,.062f,.078f});
            Paint(Ice,TEXT("Instrument"),{.086f,.76f,.98f});
            Paint(Window,TEXT("BrushedMetal"),{.045f,.148f,.19f});
        }

        UProceduralMeshComponent* Attach(FName Tag,FName Bone,FBuilder& Shape) const
        {
            auto* Body=Owner->GetMesh();
            const auto& Skeleton=Body->GetSkeletalMeshAsset()->GetRefSkeleton();
            FTransform Bind=FTransform::Identity;
            for(int32 I=Skeleton.FindBoneIndex(Bone);I!=INDEX_NONE;I=Skeleton.GetParentIndex(I))
                Bind=Bind*Skeleton.GetRefBonePose()[I];
            auto* Part=NewObject<UProceduralMeshComponent>(Owner,NAME_None,RF_Transient);
            Owner->AddInstanceComponent(Part);
            Part->ComponentTags.Add(Tag);
            Part->SetupAttachment(Body,Bone);
            Part->SetRelativeTransform(FTransform(FRotator(0,-90,0)).Inverse()*Bind.Inverse());
            Part->SetGenerateOverlapEvents(false);
            Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Part->SetCanEverAffectNavigation(false);
            Part->SetComponentTickEnabled(false);
            Part->SetCullDistance(17500.f);
            Part->SetVisibility(false);
            int32 Section=0;
            for(int32 I=0;I<Count;++I)
            {
                auto& P=Shape.Parts[I];
                if(P.V.IsEmpty())continue;
                for(auto& UV:P.UV)UV*=4.;
                Part->CreateMeshSection_LinearColor(Section,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
                if(Finish[I])Part->SetMaterial(Section,Finish[I]);
                ++Section;
            }
            Part->RegisterComponent();
            return Part;
        }
    };
    void ShowPart(USceneComponent* Part,bool Show)
    {
        if(Part&&Part->GetVisibleFlag()!=Show)Part->SetVisibility(Show);
    }
}

bool FVoyagerExplorerView::Build(AVoyagerCharacter* Owner)
{
    auto* Body=Owner->GetMesh();
    if(!Body||Owner->GetNetMode()==NM_DedicatedServer)return false;
    auto* Model=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuard.CitizenGuard"));
    if(!Model)
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER EXPLORER missing CitizenGuard skeletal mesh"));
        return false;
    }
    Body->SetSkeletalMeshAsset(Model);
    Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    Body->SetCastShadow(true);
    Body->SetCullDistance(45000.f);
    Body->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
    Body->bEnableUpdateRateOptimizations=true;
    Body->ComponentTags.AddUnique(TEXT("VoyagerExplorer"));
    // Imported slots have a material prefix. Use the same assigned-material
    // lookup as citizens so the expedition fabric stays dark under full sun.
    for(int32 I=0;I<Body->GetNumMaterials();++I)
    {
        const auto* Base=Body->GetMaterial(I);
        if(Base&&Base->GetName().EndsWith(TEXT("_Cloth")))
            if(auto* Fabric=Body->CreateDynamicMaterialInstance(I))
                Fabric->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.085f,.11f,.135f));
    }
    for(const TCHAR* Name:{TEXT("Idle"),TEXT("Walk"),TEXT("Run"),TEXT("Aim")})
    {
        const FString Clip=FString::Printf(TEXT("CitizenGuardA_CitizenGuard_%s"),Name);
        const FString Path=FString::Printf(TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/%s.%s"),*Clip,*Clip);
        auto* Asset=LoadObject<UAnimationAsset>(nullptr,*Path);
        if(!Asset)UE_LOG(LogTemp,Error,TEXT("VOYAGER EXPLORER missing clip %s"),*Path);
        Clips.Add(Asset);
    }
    // Guard kit authoring uses a foot pivot. Keep ACharacter's cached
    // smoothing offset on the body itself, never in the weapon bind.
    const auto Relative=Body->GetRelativeTransform();
    Body->SetRelativeLocation(FVector::ZeroVector);
    Weapon=VoyagerGuardKit::Build(Body,TEXT("VoyagerExplorerWeapon"));
    Body->SetRelativeTransform(Relative);
    VoyagerExplorer::ShowPart(Weapon,false);
    VoyagerExplorer::FKit Kit(Owner);
    VoyagerDeck::Geometry::FBuilder Chest,Head,Plumes;
    VoyagerExplorer::Harness(Chest,Plumes);
    VoyagerExplorer::Helmet(Head);
    Pack=Kit.Attach(TEXT("VoyagerExplorerPack"),TEXT("spine02"),Chest);
    Hood=Kit.Attach(TEXT("VoyagerExplorerHelmet"),TEXT("head"),Head);
    Exhaust=Kit.Attach(TEXT("VoyagerExplorerExhaust"),TEXT("spine02"),Plumes);
    return true;
}

void FVoyagerExplorerView::Present(AVoyagerCharacter* Owner,float Delta,bool Show,bool Home,bool Thrust)
{
    using namespace VoyagerExplorer;
    auto* Body=Owner->GetMesh();
    if(!Body||!Body->GetSkeletalMeshAsset())return;
    const bool Suited=Show&&!Home;
    const bool Visible=Suited||Home;
    const bool DrawWeapon=Suited&&Owner->bWeaponMode&&Owner->HeldSupply<0;
    ShowPart(Body,Visible);
    if(Body->IsComponentTickEnabled()!=Visible)Body->SetComponentTickEnabled(Visible);
    ShowPart(Pack,Suited);
    ShowPart(Hood,Suited);
    ShowPart(Exhaust,Suited&&Thrust);
    ShowPart(Weapon,DrawWeapon);
    // Clear the grip overlay before a seated or handheld action.
    if(DrawWeapon||bWasArmed)VoyagerGuardKit::Present(Body);
    bWasArmed=DrawWeapon;
    if(!Suited)return;
    auto* Instance=Body->GetSingleNodeInstance();
    if(!Instance)return;
    const FVector Tangent=FVector::VectorPlaneProject(Owner->GetVelocity(),Owner->GetActorUpVector());
    const double Speed=Tangent.Size();
    const bool Flying=Thrust||Owner->GetCharacterMovement()->IsFalling();
    const bool UsingTool=!Owner->bWeaponMode&&Owner->HeldSupply<0&&Owner->MiningFeedback>.05f;
    const auto Kind=Flying?Run:Speed>195.?Run:Speed>10.?Walk:(DrawWeapon||UsingTool)?Aim:Idle;
    if(!Clips.IsValidIndex(Kind)||!Clips[Kind])return;
    auto* Clip=Clips[Kind].Get();
    if(Instance->GetAnimationAsset()!=Clip)Instance->SetAnimationAsset(Clip,true,0.f);
    const bool Locomotion=Kind==Walk||Kind==Run;
    if(!Locomotion)
    {
        if(!Instance->IsPlaying())Instance->SetPlaying(true);
        return;
    }
    // Match gait to distance along the planet's tangent, including reverse.
    // Hold the airborne stride instead of running in midair.
    Instance->SetPlaying(false);
    const double Stride=Kind==Walk?124.:210.;
    const double Direction=Tangent.Dot(Owner->GetActorForwardVector())<0.?-1.:1.;
    if(!Flying)Phase=FMath::Frac(1.+Phase+Direction*FMath::Min(2.52,Speed/Stride)*FMath::Min(.15f,Delta));
    Instance->SetPosition(float(Flying?(Thrust?.12:.19):Phase)*Instance->GetLength(),false);
}

bool FVoyagerExplorerView::PlaceCamera(AVoyagerCharacter* Owner,float Delta,FVector& Position,FRotator& Rotation)
{
    const FVector Eye=Owner->GetPawnViewLocation(),Up=Owner->GetActorUpVector();
    const FVector Forward=Owner->GetViewRotation().Vector();
    const FVector Right=Up.Cross(Forward).GetSafeNormal();
    if(Right.IsNearlyZero())return false;
    const FVector Offset=-235.*Forward+52.*Right+24.*Up;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerShoulder),false,Owner);
    FHitResult Wall;
    const bool Blocked=Owner->GetWorld()->SweepSingleByChannel(Wall,Eye,Eye+Offset,FQuat::Identity,
        ECC_Visibility,FCollisionShape::MakeSphere(16.f),Query);
    const float Limit=Blocked?FMath::Max(0.f,Wall.Time-.03f):1.f;
    // A retract is immediate. Ease out when the player clears the wall.
    ArmFraction=Limit<ArmFraction?Limit:FMath::FInterpTo(ArmFraction,Limit,Delta,14.f);
    if(ArmFraction*Offset.Size()<95.)return false;
    Position=Eye+Offset*ArmFraction;
    // Converge the reticle on the eye's first visible obstruction, never
    // use the shoulder position to originate a projectile or interaction.
    FHitResult Aim;
    const FVector End=Eye+Forward*180000.;
    const bool Hit=Owner->GetWorld()->LineTraceSingleByChannel(Aim,Eye,End,ECC_Visibility,Query);
    const FVector Focus=Hit?Aim.ImpactPoint:End;
    Rotation=FRotationMatrix::MakeFromXZ(Focus-Position,Up).Rotator();
    return true;
}

FVector FVoyagerExplorerView::Muzzle(FVector Fallback) const
{
    if(!Weapon||!Weapon->GetVisibleFlag())return Fallback;
    FVector Tip(58,0,1);
    switch(VoyagerArsenal::Weapon(Weapon->GetOwner()))
    {
        case EVoyagerItem::Shotgun: Tip={70,0,2};break;
        case EVoyagerItem::Sniper: Tip={91,0,1};break;
        case EVoyagerItem::Pistol: Tip={38,0,.3};break;
        default: break;
    }
    return Weapon->GetComponentTransform().TransformPosition(Tip);
}
