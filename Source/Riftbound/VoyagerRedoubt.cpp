#include "VoyagerRedoubt.h"

#include "VoyagerAirframe.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace CinderVault
{
    using namespace VoyagerDeck::Geometry;
    constexpr double Depth=1860.;
    constexpr double End=2300., Side=940., Ceiling=365.;

    FVector Origin()
    {
        // Use the polar plateau, 154 m east of the recovery point. Keeping
        // positions relative to the hatch avoids large floats in mesh buffers.
        static const FVector Surface=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,
            FVector(15400.,0.,Voyager::PlanetRadius(Voyager::HomeSystem,Voyager::BastionPlanet)).GetSafeNormal());
        return Surface;
    }

    bool InReach(const APawn* Pawn,bool& Below)
    {
        if(!Pawn)return false;
        const FVector P=Pawn->GetActorLocation()-Origin();
        if(FMath::Abs(P.Y)>181.||P.X<-195.||P.X>330.)return false;
        const auto* State=Pawn->GetWorld()->GetGameState<AVoyagerState>();
        if(!State||State->SystemSeed!=Voyager::HomeSystem||State->bTransitioning)return false;
        Below=P.Z< -Depth*.5;
        if(Below ? P.X<0.||P.Z< -Depth||P.Z> -Depth+204. : P.X>160.||P.Z<0.||P.Z>205.)return false;
        for(TActorIterator<AVoyagerRedoubt> It(Pawn->GetWorld());It;++It)
            if(It->HasActorBegunPlay())return true;
        return false;
    }

    // Geometry uses two material batches (surface, residential floor).
    // The independent box proxies keep the same hit and movement shapes
    // on dedicated servers, listen servers and remote clients.
    struct FBuilderKit
    {
        AActor* Owner;
        FVector Offset=FVector::ZeroVector;
        FBuilder Geo;
        UMaterialInstanceDynamic* Skins[Count]{};
        bool Render;

        explicit FBuilderKit(AActor* Host):Owner(Host),Render(Host->GetNetMode()!=NM_DedicatedServer)
        {
            if(!Render)return;
            auto Coat=[this](EFinish Slot,const TCHAR* Name,FLinearColor Tint,float Glow=0.f)
            {
                const auto Path=FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Name,Name);
                if(auto* Base=LoadObject<UMaterialInterface>(nullptr,*Path))
                {
                    auto* M=UMaterialInstanceDynamic::Create(Base,Owner);
                    M->SetVectorParameterValue(TEXT("Tint"),Tint);
                    if(Glow>0)M->SetScalarParameterValue(TEXT("Glow"),Glow);
                    Skins[Slot]=M;
                }
            };
            Coat(Ivory,TEXT("HullPaint"),{.57f,.53f,.44f});
            Coat(Charcoal,TEXT("DarkPanels"),{.055f,.073f,.093f});
            Coat(Teal,TEXT("Livery"),{.72f,.102f,.034f});
            Coat(Alloy,TEXT("BrushedMetal"),{.26f,.32f,.36f});
            Coat(Ice,TEXT("Instrument"),{.062f,.57f,.85f},1.8f);
            Coat(Strip,TEXT("Instrument"),{1.f,.81f,.58f},2.1f);
            Coat(Amber,TEXT("Instrument"),{1.f,.12f,.018f},2.1f);
            if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior")))
                for(EFinish Slot:{Linen,Quilt})
                {
                    auto* M=UMaterialInstanceDynamic::Create(Base,Owner);
                    M->SetVectorParameterValue(TEXT("Tint"),Slot==Linen?FLinearColor(.86f,.78f,.65f):FLinearColor(.09f,.23f,.27f));
                    M->SetScalarParameterValue(TEXT("SurfaceType"),3.f);
                    M->SetScalarParameterValue(TEXT("BumpStrength"),.08f);
                    Skins[Slot]=M;
                }
        }
        void Proxy(FVector P,FVector Size)
        {
            auto* C=NewObject<UBoxComponent>(Owner);
            C->SetupAttachment(Owner->GetRootComponent());
            C->SetRelativeLocation(Offset+P);
            C->SetBoxExtent(Size*.5);
            C->SetCollisionProfileName(TEXT("BlockAll"));
            C->SetGenerateOverlapEvents(false);
            C->SetCanEverAffectNavigation(false);
            Owner->AddInstanceComponent(C);
            C->RegisterComponent();
        }
        void Solid(EFinish M,FVector P,FVector Size)
        {
            if(Render)Geo.Block(M,P,Size);
            Proxy(P,Size);
        }
        void Sign(const TCHAR* Caption,FVector P,float Size,double Yaw=180.)
        {
            auto* T=NewObject<UTextRenderComponent>(Owner);
            T->SetupAttachment(Owner->GetRootComponent());
            T->SetRelativeLocationAndRotation(P+Offset,FRotator(0,Yaw,0));
            T->SetHorizontalAlignment(EHTA_Center);
            T->SetVerticalAlignment(EVRTA_TextCenter);
            T->SetText(FText::FromString(Caption));
            T->SetWorldSize(Size);
            T->SetCullDistance(23000.f);
            T->SetCastShadow(false);
            Owner->AddInstanceComponent(T);
            T->RegisterComponent();
        }
        void Light(FVector P,FLinearColor Color,float Power,float Radius)
        {
            auto* L=NewObject<UPointLightComponent>(Owner);
            L->SetupAttachment(Owner->GetRootComponent());
            L->SetRelativeLocation(P+Offset);
            L->SetCastShadows(false);
            L->SetLightColor(Color);
            L->SetIntensity(Power);
            L->SetAttenuationRadius(Radius);
            L->SetMaxDrawDistance(8600);
            Owner->AddInstanceComponent(L);
            L->RegisterComponent();
        }
        void Mount(float Range)
        {
            if(!Render)return;
            auto* M=NewObject<UProceduralMeshComponent>(Owner);
            M->SetupAttachment(Owner->GetRootComponent());
            M->SetRelativeLocation(Offset);
            M->SetGenerateOverlapEvents(false);
            M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            M->SetCanEverAffectNavigation(false);
            M->SetCullDistance(Range);
            for(int32 I=0;I<Count;++I)
            {
                const auto& P=Geo.Parts[I];
                if(P.V.IsEmpty())continue;
                M->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
                if(Skins[I])M->SetMaterial(I,Skins[I]);
            }
            Owner->AddInstanceComponent(M);
            M->RegisterComponent();
            Geo=FBuilder();
        }

        void Entrance();
        void Barracks();
        void Berths(double X,double Y);
        void Armoury();
    };
}

