#include "VoyagerGarrisonVisuals.h"
#include "VoyagerAirframe.h"

namespace GarrisonArt
{
    using namespace VoyagerDeck::Geometry;

    struct FKit
    {
        AActor* Owner;
        UMaterialInstanceDynamic* Skin[Count]{};

        FKit(AActor* Host,bool Ship) : Owner(Host)
        {
            const auto Coat=[&](EFinish Id,const TCHAR* Name,FLinearColor Tint)
            {
                const FString Path=FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Name,Name);
                if(auto* Base=LoadObject<UMaterialInterface>(nullptr,*Path))
                {
                    auto* M=UMaterialInstanceDynamic::Create(Base,Host);
                    M->SetVectorParameterValue(TEXT("Tint"),Tint);
                    if(Id==Window)M->SetScalarParameterValue(TEXT("Opacity"),.34f);
                    if(Id==DriveBlue||Id==Amber)M->SetScalarParameterValue(TEXT("Glow"),2.f);
                    Skin[Id]=M;
                }
            };
            Coat(Charcoal,TEXT("DarkPanels"),{.045f,.05f,.059f});
            Coat(Alloy,TEXT("BrushedMetal"),{.4f,.366f,.33f});
            Coat(Teal,TEXT("Livery"),{.66f,.062f,.015f});
            Coat(Amber,TEXT("Instrument"),{1.f,.084f,.008f});
            Coat(DriveBlue,TEXT("Thruster"),{1.f,.34f,.062f});
            if(Ship)Coat(Window,TEXT("CanopyGlass"),{.022f,.066f,.09f});
        }

