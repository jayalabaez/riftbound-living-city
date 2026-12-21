// Opt-in isolated terrain, wildlife, water and flight regression.
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerWorld.h"
#include "VoyagerWildlife.h"
#include "VoyagerVegetation.h"
#include "VoyagerLanding.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerWildAudit
{
    using namespace Voyager;
    enum class EView : uint8 { Range, Bay, School, Meadow, Flock, Mesa, Caldera, Crater, Fungal, Canopy, HighForest, Count };
    const TCHAR* Names[]={TEXT("IceRange"),TEXT("Inlet"),TEXT("Shoal"),TEXT("Meadow"),TEXT("Flock"),TEXT("Mesa"),TEXT("Caldera"),TEXT("Crater"),TEXT("Mycelium"),TEXT("Canopy"),TEXT("HighForest")};
    static_assert(UE_ARRAY_COUNT(Names)==int32(EView::Count));

    // Test separated generators and revisit each after changing the cache's seed.
    bool VerifyFields()
    {
        for(int32 S:{1,42,700001,2147483647})
        {
            for(int32 P=0;P<PlanetCount;++P)
            {
                const double Radius=PlanetRadius(S,P);
                double Bottom=0,Top=0;
                int32 Water=0;
                const FVector Peak=SummitDirection(S,P);
                const auto Height=[&](FVector D){return TerrainHeight(S,P,D);};
                // The capital has an engineered channel beside the landing site.
                const double Pole=Height(FVector::UpVector);
                if(IsCityPlanet(S,P)?(Pole>0.||Pole<-2800.):Pole!=0.)return false;
                if(CitySiteCount(S,P)==3)for(int32 Site=1;Site<=2;++Site)
                    if(Height(OutpostDirection(S,P,Site))!=0.)return false;
                for(int32 I=0;I<1536;++I)
                {
                    const double Z=(I+.5)/768.-1.,L=FMath::Sqrt(1.-Z*Z);
                    const FVector D(L*FMath::Cos(2.399963*I),L*FMath::Sin(2.399963*I),Z);
                    const double H=Height(D);
                    if(!FMath::IsFinite(H)||FMath::Abs(H)>222000.)return false;
                    if(H<SeaLevel)++Water;
                    Bottom=FMath::Min(Bottom,H);Top=FMath::Max(Top,H);
                    if(I%127==0)
                    {
                        TerrainHeight(S==1?2:1,P,D);
                        const double Error=FMath::Abs(SurfaceAltitude(S,P,SurfacePoint(S,P,D,264.))-264.);
                        if(Height(D)!=H||Error>.2)
                        {
                            UE_LOG(LogTemp,Error,TEXT("VOYAGER WILD radial seed=%d p=%d n=%d err=%.4f repeat=%.4f"),S,P,I,Error,Height(D)-H);
                            return false;
                        }
                    }
                }
                const bool Wet=HasOcean(S,P);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER WILD FIELD seed=%d planet=%d family=%d low_m=%.1f high_m=%.1f wet_pct=%.1f summit_m=%.1f"),
                       S,P,Biome(S,P),Bottom*.01,Top*.01,Wet?Water/15.36:0.,Height(Peak)*.01);
                if(Top-Bottom<78000.||Height(Peak)<40000.)return false;
                if(Wet&&(Water<40||Water>1450||Height(BayDirection(S,P))>SeaLevel-6000.))return false;
                if(Biome(S,P)==3)
                {
                    double Lip=0.;
                    for(int32 I=0;I<16;++I)
                    {
                        const FVector D=Peak*Radius+FVector(FMath::Cos(I*.392699),FMath::Sin(I*.392699),0.)*53000.;
                        Lip=FMath::Max(Lip,Height(D));
                    }
                    if(Lip-Height(Peak)<16000.)return false;
                }
            }
        }
        return true;
    }

    struct FSurvey
    {
        TWeakObjectPtr<ACameraActor> Camera;
        TWeakObjectPtr<AVoyagerShip> Ship;
        TWeakObjectPtr<AVoyagerWildlifeManager> Animals;
        TWeakObjectPtr<AVoyagerVegetation> Plants;
        int32 System=0,Planet=0,Index=0;
        bool Placed=false,Done=false,Timing=false,ForestBaseline=false,ForestOnly=false;
        FString Folder;
        FVector Eye,Target,First;
        double Start=0,Last=0;
        TArray<double> Samples;
        void Fail(const TCHAR* Message)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER WILD FAIL scene=%d reason=%s"),Index,Message);
            Done=true;FPlatformMisc::RequestExit(false);
        }
        void Place()
        {
            const EView View=EView(Index);
            constexpr int32 Families[]={2,0,0,0,0,1,3,3,4,0,0};
            static_assert(UE_ARRAY_COUNT(Families)==int32(EView::Count));
            for(int32 P=0;P<PlanetCount;++P)if(Biome(System,P)==Families[Index])Planet=P;
            const FVector Peak=SummitDirection(System,Planet);
            const FVector Bay=BayDirection(System,Planet);
            const double R=PlanetRadius(System,Planet);
            constexpr double SchoolHeight=1280.;
            const FVector C=PlanetCenter(System,Planet);
            auto Ground=[&](FVector D,double H){return SurfacePoint(System,Planet,D,H);};
            const FVector Side=Voyager::TangentRotation(Peak,FVector(.6,1.,0)).Vector();
            const FVector BaySide=Voyager::TangentRotation(Bay,FVector(-.65,-.76,0)).Vector();
            Target=Ground(Peak,0.);
            Eye=Ground(Peak-Side*(315000./R),92000.);
            if(View==EView::Bay||View==EView::Fungal)
            {
                auto Along=[&](double X){return (Bay*R+BaySide*X).GetSafeNormal();};
                double A=0.,B=10000.;
                while(B<460000.&&TerrainHeight(System,Planet,Along(B))<=SeaLevel){A=B;B+=10000.;}
                for(int32 I=0;I<16;++I)
                {
                    const double X=(A+B)*.5;
                    if(TerrainHeight(System,Planet,Along(X))<=SeaLevel)A=X;else B=X;
                }
                Eye=C+Along(A-24000.)*(R+SeaLevel+7400.);
                Target=C+(Bay*R+BaySide*(A-19800.)+Bay.Cross(BaySide)*37000.).GetSafeNormal()*(R+SeaLevel-2500.);
            }
            if(View==EView::School)
            {
                Eye=C+Bay*(R+SeaLevel+SchoolHeight);
                Target=Eye-Bay*850.+BaySide*1100.;
            }
            if(View==EView::Flock)
            {
                const FVector D=FVector(-20100.,-17900.,R).GetSafeNormal();
                Eye=Ground(D,4900.);
                Target=Ground(Peak,4500.);
            }
            if(View==EView::Meadow)
            {
                // Look into the trees from the edge of the protected landing
                // clearing. Even a mature tree cannot engulf this camera.
                const FVector D=FVector(-2320.,-1960.,R).GetSafeNormal();
                Eye=Ground(D,185.);
                Target=Ground(FVector(-10700.,-10500.,R).GetSafeNormal(),650.);
            }
            if(View==EView::Canopy)
            {
                // Same loaded forest as Meadow. At 320 m the trees are small
                // enough for the final tier, directly under the survey ship.
                const FVector D=FVector(-20100.,-17900.,R).GetSafeNormal();
                Eye=Ground(D,32000.);
                Target=Ground(D,0.)+TangentRotation(D).Vector()*2500.;
            }
            if(View==EView::HighForest)
            {
                // Keep the meadow directly beneath the ship, above the old
                // 850 m cutoff. Aim beyond the former 650 m streaming radius.
                const FVector D=FVector(-20100.,-17900.,R).GetSafeNormal();
                Eye=Ground(D,115000.);
                Target=Ground(D,0.)+TangentRotation(D,-FVector::ForwardVector).Vector()*85000.;
            }
            if(View==EView::Crater)
            {
                Eye=Target-Side*43100.+Peak*96500.;
                Target+=Peak*6500.;
            }
            if(View==EView::Caldera||View==EView::Mesa)
            {
                Eye=C+(Peak*R-Side*(View==EView::Caldera?213000.:411000.)).GetSafeNormal()*(R+(View==EView::Caldera?307000.:153000.));
                Target+=Peak*(View==EView::Caldera?18000.:-25200.);
            }
            const FVector Up=(Eye-C).GetSafeNormal();
            if(FlightAltitude(System,Planet,Eye)<80.){Fail(TEXT("POSITION_BELOW_SURFACE"));return;}
            Ship->ResetFlight(Eye,TangentRotation(Up,Target-Eye),false);
            Ship->SetActorHiddenInGame(true);
            Camera->SetActorLocationAndRotation(View==EView::Canopy ? Eye-Up*27500. : Eye,FRotationMatrix::MakeFromXZ(Target-Eye,Up).Rotator());
            Camera->GetCameraComponent()->SetFieldOfView(View==EView::Flock?43.f:View==EView::School?67.f:76.f);
            if(View==EView::School)
            {
                FVector Site;FRotator Heading;FString Why;
                if(VoyagerLanding::FindLanding(Ship.Get(),Site,Heading,Why)||!Why.StartsWith(TEXT("Open water"))||
                   FMath::Abs(Ship->SurfaceAltitude()-SchoolHeight)>1.){Fail(TEXT("SEA_LEVEL_LANDING"));return;}
            }
            First=FVector::ZeroVector;
            Placed=true;Start=Last=FPlatformTime::Seconds();Samples.Reset();
        }
        // Sample only after the timed interval. This bounds-checks the actual
        // draw candidates. Inspect the screenshot separately for occlusion.
        int32 FarTreesInFrame() const
        {
            const auto* Lens=Camera->GetCameraComponent();
            const double HalfWidth=FMath::Tan(FMath::DegreesToRadians(.5*Lens->FieldOfView));
            const double HalfHeight=HalfWidth/Lens->AspectRatio;
            const FVector Up=SurfaceNormal(System,Planet,Eye);
            const FTransform View=Lens->GetComponentTransform();
            TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> Components(Plants.Get());
            int32 Count=0;
            for(auto* Batch : Components)
            {
                if(!Batch->ComponentHasTag(TEXT("DistantCanopy")) || !Batch->IsRegistered() ||
                   !Batch->GetStaticMesh() || !Batch->IsVisible() || Batch->bHiddenInGame)continue;
                if(Batch->GetCollisionEnabled()!=ECollisionEnabled::NoCollision)return -1;
                int32 StartCull,EndCull;
                Batch->GetCullDistances(StartCull,EndCull);
                for(int32 I=0;I<Batch->GetInstanceCount();++I)
                {
                    FTransform Tree;
                    if(!Batch->GetInstanceTransform(I,Tree,true)||Tree.GetScale3D().Z<=0.)continue;
                    const FVector P=View.InverseTransformPositionNoScale(Tree.GetLocation());
                    if(P.X<=0. || FMath::Abs(P.Y)>P.X*HalfWidth || FMath::Abs(P.Z)>P.X*HalfHeight)continue;
                    if(EndCull>0 && P.SizeSquared()>=FMath::Square(double(EndCull)))continue;
                    if(FVector::VectorPlaneProject(Tree.GetLocation()-Eye,Up).SizeSquared()>FMath::Square(65000.))++Count;
                }
            }
            return Count;
        }
        void Observe(UWorld* W)
        {
            if(!Camera.IsValid()||!Ship.IsValid()||!Plants.IsValid()||!Animals.IsValid()){Fail(TEXT("MISSING_RUNTIME_ACTOR"));return;}
            if(!Placed){Place();return;}
            const double Now=FPlatformTime::Seconds(),Elapsed=Now-Start;
            if(EView(Index)==EView::Canopy && Last-Start<3.)
            {
                // Rise through the switch distance, then let temporal history
                // settle. Move the camera only, keeping the streamed cells fixed.
                const FVector Normal=SurfaceNormal(System,Planet,Eye);
                const double Phase=FMath::SmoothStep(0.,2.5,Elapsed);
                Camera->SetActorLocation(Eye-Normal*(1.-Phase)*27500.);
                if (!Timing && Last-Start<1.25 && Elapsed>=1.25)
                    FScreenshotRequest::RequestScreenshot(Folder/TEXT("CanopyApproach.png"),false,false);
            }
            if(Elapsed>3.)Samples.Add((Now-Last)*1000.);
            Last=Now;
            if(Elapsed<2.)return;
            const EView View=EView(Index);
            if(View==EView::School||View==EView::Flock)
            {
                FVector Subject;
                const bool Found=View==EView::School?Animals->NearestSwimmerLocation(Eye,Subject):Animals->NearestFlyerLocation(Eye,Subject);
                if(!Found){if(Elapsed>8.)Fail(TEXT("EMPTY_HABITAT"));return;}
                if(First.IsZero())First=Subject;
                {
                    const FVector Up=SurfaceNormal(System,Planet,Eye);
                    Camera->SetActorRotation(FRotationMatrix::MakeFromXZ(Subject-Eye,Up).Rotator());
                }
                if(Elapsed>5.&&FVector::DistSquared(First,Subject)<100.){Fail(TEXT("STATIC_WILDLIFE"));return;}
            }
            // A slow readback can take longer than the observation window.
            // Wait for two actual intervals instead of accepting a partial run.
            if(Elapsed<5.5||Samples.Num()<2)return;
            if(ForestOnly&&Samples.Num()<24)return;
            const int32 Air=Animals->ActiveFlyerCount(),Sea=Animals->ActiveSwimmerCount();
            const int32 Land=Animals->PopulationOnPlanet(Planet);
            if(Air>20||Sea>20||Land>AVoyagerWildlifeManager::MaximumPopulation||Plants->ActiveCellCount()>160){Fail(TEXT("POPULATION_BOUND"));return;}
            if(View==EView::Meadow&&(!Land||!Plants->ActiveTreeCount()||!Plants->ActiveGrassCount())){Fail(TEXT("EMPTY_FOREST"));return;}
            if(View==EView::Canopy&&!Plants->ActiveTreeCount()){Fail(TEXT("EMPTY_CANOPY"));return;}
            const int32 Distant=Plants->ActiveDistantTreeCount();
            if(Distant<0 || Distant>36000){Fail(TEXT("DISTANT_FOREST_BUDGET"));return;}
            if(View==EView::HighForest)
            {
                if(FMath::Abs(Ship->SurfaceAltitude()-115000.)>100. || Plants->ActiveGrassCount() || Plants->ActiveCollisionCount())
                {Fail(TEXT("HIGH_FOREST_ALTITUDE_OR_GROUND_DETAIL"));return;}
                if(ForestBaseline ? Distant!=0 : Distant<=0)
                {Fail(TEXT("HIGH_FOREST_STREAMING"));return;}
                const int32 InFrame=FarTreesInFrame();
                UE_LOG(LogTemp,Display,TEXT("VOYAGER WILD HIGH_FOREST beyond_650m_in_frustum=%d"),InFrame);
                if(InFrame<0 || InFrame>Distant || (!ForestBaseline && InFrame==0))
                {Fail(TEXT("HIGH_FOREST_CULL_OR_COLLISION"));return;}
            }
            if(View==EView::School&&(!AVoyagerWorld::Find(W)->IsOceanShellVisible(Planet)||Land)){Fail(TEXT("OCEAN_HABITAT"));return;}
            if(View==EView::Crater&&!AVoyagerWorld::Find(W)->IsVentVisible()){Fail(TEXT("MISSING_VENT"));return;}
            Samples.Sort();
            UE_LOG(LogTemp,Display,TEXT("VOYAGER WILD PASS scene=%s planet=%d trees=%d grass=%d ground=%d species=%d flyers=%d swimmers=%d frames=%d p95_ms=%.3f worst_ms=%.3f distant=%d"),
                Names[Index],Planet,Plants->ActiveTreeCount(),Plants->ActiveGrassCount(),Land,Animals->SpeciesPresentCount(),Air,Sea,Samples.Num(),
                Samples[FMath::CeilToInt(Samples.Num()*.95)-1],Samples.Last(),Distant);
            if(!Timing)FScreenshotRequest::RequestScreenshot(Folder/(FString(Names[Index])+TEXT(".png")),false,false);
            Index=ForestOnly&&View==EView::Meadow?int32(EView::Canopy):Index+1;
            Placed=false;
        }
    };
    TUniquePtr<FSurvey> Run;
    void Tick(UWorld* W,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWildAudit"));
        if(!Enabled||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone||W->TimeSeconds<5)return;
        if(!Run)
        {
            auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
            auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
            auto* State=W->GetGameState<AVoyagerState>();
            if(!PC||!GM||!State||!PC->GetPawn())return;
            Run=MakeUnique<FSurvey>();Run->System=State->SystemSeed;
            Run->Timing=FParse::Param(FCommandLine::Get(),TEXT("WildTiming"));
            Run->ForestBaseline=FParse::Param(FCommandLine::Get(),TEXT("ForestBaseline"));
            Run->ForestOnly=FParse::Param(FCommandLine::Get(),TEXT("WildForestOnly"));
            if(Run->ForestOnly)Run->Index=int32(EView::Meadow);
            if(!FParse::Value(FCommandLine::Get(),TEXT("WildOutput="),Run->Folder)||!VerifyFields()){Run->Fail(TEXT("FIELD_CONTRACT"));return;}
            auto* Ship=GM->ShipFor(PC);if(!Ship){Run->Fail(TEXT("NO_SHIP"));return;}
            if(auto* Explorer=Cast<AVoyagerCharacter>(PC->GetPawn()))
            {
                Explorer->SetActorLocation(Ship->GetActorLocation()+FVector(0,0,150),false,nullptr,ETeleportType::TeleportPhysics);
                GM->BoardShip(Explorer);
            }
            if(PC->GetPawn()!=Ship){Run->Fail(TEXT("BOARD_SHIP"));return;}
            Run->Ship=Ship;
            for(TActorIterator<AVoyagerVegetation> It(W);It;++It)Run->Plants=*It;
            for(TActorIterator<AVoyagerWildlifeManager> It(W);It;++It)Run->Animals=*It;
            Run->Camera=W->SpawnActor<ACameraActor>();
            PC->SetViewTarget(Run->Camera.Get());
            if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
        }
        if(Run->Done)return;
        if(Run->Index==int32(EView::Count))
        {
            if(FPlatformTime::Seconds()-Run->Last<.6)return;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER WILD COMPLETE seed=%d"),Run->System);
            Run->Done=true;FPlatformMisc::RequestExit(false);return;
        }
        if(!FScreenshotRequest::IsScreenshotRequested())Run->Observe(W);
    }
    struct FRegister
    {
        FDelegateHandle Handle;
        FRegister(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegister(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