AVoyagerRedoubt::AVoyagerRedoubt()
{
    bReplicates=true;
    SetReplicateMovement(false);
    SetNetCullDistanceSquared(340000.f*340000.f);
    PrimaryActorTick.bCanEverTick=false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Vault")));
}

FVector AVoyagerRedoubt::SurfaceDoor(){return CinderVault::Origin()+FVector(0,0,6);}
FVector AVoyagerRedoubt::InsideDoor(){return CinderVault::Origin()+FVector(140,0,-CinderVault::Depth);}
FVector AVoyagerRedoubt::Station(int32 Resident,int32 Node)
{
    return CinderVault::Origin()+FVector(Node?1850.:620.,Resident%2?330.:-330.,-CinderVault::Depth);
}

bool AVoyagerRedoubt::Inside(FVector World)
{
    const FVector P=World-CinderVault::Origin();
    return P.X>=0.&&P.X<=CinderVault::End&&FMath::Abs(P.Y)<=CinderVault::Side&&
        P.Z>=-CinderVault::Depth-10.&&P.Z<=CinderVault::Ceiling-CinderVault::Depth;
}

double AVoyagerRedoubt::ProtectionDistance(FVector World)
{
    // Protect both the surface access and the occupied deck with a margin
    // for excavation cell interpolation. Tunnels beneath it remain diggable.
    const FVector P=World-CinderVault::Origin();
    return FVector::Distance(P,FVector(FMath::Clamp(P.X,-700.,2600.),FMath::Clamp(P.Y,-1250.,1250.),
                                     FMath::Clamp(P.Z,-CinderVault::Depth-320.,400.)));
}

