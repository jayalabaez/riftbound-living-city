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
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GPUProfiler.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "RHIStats.h"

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
            UE_LOG(LogTemp,Display,TEXT("VOYAGER WILD PASS scene=%s planet=%d trees=%d grass=%d ground=%d species=%d flyers=%d swimmers=%d frames=%d p95_ms=%.3f worst_ms=%.3f distant=%d flora=%d"),
                Names[Index],Planet,Plants->ActiveTreeCount(),Plants->ActiveGrassCount(),Land,Animals->SpeciesPresentCount(),Air,Sea,Samples.Num(),
                Samples[FMath::CeilToInt(Samples.Num()*.95)-1],Samples.Last(),Distant,Plants->ActiveFloraCount());
            if(!Timing)FScreenshotRequest::RequestScreenshot(Folder/(FString(Names[Index])+TEXT(".png")),false,false);
            Index=ForestOnly&&View==EView::Meadow?int32(EView::Canopy):Index+1;
            Placed=false;
        }
    };
    // Opt-in route through the garden forest, using the player's ordinary camera,
    // drive, brakes, landing safety checks and disembarkation. Only the initial
    // airborne staging point is placed directly. Record wall intervals between
    // world ticks and buffer all file I/O until after touchdown.
    struct FForestFlight
    {
        enum class ELeg : uint8 { Warmup, LowPass, Approach, Touchdown };
        static const TCHAR* Name(ELeg Leg)
        {
            switch(Leg)
            {
            case ELeg::LowPass:return TEXT("LowPass");
            case ELeg::Approach:return TEXT("Approach");
            case ELeg::Touchdown:return TEXT("Touchdown");
            default:return TEXT("Warmup");
            }
        }
        struct FFrame
        {
            ELeg Leg;
            double Time,Wall,Game,Render,Altitude,Speed,Remaining;
            int32 Trees,Grass,Far;
        };
        struct FTiming {ELeg Leg;int32 ReceivedFrame;double Busy;};
        TArray<FFrame> Frames;
        TArray<FTiming> GPU;
        FRHIGPUFrameTimeHistory::FState History;
        ELeg Leg=ELeg::Warmup;
        FVector Pad=FVector::ZeroVector;
        double Start=0.,Previous=0.,Since=0.;
        bool Headless=false;

        static float Setting(const TCHAR* Key)
        {
            auto* Var=IConsoleManager::Get().FindConsoleVariable(Key);
            return Var?Var->GetFloat():-1.f;
        }

        bool CheckDisplay(const AVoyagerController* PC) const
        {
            if(Headless)return true;
            FVector2D Size=FVector2D::ZeroVector;
            if(GEngine&&GEngine->GameViewport)GEngine->GameViewport->GetViewportSize(Size);
            const float Scale=Setting(TEXT("r.ScreenPercentage")),VSync=Setting(TEXT("r.VSync"));
            const float Dynamic=Setting(TEXT("r.DynamicRes.OperationMode")),Cap=Setting(TEXT("t.MaxFPS"));
            const float Foliage=Setting(TEXT("sg.FoliageQuality")),Texture=Setting(TEXT("sg.TextureQuality"));
            const float Shadows=Setting(TEXT("sg.ShadowQuality")),View=Setting(TEXT("sg.ViewDistanceQuality"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST DISPLAY width=%d height=%d quality=%d scale=%.2f dynamic=%.0f vsync=%.0f cap=%.2f foliage=%.0f textures=%.0f shadows=%.0f view=%.0f rhi=%s adapter=\"%s\" driver=\"%s\" rdg_async=%.0f efficient_async=%d"),
                int32(Size.X),int32(Size.Y),PC->GraphicsLevel,Scale,Dynamic,VSync,Cap,Foliage,Texture,Shadows,View,
                GDynamicRHI?GDynamicRHI->GetName():TEXT("unknown"),*GRHIAdapterName,*GRHIAdapterUserDriverVersion,
                Setting(TEXT("r.RDG.AsyncCompute")),int32(GSupportsEfficientAsyncCompute));
            int32 RequestedCap=0,Width=1920,Height=1080;
            FParse::Value(FCommandLine::Get(),TEXT("ForestFrameCap="),RequestedCap);
            FParse::Value(FCommandLine::Get(),TEXT("ResX="),Width);
            FParse::Value(FCommandLine::Get(),TEXT("ResY="),Height);
            return Size.X==Width&&Size.Y==Height&&PC->GraphicsLevel==2&&Scale==100&&VSync==0&&Dynamic==0&&
                Foliage==2&&Texture==2&&Shadows==2&&View==2&&Cap==float(RequestedCap)&&GDynamicRHI&&
                !GRHIAdapterName.IsEmpty()&&!GRHIAdapterName.Contains(TEXT("Basic Render"));
        }

        void Finish(FSurvey& Survey,AVoyagerController* PC)
        {
            auto* Explorer=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Explorer||!Explorer->GetCharacterMovement()->IsMovingOnGround()||Explorer->Health<=0||
               !Survey.Ship->bLanded||!Survey.Plants->ActiveTreeCount()||!Survey.Plants->ActiveGrassCount()||
               Survey.Plants->ActiveDistantTreeCount()||!Survey.Plants->ActiveCollisionCount())
            {Survey.Fail(TEXT("FOREST_GROUNDED_EXIT"));return;}
            if(!CheckDisplay(PC)){Survey.Fail(TEXT("FOREST_DISPLAY_CHANGED"));return;}
            FString Csv=TEXT("phase,time_s,wall_ms,game_ms,render_ms,altitude_m,speed_m_s,pad_distance_m,trees,grass,distant\n");
            for(const auto& F:Frames)
                Csv.Appendf(TEXT("%s,%.6f,%.4f,%.4f,%.4f,%.2f,%.2f,%.2f,%d,%d,%d\n"),Name(F.Leg),
                    F.Time,F.Wall,F.Game,F.Render,F.Altitude,F.Speed,F.Remaining,F.Trees,F.Grass,F.Far);
            FString GPUCsv=TEXT("phase,received_frame,gpu_ms\n");
            for(const auto& G:GPU)GPUCsv.Appendf(TEXT("%s,%d,%.4f\n"),Name(G.Leg),G.ReceivedFrame,G.Busy);
            if(!FFileHelper::SaveStringToFile(Csv,*(Survey.Folder/TEXT("Flight.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)||
               !FFileHelper::SaveStringToFile(GPUCsv,*(Survey.Folder/TEXT("Gpu.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
            {Survey.Fail(TEXT("FOREST_WRITE"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST COMPLETE seed=%d planet=%d frames=%d gpu_samples=%d grounded=1 landed=1 headless=%d"),
                Survey.System,Survey.Planet,Frames.Num(),GPU.Num(),int32(Headless));
            Survey.Done=true;
            FPlatformMisc::RequestExit(false);
        }

        void Observe(FSurvey& Survey,UWorld* W)
        {
            auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
            auto* Ship=Survey.Ship.Get();
            auto* Plants=Survey.Plants.Get();
            if(!PC||!Ship||!Plants){Survey.Fail(TEXT("FOREST_MISSING_ACTOR"));return;}
            const double Now=FPlatformTime::Seconds();
            if(!Survey.Placed)
            {
                Survey.Planet=Ship->NearestPlanetIndex();
                if(Biome(Survey.System,Survey.Planet)!=0||IsCityPlanet(Survey.System,Survey.Planet))
                {Survey.Fail(TEXT("FOREST_REQUIRES_GARDEN"));return;}
                // Approximately 744 m from the clearing, through the meadow of
                // the fixed Canopy survey. The altitude is below the grass cutoff.
                const FVector D=FVector(-56000.,-49000.,PlanetRadius(Survey.System,Survey.Planet)).GetSafeNormal();
                Pad=SurfacePoint(Survey.System,Survey.Planet,FVector::UpVector);
                const FVector At=SurfacePoint(Survey.System,Survey.Planet,D,4900.);
                Ship->ResetFlight(At,TangentRotation(D,Pad-At),false);
                Ship->SetFlightTestInput(0,0,false);
                PC->SetViewTarget(Ship);
                // The ship reads raw MouseX/Y and strafe bindings directly.
                // Ignore controller input AND isolate the scripted pilot from
                // desktop mouse movements. Normal fixed-step flight still runs.
                PC->SetIgnoreLookInput(true);PC->SetIgnoreMoveInput(true);
                Ship->DisableInput(PC);
                Frames.Reserve(12000);GPU.Reserve(12000);
                Headless=FParse::Param(FCommandLine::Get(),TEXT("NullRHI"))||!FApp::CanEverRender();
                Survey.Placed=true;
                Start=Previous=Since=Now;
                return;
            }
            if(Now-Start>75.)
            {
                UE_LOG(LogTemp,Error,TEXT("VOYAGER FOREST TIMEOUT leg=%s speed=%.2f altitude=%.2f remaining=%.2f"),
                    Name(Leg),Ship->Speed*.01,Ship->SurfaceAltitude()*.01,(Ship->GetActorLocation()-Pad).Size2D()*.01);
                Survey.Fail(TEXT("FOREST_TIMEOUT"));return;
            }
            if(Ship->NearestPlanetIndex()!=Survey.Planet||Ship->Hull<=0||
                (Leg!=ELeg::Touchdown&&(PC->GetPawn()!=Ship||PC->GetViewTarget()!=Ship||Ship->bLanded||Ship->Inside())))
            {Survey.Fail(TEXT("FOREST_ROUTE_OR_CAMERA"));return;}
            const double Alt=Ship->SurfaceAltitude(),Speed=Ship->Speed;
            const double Range=(Ship->GetActorLocation()-Pad).Size2D();
            const double Wall=(Now-Previous)*1000.;
            Previous=Now;
            // GPU timings arrive asynchronously. Label samples by receipt phase,
            // never duplicate a timing to fill a gap in the RHI counters.
            uint64 Cycles=0;
            while(!Headless&&History.PopFrameCycles(Cycles)!=FRHIGPUFrameTimeHistory::EResult::Empty)
                if(Leg!=ELeg::Warmup&&Cycles>0)GPU.Add({Leg,Frames.Num(),FPlatformTime::ToMilliseconds64(Cycles)});
            if(Leg==ELeg::Warmup)
            {
                if(Now-Start<10.)return;
                if(!CheckDisplay(PC)){Survey.Fail(TEXT("FOREST_DISPLAY"));return;}
                if(!Plants->ActiveTreeCount()||!Plants->ActiveGrassCount()||!Plants->ActiveDistantTreeCount())
                {Survey.Fail(TEXT("FOREST_NOT_STREAMED"));return;}
                UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST BEGIN seed=%d planet=%d distance_m=%.2f trees=%d grass=%d distant=%d"),
                    Survey.System,Survey.Planet,Range*.01,Plants->ActiveTreeCount(),Plants->ActiveGrassCount(),Plants->ActiveDistantTreeCount());
                Leg=ELeg::LowPass;Since=Start=Now;
                Ship->SetFlightTestInput(1,0,false);
                return;
            }
            Frames.Add({Leg,Now-Start,Wall,FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),
                Alt*.01,Ship->GetVelocity().Size()*.01,Range*.01,Plants->ActiveTreeCount(),Plants->ActiveGrassCount(),Plants->ActiveDistantTreeCount()});
            if(Wall>25.)
                UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST SLOW phase=%s time_s=%.3f wall_ms=%.3f game_ms=%.3f render_ms=%.3f altitude_m=%.2f pad_distance_m=%.2f"),
                    Name(Leg),Now-Start,Wall,Frames.Last().Game,Frames.Last().Render,Alt*.01,Range*.01);
            if(Leg==ELeg::LowPass)
            {
                if(Alt<4000.||Alt>5800.||!Plants->ActiveTreeCount())
                {
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER FOREST DEVIATION altitude=%.2f remaining=%.2f trees=%d"),
                        Alt*.01,Range*.01,Plants->ActiveTreeCount());
                    Survey.Fail(TEXT("FOREST_PASS_ALTITUDE_OR_TREES"));return;
                }
                if(Range>9000.)
                {
                    Ship->SetFlightTestInput(float(FMath::Clamp((4600.-Speed)/1600.,0.,1.)),0,false);
                    return;
                }
                Leg=ELeg::Approach;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST APPROACH time_s=%.3f speed_m_s=%.2f"),Now-Start,Speed*.01);
            }
            if(Leg==ELeg::Approach)
            {
                // Ease off forward thrust on approach, brake above clear ground
                // and descend only once the entire hull is clear of the canopy.
                if(Range>450.||Speed>1.)
                {
                    const double Desired=Range>450.?FMath::Min(4600.,(Range-250.)*1.8):0.;
                    Ship->SetFlightTestInput(Desired==0.?-1.f:float(FMath::Clamp((Desired-Speed)/1800.,-1.,1.)),0,false);
                    return;
                }
                if(Alt>300.)
                {
                    Ship->SetFlightTestInput(0,Alt>800.?-.57f:-.13f,false);
                    return;
                }
                Ship->SetFlightTestInput(0,0,false);
                if(Ship->GetVelocity().Size()>400.)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST TOUCHDOWN time_s=%.3f altitude_m=%.2f speed_m_s=%.2f pad_distance_m=%.2f"),
                    Now-Start,Alt*.01,Ship->GetVelocity().Size()*.01,Range*.01);
                Leg=ELeg::Touchdown;Since=Now;
                Ship->ClearFlightTestInput();
                Ship->ServerInteract();
                if(!Ship->bLanded||!Cast<AVoyagerCharacter>(PC->GetPawn()))Survey.Fail(TEXT("FOREST_LAND_OR_EXIT"));
                return;
            }
            if(Now-Since>=4.)Finish(Survey,PC);
        }
    };
    TUniquePtr<FSurvey> Run;
    TUniquePtr<FForestFlight> Flight;
    void Tick(UWorld* W,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWildAudit")) &&
            !FParse::Param(FCommandLine::Get(),TEXT("VoyagerFaunaAudit"));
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
            if(FParse::Param(FCommandLine::Get(),TEXT("WildForestFlight")))
            {
                Flight=MakeUnique<FForestFlight>();
                return;
            }
            Run->Camera=W->SpawnActor<ACameraActor>();
            PC->SetViewTarget(Run->Camera.Get());
            if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
        }
        if(Run->Done)return;
        if(Flight){Flight->Observe(*Run,W);return;}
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
