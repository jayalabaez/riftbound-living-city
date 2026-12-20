#include "VoyagerWildlife.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"

namespace VoyagerFauna
{
    // One two-section component for all local animals. The server still owns
    // combat, harvests and the separate ground population. Both peers evaluate
    // the same routes from planetary coordinates and synchronized time.
    constexpr double BedClearance=600.; // wave trough, diving tail and shallow-water terrain error
    constexpr double FlightEnvelope=10500.; // widest loop plus wingspan

    struct FSchool
    {
        FVector Origin,X,Y;
        double Phase,Speed,Scale,Height;
        bool Broad;
    };

    struct FBatch
    {
        TArray<FVector> V,N;
        TArray<int32> Tri;
        void Reset(){V.Reset();N.Reset();Tri.Reset();}
        void Upload(UProceduralMeshComponent* Mesh,int32 Section,bool Changed)
        {
            if(V.IsEmpty()){Mesh->SetMeshSectionVisible(Section,false);return;}
            const auto* Existing=Mesh->GetProcMeshSection(Section);
            if(!Changed&&Existing&&Existing->ProcVertexBuffer.Num()==V.Num()&&Existing->ProcIndexBuffer.Num()==Tri.Num())
                Mesh->UpdateMeshSection(Section,V,N,{}, {}, {});
            else Mesh->CreateMeshSection(Section,V,Tri,N,{}, {}, {},false);
            if(!Mesh->IsMeshSectionVisible(Section))Mesh->SetMeshSectionVisible(Section,true);
        }
        // Split normals along trailing edges and show both sides of the foil.
        void Blade(FVector A,FVector B,FVector C)
        {
            const FVector Normal=(C-A).Cross(B-A).GetSafeNormal();
            const int32 I=V.Num();
            V.Append({A,B,C,C,B,A});
            N.Append({Normal,Normal,Normal,-Normal,-Normal,-Normal});
            for(int32 K=0;K<6;++K)Tri.Add(I+K);
        }
    };

    struct FForm
    {
        FBatch& Coat;
        FBatch& Marking;
        FVector Origin,X,Y,Z;
        FVector At(double A,double B,double C)const{return Origin+X*A+Y*B+Z*C;}
        void Body(bool Marine,double Wave)
        {
            // Tapered snout, chest, abdomen and flexible caudal peduncle.
            constexpr double Span[]={.95,.68,.42,.1,-.43,-.84,-1.22};
            constexpr double Width[]={.018,.11,.176,.237,.20,.094,.034};
            const int32 Base=Coat.V.Num();
            for(int32 I=0;I<7;++I)
            {
                const double D=Span[I],W=Width[I];
                const double Lateral=Marine?Wave*FMath::Square(FMath::Min(0.,D))*.15:0.;
                const double Lift=Marine?0.:FMath::Max(0.,D)*.19;
                for(int32 J=0;J<8;++J)
                {
                    const double A=J*(UE_PI/4.);
                    const double U=FMath::Cos(A),V=FMath::Sin(A);
                    Coat.V.Add(At(D,Lateral+U*W,Lift+V*W*(Marine?1.44:1.)));
                    Coat.N.Add((X*D*.34+Y*U+Z*V).GetSafeNormal());
                    if(I==0)continue;
                    const int32 K=Base+(I-1)*8+J,L=Base+(I-1)*8+(J+1)%8;
                    Coat.Tri.Append({K,L,K+8,L,L+8,K+8});
                }
            }
        }
        void Glider(double Beat,double Glide,bool Broad)
        {
            const double Elbow=.12+Beat*.72;
            const double Tip=Elbow+.25+Glide*1.04;
            const double Reach=(Broad?3.6:2.93)-.4*FMath::Abs(Beat);
            for(double S:{-1.,1.})
            {
                const FVector Root=At(.26,0,.08),Rear=At(-.53,0,.02);
                const FVector Wrist=At(.42,S*1.35,Elbow),Joint=At(Broad?-.54:-.25,S*1.39,Elbow-.18);
                const FVector End=At(-.57,S*Reach,Tip),Primary=At(-.62,S*(Reach-.55),Tip-.14);
                Coat.Blade(Root,Wrist,Rear);Coat.Blade(Rear,Wrist,Joint);
                Coat.Blade(Wrist,Primary,Joint);
                Marking.Blade(Wrist,End,Primary);
                Marking.Blade(Rear,Joint,At(-.84,S*1.28,Elbow-.29));
                Marking.Blade(Joint,Primary,At(-.94,S*(Reach-.67),Tip-.23));
                Coat.Blade(At(-.69,0,0),At(-1.22,0,0),At(Broad?-1.47:-1.8,S*.45,-.13));
                Marking.Blade(At(.72,.09*S,.2),At(1.12,0,.14),At(.72,0,.07));
            }
        }
        void Swimmer(double Wave,bool Ray)
        {
            const FVector Tail=At(-1.19,Wave*.218,0);
            for(double S:{-1.,1.})
            {
                const FVector Tip=At(-1.63,Wave*.46,S*.5);
                Marking.Blade(Tail,Tip,At(-1.39,Wave*.33,0));
                const FVector Fin=At(Ray?-.32:-.48,S*(Ray?1.5:.56),Ray?.42*Wave:-.2);
                Coat.Blade(At(.38,S*.13,.05),Fin,At(-.45,S*.12,0));
                if(Ray)Marking.Blade(Fin,At(-.78,S*.18,0),At(-.45,S*.12,0));
            }
            Marking.Blade(At(.19,0,.28),At(-.41,0,.7),At(-.47,0,.19));
        }
    };

