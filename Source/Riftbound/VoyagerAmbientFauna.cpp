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

    // Species share the same joint layout. Proportions, markings and flight
    // strokes are selected per climate, then varied per seeded formation.
    struct FPlumage
    {
        double Reach,Chord,Sweep,Fork,Bill,Beats;
        FColor Back,Breast,Flash;
    };
    // Pigments are linear. Sky silhouettes have pale underwings, with a
    // dark trailing edge and a coloured shoulder visible in a bank.
    constexpr FPlumage Plumage[]={
        {3.15,1.00,.63,.52,.34,8.6,{10,56,58},{189,159,104},{232,126,32}}, // forest kite
        {3.38,.78,1.04,.22,.49,7.4,{90,35,14},{216,172,105},{26,48,59}},  // dune sicklewing
        {3.70,.97,.29,.09,.42,6.2,{73,96,132},{216,226,235},{20,32,51}},  // ice petrel
        {2.84,1.31,.47,.05,.24,6.7,{27,23,21},{99,79,67},{208,65,20}},    // ash vulture
        {2.69,.94,.86,.81,.29,10.2,{51,20,76},{148,128,176},{48,204,156}} // violet streamer
    };
    struct FSchool
    {
        FVector Origin,X,Y;
        double Phase,Speed,Scale,Height;
        bool Broad;
        uint32 Seed;
    };

    struct FBatch
    {
        TArray<FVector> V,N;
        TArray<FVector2D> UV,Finish;
        TArray<FProcMeshTangent> Tangents;
        TArray<FColor> Pigments;
        TArray<int32> Tri;
        void Reset()
        {
            V.Reset();N.Reset();UV.Reset();Finish.Reset();
            Tangents.Reset();Pigments.Reset();Tri.Reset();
        }
        void Point(FVector P,FVector Normal,FVector Tangent,FVector2D Coord,FColor Dye,FVector2D Surface)
        {
            V.Add(P);N.Add(Normal);Tangents.Emplace(Tangent,false);
            UV.Add(Coord);Finish.Add(Surface);Pigments.Add(Dye);
        }
        void Upload(UProceduralMeshComponent* Mesh,int32 Section,bool Changed)
        {
            if(V.IsEmpty()){Mesh->SetMeshSectionVisible(Section,false);return;}
            const auto* Existing=Mesh->GetProcMeshSection(Section);
            if(!Changed&&Existing&&Existing->ProcVertexBuffer.Num()==V.Num()&&Existing->ProcIndexBuffer.Num()==Tri.Num())
                Mesh->UpdateMeshSection(Section,V,N,UV,Finish,{},{},Pigments,Tangents);
            else Mesh->CreateMeshSection(Section,V,Tri,N,UV,Finish,{},{},Pigments,Tangents,false);
            if(!Mesh->IsMeshSectionVisible(Section))Mesh->SetMeshSectionVisible(Section,true);
        }
        // A feather or fin has two faces with opposite normals. Keep the
        // same order throughout the stroke so UpdateMeshSection stays valid.
        void Blade(FVector A,FVector B,FVector C,FColor Root,FColor Tip)
        {
            const FVector Normal=(C-A).Cross(B-A).GetSafeNormal();
            const FVector Axis=(C-(A+B)*.5).GetSafeNormal();
            for(const double Sign:{1.,-1.})
            {
                const int32 I=V.Num();
                Point(A,Normal*Sign,Axis,{0.,0.},Root,{.3,.48});
                Point(B,Normal*Sign,Axis,{0.,.46},Root,{.3,.48});
                Point(C,Normal*Sign,Axis,{1.,.23},Tip,{.4,.55});
                if(Sign>0.)Tri.Append({I,I+1,I+2});
                else Tri.Append({I,I+2,I+1});
            }
        }
    };

    struct FForm
    {
        FBatch& Coat;
        FBatch& Marking;
        FVector Origin,X,Y,Z;
        const FPlumage& Type;
        FColor Back,Breast,Flash;
        int32 Climate;
        static constexpr FColor Ink={4,6,9};
        FVector At(double A,double B,double C)const{return Origin+X*A+Y*B+Z*C;}

        // Each cross-section has a crown and a belly. The head rises above
        // the neck of the bird, while a ray has a wide, flattened chest.
        void Body(bool Marine,bool Ray,double Wave)
        {
            constexpr double Span[]={.88,.74,.56,.37,.17,-.1,-.46,-.74,-1.,-1.22};
            constexpr double Bird[]={.05,.143,.139,.127,.215,.246,.206,.132,.088,.039};
            constexpr double Fish[]={.046,.144,.203,.232,.242,.227,.178,.117,.062,.036};
            constexpr double Arch[]={.22,.24,.22,.13,.04,.0,-.014,-.03,-.03,-.016};
            constexpr double Side[]={1.,.7071,0.,-.7071,-1.,-.7071,0.,.7071};
            const double Depth=Ray?.69:Marine?(Climate==4?.92:1.36):1.;
            const double Beam=Ray?1.93:Marine?(Climate==2?1.23:.92):Type.Chord*.4+.6;
            const int32 Base=Coat.V.Num();
            const auto* Width=Marine?Fish:Bird;
            const FVector2D Surface=Marine?FVector2D(-.28,.29):FVector2D(.36,.55);
            for(int32 I=0;I<10;++I)
            {
                const double D=Span[I],W=Width[I];
                const double Drift=Marine?Wave*FMath::Square(FMath::Min(0.,D))*.15:0.;
                const double Rise=Marine?0.:Arch[I];
                const int32 Next=FMath::Min(I+1,9),Prev=FMath::Max(I-1,0);
                const double Slope=(Width[Next]-Width[Prev])/(Span[Prev]-Span[Next]);
                const bool Bar=Marine?(I==3||I==6||I==8):I==2;
                for(int32 J=0;J<8;++J)
                {
                    const double U=Side[J],H=Side[(J+6)%8];
                    const FVector Normal=(X*Slope+Y*(U/Beam)+Z*(H/Depth)).GetSafeNormal();
                    const FVector Tangent=FVector::VectorPlaneProject(X,Normal).GetSafeNormal();
                    FColor Dye=H<0.?Breast:Back;
                    if(H==0.)Dye=Bar?Ink:Flash;
                    else if(Bar&&H>0.)Dye=Marine?Ink:Flash;
                    if(!Marine&&I==0)Dye=Flash;
                    Coat.Point(At(D,Drift+U*W*Beam,Rise+H*W*Depth),Normal,Tangent,
                        {D*1.85,(1.-U)*.5},Dye,Surface);
                    if(!I)continue;
                    const int32 K=Base+(I-1)*8+J,L=Base+(I-1)*8+(J+1)%8;
                    Coat.Tri.Append({K,L,K+8,L,L+8,K+8});
                }
            }
            // Close both ends with a projecting beak/snout and a tail root.
            for(int32 End:{0,9})
            {
                const int32 Tip=Coat.V.Num();
                const double D=End?-1.26:Marine?.96:.88+Type.Bill;
                const FVector P=At(D,End&&Marine?Wave*.24:0.,End||Marine?0.:.15);
                Coat.Point(P,End?-X.GetSafeNormal():X.GetSafeNormal(),Y.GetSafeNormal(),
                    {D*1.85,.5},End?Back:Ink,Surface);
                for(int32 J=0;J<8;++J)
                {
                    const int32 K=Base+End*8+J,L=Base+End*8+(J+1)%8;
                    if(End)Coat.Tri.Append({Tip,K,L});
                    else Coat.Tri.Append({Tip,L,K});
                }
            }
            for(double S:{-1.,1.})
            {
                const FVector Eye=At(.69,S*(Marine?.17:.145)*Beam,Marine?.03:.257);
                const FVector A=Eye+X*.047,B=Eye-X*.047;
                Marking.Blade(A,B,Eye+Z*.046,Ink,Ink);
                Marking.Blade(B,A,Eye-Z*.046,Ink,Ink);
            }
        }

        // Cambered wings use three chord samples along five moving ribs.
        // The wrist lags the elbow. Split primaries fan out on the glide.
        void Glider(double Beat,double Glide,bool Broad)
        {
            const double Elbow=.13+Beat*.72;
            const double Tip=Elbow+.2+Glide*1.01;
            const double Reach=Type.Reach*(Broad?1.:.86)-.34*FMath::Abs(Beat);
            const double Chord=Type.Chord*(Broad?1.12:.89);
            const double Stream=Type.Fork*(Broad?.77:1.1);
            const double Stations[]={.0,.31,.56,.76,.91};
            const double Leading[]={.26,.43,.42,.28-Type.Sweep*.27,.19-Type.Sweep*.78};
            const double Heights[]={.08,Elbow*.71,Elbow,Elbow*.39+Tip*.61,Tip};
            const double Widths[]={.68,1.,.92,.65,.31};
            for(double S:{-1.,1.})
            {
                FVector LastFront,LastRear;
                for(int32 Face=0;Face<2;++Face)
                {
                    const double Sign=Face?-1.:1.;
                    for(int32 K=0;K<5;++K)
                    {
                        const int32 Prev=FMath::Max(0,K-1),Next=FMath::Min(4,K+1);
                        const FVector SpanAxis=Y*(S*Reach*(Stations[Next]-Stations[Prev]))+Z*(Heights[Next]-Heights[Prev]);
                        const FVector Normal=X.Cross(SpanAxis).GetSafeNormal()*S;
                        const FColor Base=Face?Breast:Back;
                        for(int32 J=0;J<3;++J)
                        {
                            const double T=J*.5;
                            const double Camber=(J==1?.057:J==2?-.12:0.)*Widths[K];
                            const FVector P=At(Leading[K]-Widths[K]*Chord*T,S*Reach*Stations[K],Heights[K]+Camber);
                            const int32 L=Coat.V.Num();
                            const FColor Dye=K==4?Ink:J==2?(K==2?Flash:Back):K==3?Flash:Base;
                            const FVector N=(Normal+X.GetSafeNormal()*(.07-T*.28)).GetSafeNormal()*Sign;
                            Coat.Point(P,N,SpanAxis.GetSafeNormal(),{Stations[K]*5.,T*2.},Dye,{.43,.58});
                            if(K==4&&J==0)LastFront=P;
                            if(K==4&&J==2)LastRear=P;
                            if(J&&K)
                            {
                                if(Sign*S>0.)Coat.Tri.Append({L-4,L-3,L-1,L-1,L-3,L});
                                else Coat.Tri.Append({L-4,L-1,L-3,L-1,L,L-3});
                            }
                        }
                    }
                }
                for(int32 K=0;K<4;++K)
                {
                    const double T=K*.25;
                    const FVector Start=FMath::Lerp(LastFront,LastRear,T);
                    const FVector End=FMath::Lerp(LastFront,LastRear,T+.25);
                    const FVector Feather=At(.12-Type.Sweep-.44*T,S*(Reach+.18-.35*T),Tip+.12-.24*T);
                    Marking.Blade(Start,End,Feather,Ink,K==1?Flash:Ink);
                }
                const FVector Outer=At(-1.51-Stream,S*.44,-.07-.14*Beat);
                const FVector Centre=At(-1.63,0.,-.06-.14*Beat);
                Coat.Blade(At(-.73,0.,0.),At(-1.01,S*.09,-.022),Outer,Back,Flash);
                Marking.Blade(At(-1.01,S*.09,-.022),Centre,Outer,Back,Ink);
                Marking.Blade(At(-1.01,S*.09,-.022),At(-1.01,0.,-.022),Centre,Back,Back);
            }
        }

        void Swimmer(double Wave,double TipWave,bool Ray)
        {
            const FVector Tail=At(-1.19,Wave*.218,0);
            const double Sweep=Climate==4?.42:Climate==2?.16:.27;
            for(double S:{-1.,1.})
            {
                const FVector Tip=At(-1.41-Sweep,TipWave*.43,S*(Ray?.17:Climate==2?.61:.43));
                Marking.Blade(Tail,At(-1.30,Wave*.27,S*.16),Tip,Back,Flash);
                Marking.Blade(Tail,Tip,At(-1.43,TipWave*.34,0),Flash,Ink);
                const double Reach=Ray?(Climate==2?1.31:1.56):Climate==4?.86:.59;
                const FVector Root=At(.43,S*.13,.05),Rear=At(-.49,S*.12,0.);
                const FVector Front=At(.28,S*Reach*.55,Ray?.28*Wave:.02);
                const FVector Fin=At(Ray?-.42:-.62,S*Reach,Ray?.55*TipWave:-.18+.09*Wave);
                Coat.Blade(Root,Front,Rear,Back,Back);
                Coat.Blade(Front,Fin,Rear,Back,Flash);
                Marking.Blade(Rear,Fin,At(Ray?-.92:-.75,S*.25,-.045),Ink,Flash);
            }
            const double Height=Ray?.22:Climate==4?.72:.57;
            Marking.Blade(At(.19,0.,Height*.38),At(-.41,0.,Height),At(-.57,0.,Height*.23),Back,Flash);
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
                         R.FRandRange(.76f,1.28f),R.FRandRange(3300.f,10100.f),Broad,Seed});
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

    void Draw(UProceduralMeshComponent* Mesh,double Time,bool NearSea)
    {
        using namespace VoyagerFauna;
        Coat.Reset();Marking.Reset();Flyers.Reset();Swimmers.Reset();
        const FVector Centre=Voyager::PlanetCenter(System,Planet);
        const double Radius=Voyager::PlanetRadius(System,Planet);
        const bool Ocean=Voyager::HasOcean(System,Planet);
        const int32 Climate=Voyager::Biome(System,Planet);
        const FPlumage& Type=Plumage[Climate];
        auto SwimOrFly=[&](const FSchool& School,bool Water)
        {
            // One livery per formation. Reef fish, icewater fish and the
            // violet shoals use cooler backs than the local birds.
            const auto Base=Type.Back.ReinterpretAsLinear();
            const auto Flash=Type.Flash.ReinterpretAsLinear();
            const float Variant=.04f*float((School.Seed>>12)&7u);
            const auto Dorsal=Water?FMath::Lerp(Base,FLinearColor(.018f,.091f,.127f),.58f):Base;
            const FColor Stripe=FMath::Lerp(Flash,Type.Breast.ReinterpretAsLinear(),Variant).ToFColor(false);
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
                const bool Ray=Water&&School.Broad&&I<2;
                const double OrbitSpeed=FMath::Sqrt(A*A*S*S+B*B*C*C);
                double Pitch,Level;
                if(Water)
                {
                    // A staggered, short breach every few turns. The tangent
                    // to the arc controls nose-up launch and nose-down entry.
                    const double Launch=Rhythm*.405;
                    const double Lift=FMath::Max(0.,(FMath::Cos(Launch)-.92)*12.5);
                    Level=Voyager::SeaLevel-116.+42.*FMath::Sin(Rhythm)+Lift*Lift*305.;
                    Pitch=FMath::Atan2(42.*FMath::Cos(Rhythm)-3088.*Lift*FMath::Sin(Launch),OrbitSpeed*.36);
                }
                else
                {
                    Level=FMath::Max(Floor,Ocean?Voyager::SeaLevel:Floor)+School.Height+
                        950.*FMath::Sin(T*2.)+Side*245.+215.*FMath::Sin(Rhythm*.9);
                    Pitch=FMath::Atan2(292.6*FMath::Cos(2.*T)+193.5*FMath::Cos(.9*Rhythm),OrbitSpeed*.154);
                }
                const FVector Position=Centre+Up*(Radius+Level);
                const FVector Tangent=(School.Y*(B*C)-School.X*(A*S)).GetSafeNormal();
                const FVector Right=Up.Cross(Tangent).GetSafeNormal();
                const FVector X=(Tangent*FMath::Cos(Pitch)+Up*FMath::Sin(Pitch)).GetSafeNormal();
                // Bank into turns. A longer wing spans a shallower arc.
                const double Turn=A*B/(OrbitSpeed*OrbitSpeed);
                const double Roll=Water?.14*Turn+.085*FMath::Sin(Rhythm*1.7):
                    (.28+.09*FMath::Sin(2.*T))*FMath::Clamp(Turn,.51,1.73);
                const FVector Y=Right*FMath::Cos(Roll)-X.Cross(Right)*FMath::Sin(Roll);
                const double Scale=School.Scale*(I==0?1.19:1.-I*.037)*(Water?71.:97.);
                const float Mottle=.035f*float((School.Seed>>(I*3))&3u);
                const FColor Mantle=FMath::Lerp(Dorsal,Flash,Mottle).ToFColor(false);
                FForm Form{Coat,Marking,Position-Anchor,X*Scale,Y*Scale,X.Cross(Y)*Scale,
                           Type,Mantle,Type.Breast,Stripe,Climate};
                if(Water)
                {
                    Swimmers.Add(Position);
                    const double Stroke=Rhythm*(Ray?3.6:Climate==2?6.9:8.3);
                    const double Wave=FMath::Sin(Stroke);
                    Form.Body(true,Ray,Wave);Form.Swimmer(Wave,FMath::Sin(Stroke-.65),Ray);
                }
                else
                {
                    Flyers.Add(Position);
                    const double Stroke=Rhythm*Type.Beats*(School.Broad?.84:1.06);
                    const double Effort=.08+.92*FMath::SmoothStep(-.3,.4,FMath::Sin(.89*Rhythm));
                    Form.Body(false,false,0.);
                    Form.Glider(Effort*FMath::Sin(Stroke),Effort*FMath::Sin(Stroke-.72),School.Broad);
                }
            }
        };
        for(const auto& School:Flocks)SwimOrFly(School,false);
        if(NearSea)for(const auto& School:Shoals)SwimOrFly(School,true);
        // Wings and fins differ in index layout. Each family uses invariant
        // topology across climates, strokes and markings.
        const bool Changed=LastBirds!=Flyers.Num();
        Coat.Upload(Mesh,0,Changed);Marking.Upload(Mesh,1,Changed);
        LastBirds=Flyers.Num();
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
        if(auto* Coat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_FieldCoat.M_FieldCoat")))
        {
            FaunaMesh->SetMaterial(0,Coat);
            FaunaMesh->SetMaterial(1,Coat);
        }
        else if(auto* Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_Surface.M_Surface")))
            for(int32 I=0;I<2;++I)FaunaMesh->SetMaterial(I,UMaterialInstanceDynamic::Create(Surface,this));
        FaunaMesh->RegisterComponent();
    }
    const bool NewWorld=Batch.System!=System||Batch.Planet!=Planet;
    if(NewWorld)
    {
        const auto& Pattern=VoyagerFauna::Plumage[Voyager::Biome(System,Planet)];
        for(int32 I=0;I<2;++I)
            if(auto* Mat=Cast<UMaterialInstanceDynamic>(FaunaMesh->GetMaterial(I)))
                Mat->SetVectorParameterValue(TEXT("Tint"),(I?Pattern.Flash:Pattern.Back).ReinterpretAsLinear());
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