FString AVoyagerRedoubt::Prompt(const APawn* Visitor)
{
    bool Below=false;
    if(!CinderVault::InReach(Visitor,Below))return {};
    return Below?TEXT("E  RETURN TO SURFACE"):TEXT("E  DESCEND TO CINDER VAULT");
}

bool AVoyagerRedoubt::TryInteract(AVoyagerCharacter* Visitor)
{
    bool Below=false;
    if(!Visitor||!Visitor->HasAuthority()||Visitor->Health<=0||!CinderVault::InReach(Visitor,Below))return false;
    auto* PC=Cast<AVoyagerController>(Visitor->GetController());
    if(!PC)return false;
    const FVector Destination=Below?SurfaceDoor():InsideDoor();
    const FRotator Face(0,Below?180.:0.,0);
    FCollisionQueryParams Q(SCENE_QUERY_STAT(VaultArrival),false,Visitor);
    // Avoid stacking co-op arrivals or depositing a player in a hostile.
    for(const FVector& Step:{FVector::ZeroVector,FVector(0,100,0),FVector(0,-100,0),FVector(Below?-104.:104.,0,0)})
    {
        const FVector At=Destination+Step+FVector(0,0,100);
        if(Visitor->GetWorld()->OverlapBlockingTestByChannel(At,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(35,89),Q))continue;
        auto* Move=Visitor->GetCharacterMovement();
        Move->StopMovementImmediately();
        Visitor->SetActorLocationAndRotation(At,Face,false,nullptr,ETeleportType::TeleportPhysics);
        Move->SetMovementMode(MOVE_Falling);
        PC->SetControlRotation(Face);
        PC->ClientSetLocation(At,Face);
        Visitor->ForceNetUpdate();
        PC->Notify(Below?TEXT("EMBER BASTION   /   Surface access"):TEXT("CINDER VAULT   /   Crew quarters   /   Use E at the lift to return"));
        return true;
    }
    PC->Notify(TEXT("Lift landing obstructed. Wait for it to clear."));
    return true;
}

void AVoyagerRedoubt::BeginPlay()
{
    Super::BeginPlay();
    SetActorLocationAndRotation(CinderVault::Origin(),FRotator::ZeroRotator);
    CinderVault::FBuilderKit Kit(this);
    Kit.Entrance();
    Kit.Mount(140000.f);
    Kit.Offset.Z=-CinderVault::Depth;
    Kit.Barracks();
    Kit.Mount(9600.f);
}

namespace CinderVault
{
    void FBuilderKit::Entrance()
    {
        // The hatch is recessed between sloping armour ribs, with a clear
        // west-facing apron. Pads are wide enough for a four-player arrival.
        Solid(Alloy,{0,0,-15},{640,650,42});
        Solid(Charcoal,{295,0,145},{230,640,330});
        Solid(Teal,{80,0,337},{740,730,54});
        for(double S:{-1.,1.})Solid(Charcoal,{20,S*285.,144},{485,100,332});
        if(!Render)return;
        Geo.Block(Alloy,{165,0,143},{30,421,275});
        Geo.Block(Charcoal,{143,0,135},{18,319,254});
        Geo.Block(Charcoal,{122,0,288},{52,464,57});
        Sign(TEXT("03    CINDER VAULT"),{94,0,286},33);
        Geo.Block(Alloy,{98,0,373},{506,568,26});
        Geo.Block(Charcoal,{82,0,388},{306,424,15});
        for(int32 I=0;I<10;++I)Geo.Block(Alloy,{-52+I*30.,0,400},{15,384,11});
        for(double S:{-1.,1.})
        {
            Geo.Block(Teal,{130,S*71,131},{15,133,243});
            Geo.Block(Charcoal,{119,S*71,147},{12,110,139});
            Geo.Block(Ice,{111,S*71,188},{8,82,10});
            Geo.Block(Amber,{-225,S*284,238},{13,39,138});
            Geo.Block(Teal,{-219,S*284,108},{34,99,94});
            Geo.Block(Strip,{0,S*181,305},{302,7,12});
            Geo.Block(Amber,{-292,S*269,336},{14,120,12});
            Geo.Block(Teal,{-81,S*160,6.8},{438,13,1});
            Geo.Block(Amber,{279,S*218,399},{52,48,54});
            for(int32 I=0;I<3;++I)
                Geo.Beam(Ivory,{-235.+I*84.,S*67.,7.},{-194.+I*84.,0,7.},12,1);
            for(int32 I=0;I<3;++I)
                Geo.Block(Alloy,{-151.+I*160.,S*334.,154},{83,35,316});
        }
        Light({-20,0,258},{1,.65f,.36f},4600,585);
    }