    // Quantize the sphere in Cartesian cells to preserve formations across
    // terrain patch and cube-face seams. Reject deep inland routes and cities.
    void Routes(int32 System,int32 Planet,FVector Unit,bool Sea,TArray<FSchool>& Schools)
    {
        Schools.Reset();
        if(Sea&&!Voyager::HasOcean(System,Planet))return;
        const double Radius=Voyager::PlanetRadius(System,Planet);
        const double Cell=Sea?4200.:16400.;
        const FVector Local=Unit*Radius;
        const FIntVector Index(FMath::FloorToInt(Local.X/Cell),FMath::FloorToInt(Local.Y/Cell),FMath::FloorToInt(Local.Z/Cell));
        const uint32 Key=uint32(Voyager::PlanetSeed(System,Planet))^(Sea?0x9AC731D1u:0x94D30EA3u);
        const int32 Climate=Voyager::Biome(System,Planet);
        const FVector Vent=Climate==3?Voyager::SummitDirection(System,Planet):FVector::ZeroVector;
        for(int32 I=-2;I<=2;++I)for(int32 J=-2;J<=2;++J)for(int32 K=-2;K<=2;++K)
        {
            const FIntVector ID=Index+FIntVector(I,J,K);
            const uint32 Seed=Voyager::Hash(Key^uint32(ID.X)*73856093u^uint32(ID.Y)*19349663u^uint32(ID.Z)*83492791u);
            FRandomStream R(int32(Seed&0x7fffffff));
            const FVector Raw=(FVector(ID)+FVector(.5)+R.VRand()*.31)*Cell;
            if((Raw-Local).SizeSquared()>FMath::Square(Cell*1.94)||FMath::Abs(Raw.Size()-Radius)>Cell*.51)continue;
            const FVector Up=Raw.GetSafeNormal();
            const double H=Sea?Voyager::TerrainHeight(System,Planet,Up):0.;
            // Reject the whole flight path instead of dropping individual
            // animals mid-flight when their formation would cross a vent.
            if(Climate==3&&FVector::DistSquared(Up,Vent)<FMath::Square((40000.+FlightEnvelope)/Radius))continue;
            if(Sea&&H>Voyager::SeaLevel-BedClearance)continue;
            if(Sea&&H>Voyager::SeaLevel-4000.)
            {
                // Keep the whole shoal at sea as the leader rounds a headland.
                // Test the perimeter only once as this coastal cell streams in.
                const FVector East=Voyager::TangentRotation(Up).Vector();
                const FVector North=Up.Cross(East);
                bool Safe=true;
                for(int32 Sample=0;Sample<8&&Safe;++Sample)
                {
                    const double Angle=Sample*(UE_PI/4.);
                    const FVector Rim=Raw+(East*FMath::Cos(Angle)+North*FMath::Sin(Angle))*1750.;
                    Safe=Voyager::TerrainHeight(System,Planet,Rim.GetSafeNormal())<Voyager::SeaLevel-BedClearance;
                }
                if(!Safe)continue;
            }
            if(AVoyagerSettlement::IsWithinSite(System,Planet,Up,Sea?2000.:FlightEnvelope))continue;
            const FVector X=Voyager::TangentRotation(Up,R.VRand()).Vector();
            const bool Broad=(Seed%5)<(Climate==1||Climate==3?1u:3u);
            Schools.Add({Up*Radius,X,Up.Cross(X),R.FRandRange(0.f,6.28f),R.FRandRange(.82f,1.18f),
                         R.FRandRange(.76f,1.28f),R.FRandRange(3300.f,10100.f),Broad});
        }
        Schools.Sort([Local](const FSchool& A,const FSchool& B){return (A.Origin-Local).SizeSquared()<(B.Origin-Local).SizeSquared();});
        Schools.SetNum(FMath::Min(4,Schools.Num()),EAllowShrinking::No);
    }
}