        UProceduralMeshComponent* Mount(FBuilder& B,float Distance,FVector At=FVector::ZeroVector,bool Hidden=false) const
        {
            auto* Mesh=NewObject<UProceduralMeshComponent>(Owner);
            Owner->AddInstanceComponent(Mesh);
            Mesh->SetupAttachment(Owner->GetRootComponent());
            Mesh->SetRelativeLocation(At);
            Mesh->SetVisibility(!Hidden);
            Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Mesh->SetGenerateOverlapEvents(false);
            Mesh->SetCanEverAffectNavigation(false);
            Mesh->SetCullDistance(Distance);
            for(int32 I=0;I<Count;++I)
            {
                const auto& P=B.Parts[I];
                if(P.V.IsEmpty())continue;
                Mesh->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
                if(Skin[I])Mesh->SetMaterial(I,Skin[I]);
            }
            Mesh->RegisterComponent();
            return Mesh;
        }
    };

    // Closed, flattened cross sections. The continuous bevel at the
    // side of the hull catches the sun even when viewed from below.
    struct FStation
    {
        double X,HalfWidth,Bottom,Top;
        FVector Vertex(int I) const
        {
            const double A=UE_TWO_PI*(I+.5)/12.;
            return {X,HalfWidth*FMath::Cos(A),.5*(Top+Bottom)+.518*(Top-Bottom)*FMath::Sin(A)};
        }
    };

    void Shell(FBuilder& B,const FStation& A,const FStation& C,EFinish Paint)
    {
        for(int I=0;I<12;++I)
        {
            const FVector V=A.Vertex(I),W=A.Vertex(I+1);
            const FVector Side=V+W-FVector(2.*A.X,0,A.Top+A.Bottom);
            B.Face(I>=6&&I<=10?Charcoal:Paint,V,W,C.Vertex(I+1),C.Vertex(I),Side);
        }
    }

    // A swept plate with a narrow alloy leading edge, a recessed dark
    // underside and a chamfered tip. Also used for the canted tail fins.
    void Foil(FBuilder& B,FVector Front,FVector Back,FVector TipFront,FVector TipBack,FVector Half)
    {
        const FVector Across=TipFront-Front,Along=Back-Front;
        auto Section=[&](double T,double Width,EFinish M,double S)
        {
            const FVector A=Front+Half*S,C=TipFront+Half*(S*.32);
            B.Face(M,A+Along*T,A+Along*(T+Width),C+(TipBack-TipFront)*(T+Width),C+(TipBack-TipFront)*T,Half*S);
        };
        for(double S:{-1.,1.})
        {
            Section(0,.1,Alloy,S);
            Section(.1,.21,Teal,S);
            Section(.31,.58,Charcoal,S);
            Section(.89,.11,Alloy,S);
        }
        const FVector H=Half*.32;
        B.Face(Alloy,Front-Half,Front+Half,TipFront+H,TipFront-H,-Along);
        B.Face(Charcoal,Back-Half,Back+Half,TipBack+H,TipBack-H,Along);
        B.Face(Teal,TipFront-H,TipFront+H,TipBack+H,TipBack-H,Across);
        B.Beam(Amber,TipFront,TipBack*.32+TipFront*.68,8,8);
    }

    void StrikeCraft(FBuilder& B,FBuilder& Gear,FBuilder& Jets)
    {
        constexpr FStation Rows[]={
            {-414,1,-18,-15},{-403,88,-59,46},{-196,146,-90,73},
            {-24,136,-85,66},{66,114,-80,36},{270,79,-55,36},
            {414,52,-33,23},{540,19,-14,4},{550,.1,-5,-4}
        };
        for(int I=1;I<UE_ARRAY_COUNT(Rows);++I)
            Shell(B,Rows[I-1],Rows[I],I==3||I==7?Teal:Charcoal);
        for(double S:{-1.,1.})
        {
            // The exposed forward shoulder leaves room for the ladder.
            Foil(B,{84,S*89,7},{-379,S*78,2},{-180,S*390,24},{-392,S*400,27},{0,0,32});
            Foil(B,{-213,S*160,50},{-406,S*160,50},{-397,S*213,178},{-483,S*213,178},{0,S*12,0});
            B.Beam(Alloy,{63,S*99,26},{412,S*42,7},12,13);
            B.Beam(Teal,{283,S*73,-12},{494,S*30,-7},11,10);
            B.Beam(Amber,{413,S*52,-7},{490,S*31,-6},4,4);
            for(int I=0;I<5;++I)
                B.Beam(Alloy,{-296.+I*26,S*31,69},{-330.+I*26,S*83,53},11,10);
            const double Y=157.*S;
            B.Ring(Charcoal,{-442,Y,0},196,69,78,16);
            B.Ring(Teal,{-246,Y,0},164,78,66,16);
            B.Ring(Alloy,{-82,Y,0},65,66,55,16);
            B.Ring(Charcoal,{-17,Y,0},1,55,0,16);
            for(int I=-2;I<=2;++I)
                B.Block(Alloy,{-14,Y,I*16.},{7,98.-FMath::Abs(I)*7,5});
            for(int I=0;I<3;++I)
                B.Ring(Alloy,{-418.+I*36,Y,0},14,75.+I*2,72.+I*2,16);
            B.Ring(Alloy,{-442,Y,0},-56,69,54,16);
            B.Ring(Teal,{-498,Y,0},-25,54,59,16);
            B.Ring(Alloy,{-523,Y,0},-1,59,46,16);
            B.Ring(Charcoal,{-524,Y,0},62,46,42,16,true);
            B.Ring(Charcoal,{-462,Y,0},-1,42,0,16);
            Jets.Ring(DriveBlue,{-477,Y,0},-1,44,0,16);
            Jets.Ring(DriveBlue,{-524,Y,0},-5,51,46,16);
            Jets.Ring(DriveBlue,{-478,Y,0},-151,37,1,16);
            // FBuilder skids sit at -160. Their common assembly is
            // translated down another 20 cm in the parked position.
            Gear.Skid(-231,Y,61,29);
            Gear.Beam(Alloy,{-196,Y,-19},{-245,Y,-148},18,18);
            Gear.Beam(Charcoal,{-292,Y,-37},{-218,Y,-138},17,17);
            Gear.Beam(Teal,{-264,Y,-83},{-223,Y,-132},23,22);
            Gear.Beam(Teal,{244,S*22,-14},{302,S*9,-148},12,12);
        }
        Gear.Skid(302,0,52,22);
        Gear.Beam(Alloy,{332,0,-15},{303,0,-145},14,14);
        for(double X:{126.,174.})Gear.Beam(Charcoal,{X,-72,57},{X,-217,-158},6,7);
        for(int I=0;I<=8;++I)
            Gear.Block(I%3?Alloy:Teal,{150,-78.-16.*I,49.-24.*I},{54,12,6});
    }

    const FVector Hinge(41.,0.,36.);
    void Cockpit(FBuilder& B,FBuilder& Lid,FBuilder& Pilot)
    {
        B.Block(Charcoal,{157,0,34},{247,122,13});
        B.Cushion(Alloy,{143,0,48},{67,65,12});
        B.Beam(Charcoal,{114,0,42},{94,0,136},61,13);
        B.Cushion(Teal,{95,0,134},{17,43,26});
        B.Block(Charcoal,{223,0,79},{31,88,31},FRotator(-22,0,0).Quaternion());
        B.Block(Amber,{208,0,84},{4,56,9},FRotator(-22,0,0).Quaternion());
        // Moving canopy in hinge coordinates, with a clear forward view.
        struct FArch {double X,Width,Height;};
        constexpr FArch Arches[]={{0,55,41},{40,65,124},{128,57,119},{194,50,85},{267,31,0}};
        const auto At=[](const FArch& A,int I)
        {
            const double T=UE_PI*I/8.;
            return FVector(A.X,A.Width*FMath::Cos(T),A.Height*FMath::Sin(T));
        };
        for(int I=0;I<8;++I)
        {
            Lid.Face(Charcoal,{0,0,0},At(Arches[0],I),At(Arches[0],I+1),{0,0,0},{-1,0,0});
            for(int J=1;J<UE_ARRAY_COUNT(Arches);++J)
            {
                const FArch& A=Arches[J-1];
                const FArch& C=Arches[J];
                const FVector P=At(A,I),Q=At(A,I+1);
                Lid.Face(J==1?Teal:Window,P,Q,At(C,I+1),At(C,I),{0,P.Y+Q.Y,P.Z+Q.Z});
                if(J==1||J==3)Lid.Beam(Charcoal,At(C,I),At(C,I+1),5,5);
                if(I==0||I==4)Lid.Beam(Alloy,P,At(C,I),5,5);
                if(I==7)Lid.Beam(Alloy,Q,At(C,I+1),5,5);
            }
        }
        // A helmeted, harnessed pilot is visible through the blister only
        // after the on-foot guard has transferred into the seat.
        Pilot.Beam(Charcoal,{136,0,60},{128,0,112},46,31);
        Pilot.Ring(Teal,{111,0,132},21,10,17,12);
        Pilot.Ring(Charcoal,{132,0,132},15,17,12,12);
        Pilot.Ring(Alloy,{147,0,132},3,12,0,12);
        Pilot.Block(Amber,{150,0,134},{2,19,3});
        for(double S:{-1.,1.})
        {
            Pilot.Beam(Teal,{141,S*17,114},{153,S*11,64},6,6);
            Pilot.Beam(Alloy,{128,S*23,106},{149,S*29,78},13,14);
            Pilot.Beam(Charcoal,{149,S*29,78},{198,S*22,91},11,12);
            Pilot.Beam(Charcoal,{136,S*15,64},{195,S*18,68},18,18);
        }
    }

    void Hunter(FBuilder& B)
    {
        // Paired vertical duct fans flank a ceramic central spine. Leave
        // open sky between stator vanes and the central motor on each side.
        constexpr FStation Body[]={{-87,.1,7,8},{-61,30,-20,46},{-29,37,-31,55},
            {17,31,-19,47},{46,18,23,36},{58,.1,25,26}};
        for(int I=1;I<UE_ARRAY_COUNT(Body);++I)
            Shell(B,Body[I-1],Body[I],I==2||I==4?Teal:Charcoal);
        B.Block(Amber,{46,0,29},{7,31,6});
        for(double S:{-1.,1.})
        {
            const FVector Hub(-5,S*66,8);
            const auto Radial=[](int Index,double R,double Z)
            {
                const double Angle=UE_TWO_PI*Index/16.;
                return FVector(R*FMath::Cos(Angle),R*FMath::Sin(Angle),Z);
            };
            for(int I=0;I<16;++I)
            {
                auto Band=[&](EFinish M,double A,double H,double C,double K,FVector Normal)
                {
                    B.Face(M,Hub+Radial(I,A,H),Hub+Radial(I+1,A,H),
                        Hub+Radial(I+1,C,K),Hub+Radial(I,C,K),Normal);
                };
                const FVector Out=Radial(I,1,0);
                Band(I%8<2?Alloy:Teal,35,-13,38,14,Out);
                Band(Alloy,38,14,28,17,{0,0,1});
                Band(Charcoal,28,17,27,-13,-Out);
                Band(DriveBlue,27,-13,35,-13,{0,0,-1});
                if(I%2==0)B.Beam(Alloy,Hub+Radial(I,7,0),Hub+Radial(I+1,30,3),4,3);
            }
            B.Block(Charcoal,Hub,{16,16,16});
            B.Block(DriveBlue,Hub-FVector(0,0,9),{10,10,4});
            B.Beam(Alloy,{-30,S*17,28},Hub+FVector(-22,-S*21,0),12,10);
            B.Beam(Teal,{-52,S*21,30},{-73,S*31,74},10,9);
            B.Beam(Alloy,{-59,S*25,43},{-73,S*31,86},2,2);
            B.Beam(Charcoal,{-51,S*16,-11},{-36,S*23,-73},11,13);
            B.Beam(Alloy,{-36,S*23,-73},{-10,S*27,-84},6,7);
            B.Beam(Amber,{-37,S*24,-66},{-35,S*24,-72},12,14);
        }
    }

    // A single servo turns the lens and the cannon together so the
    // warning light always follows the muzzle. Local barrel tip is X=78.
    void Cannon(FBuilder& Gun)
    {
        Gun.Ring(Charcoal,{-27,0,0},28,12,23,12);
        Gun.Ring(Alloy,{1,0,0},21,23,19,12);
        Gun.Ring(Charcoal,{22,0,0},3,19,0,12);
        Gun.Ring(Teal,{21,0,7},9,12,11,12);
        Gun.Ring(Amber,{30,0,7},3,11,4,12);
        Gun.Ring(Charcoal,{33,0,7},1,4,0,12);
        Gun.Ring(Charcoal,{22,0,-9},55,8,4,10);
        for(double X:{31.,40.,49.})Gun.Ring(Alloy,{X,0,-9},4,9,8,10);
        Gun.Ring(Teal,{62,0,-9},15,6,7,10);
        Gun.Ring(Amber,{77,0,-9},1,7,0,10);
    }
}