    void FBuilderKit::Berths(double X,double Y)
    {
        const double S=Y>0.?1.:-1.;
        Proxy({X,Y,104},{224,101,208});
        if(!Render)return;
        for(double H:{0.,107.})
        {
            Geo.Block(Charcoal,{X,Y,31+H},{221,99,12});
            Geo.Cushion(Linen,{X,Y,45+H},{212,91,18});
            Geo.Cushion(Quilt,{X+29,Y,53+H},{148,93,15});
            Geo.Cushion(Linen,{X-73,Y,62+H},{48,76,17});
            Geo.Block(Strip,{X-77,Y+S*47,88+H},{49,5,5});
        }
        Geo.Block(Alloy,{X+37,Y-S*47,188},{135,5,6});
        Geo.Block(Alloy,{X+101,Y-S*47,176},{6,6,31});
        Geo.Block(Alloy,{X-29,Y-S*47,176},{6,6,31});
        for(double D:{-1.,1.})
        {
            Geo.Block(Alloy,{X+D*108,Y,107},{7,103,215});
            Geo.Block(Teal,{X+D*105,Y-S*52,111},{11,4,47});
            Geo.Block(Charcoal,{X+D*49,Y,15},{93,89,25});
            Geo.Block(Alloy,{X+D*49,Y-S*46,16},{27,5,6});
            Geo.Block(Alloy,{X-70+D*16,Y-S*53,95},{5,6,184});
        }
        for(int32 I=0;I<6;++I)Geo.Block(Alloy,{X-70,Y-S*53,24+I*28.},{33,6,4});
    }

    void FBuilderKit::Armoury()
    {
        Solid(Charcoal,{2230,0,109},{115,492,218});
        if(!Render)return;
        Geo.Block(Alloy,{2166,0,134},{18,468,147});
        Geo.Block(Teal,{2160,0,213},{41,503,14});
        Geo.Block(Strip,{2139,0,201},{14,463,5});
        Geo.Block(Charcoal,{2285,0,279},{33,498,78});
        Sign(TEXT("E O S    /    ARMORY"),{2266,0,278},33);
        for(int32 I=-3;I<=3;++I)
        {
            const double Y=I*60.;
            Geo.Block(Charcoal,{2148,Y,135},{17,17,62});
            Geo.Block(Charcoal,{2148,Y,180},{9,9,36});
            Geo.Block(Charcoal,{2148,Y-5,102},{17,25,16});
            Geo.Block(Teal,{2148,Y,151},{20,19,7});
            Geo.Block(Alloy,{2146,Y+9,123},{14,12,12});
            Geo.Block(Ice,{2168,Y,45},{11,19,4});
        }
    }