struct FVoyagerAmbientFauna
{
    TArray<VoyagerFauna::FSchool> Flocks,Shoals;
    TArray<FVector> Flyers,Swimmers;
    VoyagerFauna::FBatch Coat,Marking;
    FVector Anchor=FVector::ZeroVector;
    int32 System=INDEX_NONE,Planet=INDEX_NONE;
    bool bNearSea=false;
    int32 LastBirds=0;
    uint32 LastRays=0;

    void Draw(UProceduralMeshComponent* Mesh,double Time,bool NearSea)
    {
        using namespace VoyagerFauna;
        Coat.Reset();Marking.Reset();Flyers.Reset();Swimmers.Reset();
        const FVector Centre=Voyager::PlanetCenter(System,Planet);
        const double Radius=Voyager::PlanetRadius(System,Planet);
        const bool Ocean=Voyager::HasOcean(System,Planet);
        uint32 Rays=0;
        auto SwimOrFly=[&](const FSchool& School,bool Water)
        {
            // V formations trail the lead animal. Each follower traverses
            // its own ellipse, with a different stroke and glide phase.
            for(int32 I=0;I<5;++I)
            {
                const double Side=(I%2?1.:-1.)*((I+1)/2);
                const double T=School.Phase+Time*School.Speed*(Water?.36:.154)-FMath::Abs(Side)*.162;
                const double A=(Water?1250.:7700.)+Side*(Water?148.:815.);
                const double B=A*(.68+.13*FMath::Sin(School.Phase));
                const double C=FMath::Cos(T),S=FMath::Sin(T);
                const FVector Up=(School.Origin+School.X*(A*C)+School.Y*(B*S)).GetSafeNormal();
                const double Floor=Voyager::TerrainHeight(System,Planet,Up);
                if(Water&&Floor>Voyager::SeaLevel-BedClearance)continue;
                const double Rhythm=Time*School.Speed+School.Phase*7.+I*1.35;
                double Pitch,Level;
                if(Water)
                {
                    // A staggered, short breach every few turns. The tangent
                    // to the arc controls nose-up launch and nose-down entry.
                    const double Launch=Rhythm*.405;
                    const double Lift=FMath::Max(0.,(FMath::Cos(Launch)-.92)*12.5);
                    Level=Voyager::SeaLevel-116.+42.*FMath::Sin(Rhythm)+Lift*Lift*305.;
                    Pitch=FMath::Atan2(42.*FMath::Cos(Rhythm)-3088.*Lift*FMath::Sin(Launch),A*.36);
                }
                else
                {
                    Level=FMath::Max(Floor,Ocean?Voyager::SeaLevel:Floor)+School.Height+
                        950.*FMath::Sin(T*2.)+Side*245.+215.*FMath::Sin(Rhythm*.9);
                    Pitch=.08*FMath::Cos(2.*T);
                }
                const FVector Position=Centre+Up*(Radius+Level);
                const FVector Tangent=(School.Y*(B*C)-School.X*(A*S)).GetSafeNormal();
                const FVector Right=Up.Cross(Tangent).GetSafeNormal();
                const FVector X=(Tangent*FMath::Cos(Pitch)+Up*FMath::Sin(Pitch)).GetSafeNormal();
                const double Roll=(Water?.18:.37)+.16*FMath::Sin(T*2.);
                const FVector Y=Right*FMath::Cos(Roll)-X.Cross(Right)*FMath::Sin(Roll);
                const double Scale=School.Scale*(I==0?1.19:1.-I*.037)*(Water?71.:97.);
                FForm Form{Coat,Marking,Position-Anchor,X*Scale,Y*Scale,X.Cross(Y)*Scale};
                if(Water)
                {
                    const bool Ray=School.Broad&&I<2;
                    if(Ray)Rays|=1u<<Swimmers.Num();
                    Swimmers.Add(Position);
                    const double Wave=FMath::Sin(Rhythm*(Ray?3.6:8.3));
                    Form.Body(true,Wave);Form.Swimmer(Wave,Ray);
                }
                else
                {
                    Flyers.Add(Position);
                    const double Stroke=Rhythm*(School.Broad?6.1:9.4);
                    const double Effort=.08+.92*FMath::SmoothStep(-.3,.4,FMath::Sin(.89*Rhythm));
                    Form.Body(false,0.);
                    Form.Glider(Effort*FMath::Sin(Stroke),Effort*FMath::Sin(Stroke-.72),School.Broad);
                }
            }
        };
        for(const auto& School:Flocks)SwimOrFly(School,false);
        if(NearSea)for(const auto& School:Shoals)SwimOrFly(School,true);
        const bool Changed=LastBirds!=Flyers.Num()||LastRays!=Rays;
        Coat.Upload(Mesh,0,Changed);Marking.Upload(Mesh,1,Changed);
        LastBirds=Flyers.Num();LastRays=Rays;
    }
};