void FVoyagerGarrisonVisuals::Build(AActor* Owner,bool Ship)
{
    using namespace GarrisonArt;
    if(!Owner||!Owner->GetRootComponent()||Owner->GetNetMode()==NM_DedicatedServer||Frame.IsValid())return;
    FKit Kit(Owner,Ship);
    Lamps=Kit.Skin[Amber];
    Paint=Kit.Skin[Teal];
    Thrusters=Kit.Skin[DriveBlue];
    IsShip=Ship;
    FBuilder Body,Gun;
    if(Ship)
    {
        FBuilder Lid,Skids,SeatModel,Plume;
        StrikeCraft(Body,Skids,Plume);
        Cockpit(Body,Lid,SeatModel);
        Gear=Kit.Mount(Skids,60000.f,{0,0,-20});
        Pilot=Kit.Mount(SeatModel,22000.f,FVector::ZeroVector,true);
        Canopy=Kit.Mount(Lid,95000.f,Hinge);
        auto* Exhaust=Kit.Mount(Plume,220000.f,FVector::ZeroVector,true);
        Exhaust->SetCastShadow(false);
        Jets=Exhaust;
    }
    else Hunter(Body);
    Cannon(Gun);
    Frame=Kit.Mount(Body,Ship?220000.f:60000.f);
    Gimbal=Kit.Mount(Gun,60000.f,Ship?FVector(353,0,-43):FVector(20,0,0));
}