    void FBuilderKit::Barracks()
    {
        Solid(Alloy,{End*.5,0,-24},{End,2.*Side,48});
        Solid(Charcoal,{End*.5,0,Ceiling+23},{End,2.*Side,46});
        // An off-axis view past the doors gives the player time to choose
        // cover. Both patrol lanes stay well clear of props and partitions.
        for(double S:{-1.,1.})
        {
            Solid(Ivory,{End*.5,S*(Side+15),Ceiling*.5},{End,30,Ceiling});
            Solid(Ivory,{S>0?End+18.:-18.,0,Ceiling*.5},{36,Side*2+60,Ceiling});
            Solid(Charcoal,{413,S*565,Ceiling*.5},{52,750,Ceiling});
            Solid(Teal,{1100,S*720,138},{35,440,276});
            Solid(Charcoal,{1970,S*834,112},{448,168,224});
            for(double X:{617.,899.})Berths(X,S*879);
            Solid(Alloy,{1520,S*894,48},{344,86,96});
            if(Render)
            {
                Geo.Block(Teal,{380,S*328,169},{29,279,203});
                Geo.Block(Amber,{407,S*190,147},{61,10,214});
                Geo.Block(Strip,{1430,S*880,214},{179,15,8});
                Geo.Block(Teal,{1520,S*892,154},{336,71,83});
                Geo.Block(Charcoal,{1485,S*851,155},{151,17,71});
                Geo.Block(Ice,{1485,S*842,155},{118,6,41});
                for(int32 J=0;J<5;++J)
                {
                    const double X=1798.+J*87.;
                    Geo.Block(Alloy,{X,S*750,110},{78,8,201});
                    Geo.Block(Teal,{X,S*744,158},{72,9,18});
                    Geo.Block(Charcoal,{X+18,S*742,94},{9,10,29});
                    Geo.Block(Ice,{X,S*736,158},{27,6,5});
                }
                Geo.Block(Charcoal,{70,S*224,151},{140,41,302});
                Geo.Block(Alloy,{113,S*224,87},{74,56,168});
                Geo.Block(Ice,{152,S*224,147},{9,32,21});
                Geo.Block(Teal,{12,S*84,130},{22,158,252});
                Geo.Block(Strip,{26,S*84,184},{8,126,9});
                Geo.Block(Ivory,{14,S*124,263},{19,261,12});
                for(double X:{473.,1070.,1610.,2225.})
                {
                    Geo.Block(Alloy,{X,S*605,341},{48,650,50});
                    Geo.Beam(Alloy,{X,S*890,239},{X,S*765,336},48,39);
                    Geo.Block(Charcoal,{X,S*916,129},{47,41,258});
                }
                for(double Y:{302.,326.})Geo.Block(Teal,{1330,S*Y,1},{1765,8,1});
                for(double X:{575.,954.,1330.,1706.,2082.})
                {
                    Geo.Block(Charcoal,{X,S*324,338},{294,86,28});
                    Geo.Block(Strip,{X,S*324,321},{268,48,8});
                    Geo.Block(Amber,{X,S*420,1},{110,6,1});
                }
                for(double X:{905.,1350.})
                {
                    Geo.Block(Alloy,{X,S*119,20},{211,42,38});
                    Geo.Cushion(Quilt,{X,S*119,45},{211,50,14});
                }
            }
        }
        Solid(Charcoal,{413,0,321},{53,397,88});
        Armoury();
        Proxy({1125,0,39},{638,288,78});
        if(!Render)return;
        Sign(TEXT("03    /    QUARTERS"),{385,0,319},27);
        Sign(TEXT("SURFACE    /    03"),{38,0,297},33,0.);
        Geo.Block(Charcoal,{1125,0,35},{536,64,70});
        Geo.Block(Ivory,{1125,0,74},{617,137,10});
        for(double X:{964.,1285.})
        {
            Geo.Block(Alloy,{X,-27,82},{42,31,4});
            Geo.Cushion(Linen,{X,-27,86},{25,19,5});
            Geo.Block(Teal,{X+39,-27,89},{13,13,20});
            Geo.Block(Quilt,{X+55,33,83},{55,34,7});
            Geo.Block(Ice,{X+55,33,87},{51,30,2});
        }
        Geo.Block(Charcoal,{1125,0,306},{590,78,43});
        Geo.Block(Strip,{1125,0,281},{563,52,9});
        for(double X:{905.,1350.})Geo.Block(Alloy,{X,0,345},{9,9,65});
        for(double S:{-1.,1.})Geo.Block(Alloy,{1250,S*166,346},{2070,34,35});
        Light({241,0,262},{.56f,.82f,1},5200,570);
        Light({1580,0,262},{1,.68f,.42f},15900,997);
        for(double S:{-1.,1.})Light({862,S*411,267},{.85f,.89f,1},12800,845);
    }
}