void AVoyagerWildlifeManager::StartAmbient()
{
    Ambient=MakeShared<FVoyagerAmbientFauna>();
    FTimerManagerTimerParameters Params;
    Params.bLoop=true;Params.bMaxOncePerFrame=true;
    GetWorldTimerManager().SetTimer(AmbientTimer,this,&AVoyagerWildlifeManager::UpdateAmbient,1.f/30.f,Params);
}

void AVoyagerWildlifeManager::UpdateAmbient()
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    const auto* PC=GetWorld()->GetFirstPlayerController();
    const APawn* Viewer=PC?PC->GetPawn().Get():nullptr;
    auto& Batch=*Ambient;
    auto Hide=[&]()
    {
        if(FaunaMesh&&FaunaMesh->IsVisible())FaunaMesh->SetVisibility(false);
        Batch.Swimmers.Reset();Batch.Flyers.Reset();Batch.Planet=INDEX_NONE;
    };
    if(!Viewer||!State||State->bTransitioning){Hide();return;}
    const FVector Eye=Viewer->GetActorLocation();
    const int32 System=State->SystemSeed,Planet=Voyager::NearestPlanet(System,Eye);
    const FVector Centre=Voyager::PlanetCenter(System,Planet);
    const double Radius=Voyager::PlanetRadius(System,Planet);
    const double Height=(Eye-Centre).Size()-Radius;
    if(Height>Voyager::AtmosphereHeight){Hide();return;}
    const FVector Unit=(Eye-Centre).GetSafeNormal();
    const bool Ocean=Voyager::HasOcean(System,Planet);
    const double Floor=Voyager::TerrainHeight(System,Planet,Unit);
    if(Height-FMath::Max(Floor,Ocean?Voyager::SeaLevel:Floor)>45000.||Height<Floor-1600.){Hide();return;}
    if(!FaunaMesh)
    {
        FaunaMesh=NewObject<UProceduralMeshComponent>(this);
        FaunaMesh->SetupAttachment(GetRootComponent());
        FaunaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        FaunaMesh->SetGenerateOverlapEvents(false);
        FaunaMesh->SetCanEverAffectNavigation(false);
        FaunaMesh->SetCastShadow(false);
        FaunaMesh->bVisibleInRealTimeSkyCaptures=false;
        auto* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_Surface.M_Surface"));
        if(Surface)for(int32 I=0;I<2;++I)FaunaMesh->SetMaterial(I,UMaterialInstanceDynamic::Create(Surface,this));
        FaunaMesh->RegisterComponent();
    }
    const bool NewWorld=Batch.System!=System||Batch.Planet!=Planet;
    if(NewWorld)
    {
        static const FLinearColor Back[]={{.04f,.16f,.18f},{.33f,.085f,.03f},{.11f,.17f,.29f},{.10f,.062f,.054f},{.16f,.063f,.27f}};
        static const FLinearColor Edge[]={{.94f,.59f,.19f},{.87f,.71f,.51f},{.83f,.90f,.98f},{.95f,.26f,.052f},{.29f,.82f,.65f}};
        const int32 Biome=Voyager::Biome(System,Planet);
        for(int32 I=0;I<2;++I)
            if(auto* Mat=Cast<UMaterialInstanceDynamic>(FaunaMesh->GetMaterial(I)))
                Mat->SetVectorParameterValue(TEXT("Tint"),I?Edge[Biome]:Back[Biome]);
        Batch.System=System;Batch.Planet=Planet;
    }
    const bool NearSea=Ocean&&FMath::Abs(Height-Voyager::SeaLevel)<14800.;
    if(NewWorld||FVector::DistSquared(Batch.Anchor,Eye)>FMath::Square(NearSea?1700.:6200.)||NearSea!=Batch.bNearSea)
    {
        Batch.Anchor=Eye;Batch.bNearSea=NearSea;
        FaunaMesh->SetWorldLocation(Eye);
        VoyagerFauna::Routes(System,Planet,Unit,false,Batch.Flocks);
        if(NearSea)VoyagerFauna::Routes(System,Planet,Unit,true,Batch.Shoals);
    }
    if(Batch.Flocks.IsEmpty()&&(!NearSea||Batch.Shoals.IsEmpty()))
    {
        Batch.Flyers.Reset();Batch.Swimmers.Reset();
        if(FaunaMesh->IsVisible())FaunaMesh->SetVisibility(false);
        return;
    }
    if(!FaunaMesh->IsVisible())FaunaMesh->SetVisibility(true);
    Batch.Draw(FaunaMesh,State->GetServerWorldTimeSeconds(),NearSea);
}

static bool NearestSubject(const TArray<FVector>& Animals,const FVector& From,FVector& Out)
{
    if(Animals.IsEmpty())return false;
    Out=Animals[0];
    for(const auto& At:Animals)if(FVector::DistSquared(From,At)<FVector::DistSquared(From,Out))Out=At;
    return true;
}
int32 AVoyagerWildlifeManager::ActiveFlyerCount() const{return Ambient?Ambient->Flyers.Num():0;}
int32 AVoyagerWildlifeManager::ActiveSwimmerCount() const{return Ambient?Ambient->Swimmers.Num():0;}
bool AVoyagerWildlifeManager::NearestFlyerLocation(const FVector& From,FVector& Out) const
{return Ambient&&NearestSubject(Ambient->Flyers,From,Out);}
bool AVoyagerWildlifeManager::NearestSwimmerLocation(const FVector& From,FVector& Out) const
{return Ambient&&NearestSubject(Ambient->Swimmers,From,Out);}