FVector FVoyagerGarrisonVisuals::Muzzle(FVector Fallback) const
{
    const auto* Gun=Gimbal.Get();
    return Gun&&Gun->IsVisible()?Gun->GetComponentTransform().TransformPosition(FVector(78,0,-9)):Fallback;
}

void FVoyagerGarrisonVisuals::Present(float Dt,bool Flying,bool Boarding,bool Charging,bool Dead,const FVector& AimWorld)
{
    auto* Body=Frame.Get();
    if(!Body||(Dead&&WasDead))return;
    const auto Show=[](USceneComponent* Part,bool Visible)
    {
        if(Part&&Part->IsVisible()!=Visible)Part->SetVisibility(Visible);
    };
    if(Dead!=WasDead)
    {
        // Scuttle the undercarriage and glazed assembly. Reuse the spent
        // chassis for the wreck while the authority controls its descent.
        Show(Gimbal.Get(),!Dead);
        Show(Canopy.Get(),!Dead);
        if(Dead)
        {
            Show(Pilot.Get(),false);
            Show(Jets.Get(),false);
            Show(Gear.Get(),false);
        }
        const FRotator Tilt=IsShip?FRotator(-5,0,12):FRotator(-9,0,42);
        Body->SetRelativeLocationAndRotation(Dead?FVector(0,0,IsShip?-92.:-8.):FVector::ZeroVector,
                                              Dead?Tilt:FRotator::ZeroRotator);
        if(Paint.IsValid())Paint->SetVectorParameterValue(TEXT("Tint"),Dead?FLinearColor(.09f,.066f,.05f):FLinearColor(.66f,.062f,.015f));
        if(Thrusters.IsValid())Thrusters->SetScalarParameterValue(TEXT("Glow"),Dead?0.f:2.f);
        if(Lamps.IsValid())Lamps->SetScalarParameterValue(TEXT("Glow"),Dead?0.f:2.f);
        WasDead=Dead;
        if(Dead)return;
    }
    if(IsShip)
    {
        const float Open=Boarding&&!Flying?1.f:0.f;
        if(Canopy.IsValid()&&Open!=Hatch)
        {
            Hatch=FMath::FInterpConstantTo(Hatch,Open,Dt,2.2f);
            Canopy->SetRelativeRotation(FRotator(51.*FMath::SmoothStep(0.f,1.f,Hatch),0,0));
        }
        const float Stow=Flying?1.f:0.f;
        if(Gear.IsValid()&&Retraction!=Stow)
        {
            Retraction=FMath::FInterpConstantTo(Retraction,Stow,Dt,1.4f);
            Gear->SetRelativeScale3D({1.,1.,1.-.94*Retraction});
        }
        Show(Gear.Get(),Retraction<.97f);
        Show(Pilot.Get(),Flying);
        Show(Jets.Get(),Flying);
    }
    if(auto* Gun=Gimbal.Get())
    {
        const FVector Dir=AimWorld-Gun->GetComponentLocation();
        const FQuat Base=Body->GetOwner()->GetActorQuat();
        const FQuat Goal=Charging&&!Dir.IsNearlyZero()&&!AimWorld.IsZero()
            ?FRotationMatrix::MakeFromXZ(Dir,Base.GetAxisZ()).ToQuat():Base;
        if(!Gun->GetComponentQuat().Equals(Goal,.0005))
            Gun->SetWorldRotation(FQuat::Slerp(Gun->GetComponentQuat(),Goal,1.-FMath::Exp(-18.*Dt)).GetNormalized());
    }
    if(Lamps.IsValid()&&(Charging||WasCharging))
    {
        Pulse+=Dt;
        Lamps->SetScalarParameterValue(TEXT("Glow"),Charging?10.f+5.f*FMath::Sin(26.f*Pulse):2.f);
        if(Charging!=WasCharging)
            Lamps->SetVectorParameterValue(TEXT("Tint"),Charging?FLinearColor(1,.42f,.12f):FLinearColor(1,.084f,.008f));
    }
    WasCharging=Charging;
}
