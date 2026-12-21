#include "VoyagerHangar.h"
#include "VoyagerShip.h"
#include "VoyagerAirframe.h"
#include "VoyagerCockpit.h"
#include "VoyagerGameMode.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerLanding.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/CameraActor.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/HUD.h"
#include "Engine/World.h"
#include "Engine/Texture.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/Material.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Paths.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Engine/DamageEvents.h"
#include "UnrealClient.h"

struct FHangarAudit
{
    static constexpr const TCHAR* Models[]={TEXT("Kestrel"),TEXT("Odyssey"),TEXT("Swift"),TEXT("Peregrine")};
    static_assert(UE_ARRAY_COUNT(Models)==AVoyagerShip::ModelCount);
    int Step=0,Meals=0;
    double At=0;
    bool Done=false,MenuShot=false,GalleyShot=false;
    TWeakObjectPtr<ACameraActor> Showcase;
    int32 HullView=0;
    double ViewAt=0;
    enum class EHelmStage : uint8 { Board, Forward, Panel, Systems, Exit };
    EHelmStage HelmStage=EHelmStage::Board;
    int32 HelmModel=0;
    double HelmAt=0;
    uint32 PanelCRC=0;
    float FullBrightness=0;
    FVector HullEyes[AVoyagerShip::ModelCount];
    static constexpr float HullFov=44.f;
    static FRotator HullAngle(int32 Model)
    {
        // Look into the hangar from above the adjoining aisle, clear of its side walls.
        return FRotator(-29.,Model==0?-57.:57.,0.);
    }
    bool CheckHull(AVoyagerShip* Ship)
    {
        using namespace VoyagerDeck::Geometry;
        const int32 Model=Ship->Model;
        int32 Slot=INDEX_NONE;
        auto Reject=[&](const TCHAR* Reason,int32 Index=INDEX_NONE)
        {
            UE_LOG(LogTemp,Error,TEXT("HULL %s section=%d index=%d %s"),Models[Model],Slot,Index,Reason);
            return false;
        };
        UProceduralMeshComponent* Mesh=nullptr;
        for(auto* Part:TInlineComponentArray<UProceduralMeshComponent*>(Ship))
        {
            if(Part->GetAttachParent()!=Ship->VisualRoot.Get()||Part==Ship->Deck.Interior.Get()||Part==Ship->Deck.Gear.Get())continue;
            if(Mesh)return Reject(TEXT("duplicate hull mesh"));
            Mesh=Part;
        }
        if(!Mesh||!Mesh->IsRegistered()||!Mesh->IsVisible()||Mesh->GetCollisionEnabled()!=ECollisionEnabled::NoCollision||
           Mesh->GetNumSections()>Count)return Reject(TEXT("invalid hull mesh"));

        // Fit the same camera angle and margin to each actual silhouette. At depth X
        // the horizontal and vertical frustum planes expand by X * tan(half FOV).
        const auto View=HullAngle(Model).Quaternion();
        const double K=.83*FMath::Tan(FMath::DegreesToRadians(HullFov*.5));
        const FVector2D Slope(K,K*9./16.);
        FVector2D Low(UE_DOUBLE_BIG_NUMBER),High(-UE_DOUBLE_BIG_NUMBER);
        int32 Sections=0,Triangles=0,PaintMask=0;
        for(Slot=0;Slot<Mesh->GetNumSections();++Slot)
        {
            const auto* Part=Mesh->GetProcMeshSection(Slot);
            if(!Part)return Reject(TEXT("missing section"));
            const auto& V=Part->ProcVertexBuffer;
            const auto& I=Part->ProcIndexBuffer;
            if(V.IsEmpty()&&I.IsEmpty())continue; // Unused finish slot.
            auto* Mat=Mesh->GetMaterial(Slot);
            if(!Mat||!Part->bSectionVisible||I.IsEmpty()||I.Num()%3!=0)return Reject(TEXT("invalid section"));
            const bool Painted=Slot==Ivory||Slot==Charcoal||Slot==Teal||Slot==Alloy||Slot==Brass;
            if(Painted)
            {
                if(GetNameSafe(Mat->GetMaterial())!=TEXT("M_FleetHull"))return Reject(TEXT("missing fleet material"));
                for(const TCHAR* Parameter:{TEXT("Paint"),TEXT("NormalMap"),TEXT("Finish")})
                {
                    UTexture* Texture=nullptr;
                    const FString Expected=FString::Printf(TEXT("T_Fleet%s%s"),Models[Model],Parameter);
                    if(!Mat->GetTextureParameterValue(Parameter,Texture)||
                       GetNameSafe(Texture)!=Expected)return Reject(*FString::Printf(TEXT("expected %s, got %s"),*Expected,*GetNameSafe(Texture)));
                }
                PaintMask|=1<<Slot;
            }
            for(int32 J=0;J<V.Num();++J)
            {
                const auto& Vertex=V[J];
                if(Vertex.Position.ContainsNaN()||Vertex.UV0.ContainsNaN()||!Vertex.Normal.IsUnit()||
                   !Vertex.Tangent.TangentX.IsUnit()||FMath::Abs(Vertex.Normal.Dot(Vertex.Tangent.TangentX))>.001)
                    return Reject(TEXT("invalid position, UV or tangent frame"),J);
                if(Painted&&(Vertex.UV0.GetMin()<0.||Vertex.UV0.GetMax()>1.))
                    return Reject(*FString::Printf(TEXT("paint wraps outside atlas at %s"),*Vertex.Position.ToString()),J);
                const FVector P=View.UnrotateVector(Vertex.Position);
                const FVector2D Plane(P.Y,P.Z);
                Low=Low.ComponentMin(Plane+Slope*P.X);
                High=High.ComponentMax(Plane-Slope*P.X);
            }
            for(int32 J=0;J<I.Num();J+=3)
            {
                if(!V.IsValidIndex(I[J])||!V.IsValidIndex(I[J+1])||!V.IsValidIndex(I[J+2]))return Reject(TEXT("invalid index"),J);
                const auto& A=V[I[J]],&B=V[I[J+1]],&C=V[I[J+2]];
                if(FVector::CrossProduct(B.Position-A.Position,C.Position-A.Position).SizeSquared()<1.e-12)
                    return Reject(*FString::Printf(TEXT("degenerate triangle at %s"),*A.Position.ToString()),J/3);
                if(Painted&&FMath::Abs(FVector2D::CrossProduct(B.UV0-A.UV0,C.UV0-A.UV0))<1.e-15)
                    return Reject(*FString::Printf(TEXT("collapsed texture coordinates at %s"),*A.Position.ToString()),J/3);
            }
            ++Sections;
            Triangles+=I.Num()/3;
        }
        constexpr int32 Required=(1<<Ivory)|(1<<Charcoal)|(1<<Alloy)|(1<<Teal);
        if((PaintMask&Required)!=Required)return Reject(TEXT("missing painted sections"));
        const FVector2D Centre=(High+Low)*.5;
        const double Distance=((High-Low)/Slope).GetMax()*.5;
        HullEyes[Model]=View.RotateVector(FVector(-Distance,Centre.X,Centre.Y));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR HULL PASS %s sections=%d triangles=%d"),Models[Model],Sections,Triangles);
        return true;
    }
    void Fail(const TCHAR* Why)
    {
        Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER HANGAR FAIL step=%d %s"),Step,Why);
        FPlatformMisc::RequestExit(false);
    }
    void Capture(const TCHAR* Name)
    {
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("HangarAudit")/(FString(Name)+TEXT(".png")),true,false);
    }
    // The pilot can read the gauges without moving the camera. The keys
    // sit lower and must all fit in one downwards glance.
    bool PanelFraming(uint8 Model)const
    {
        using namespace VoyagerDeck;
        constexpr double Pitch=-21.;
        const double HalfWidth=FMath::Tan(FMath::DegreesToRadians(49.));
        const double HalfHeight=HalfWidth*9./16.;
        const FQuat LookDown=FRotator(Pitch,0,0).Quaternion();
        for(int32 I=0;I<Helm::Displays+Helm::Keys;++I)
        {
            const bool Screen=I<Helm::Displays;
            const auto P=Screen?Helm::Instrument(Model,I):Helm::Switch(Model,I-Helm::Displays);
            for(double Side:{-.5,.5})for(double Edge:{-.5,.5})
            {
                const FVector V=P.At(Side*P.W,Edge*P.H)-Eye();
                if(Screen&&(V.X<=0||V.Z>-.33*HalfHeight*V.X||V.Z < -HalfHeight*V.X||
                            FMath::Abs(V.Y)>HalfWidth*V.X))return false;
                const FVector Down=LookDown.UnrotateVector(V);
                if(Down.X<=0||FMath::Abs(Down.Y)>HalfWidth*Down.X||FMath::Abs(Down.Z)>HalfHeight*Down.X)
                    return false;
            }
        }
        return true;
    }
    bool CabinFinish(AVoyagerShip* Ship)
    {
        using namespace VoyagerDeck::Geometry;
        auto* Cabin=Ship->Deck.Interior.Get();
        if(!Cabin||!Cabin->IsVisible())return false;
        int32 Triangles=0,Sections=0;
        for(int32 I=0;I<Cabin->GetNumSections();++I)
        {
            auto* Part=Cabin->GetProcMeshSection(I);
            if(!Part||Part->ProcVertexBuffer.IsEmpty())continue;
            ++Sections;Triangles+=Part->ProcIndexBuffer.Num()/3;
            const TCHAR* Tile=(I==Ivory||I==Teal)?TEXT("Ceramic"):I==Charcoal?TEXT("Graphite"):
                I==Seat?TEXT("Leather"):(I==Alloy||I==Brass)?TEXT("Metal"):nullptr;
            if(!Tile)continue;
            auto* Mat=Cabin->GetMaterial(I);
            if(!Mat||GetNameSafe(Mat->GetMaterial())!=TEXT("M_CabinFinish"))return false;
            for(const TCHAR* Name:{TEXT("Surface"),TEXT("NormalMap")})
            {
                UTexture* Tex=nullptr;
                if(!Mat->GetTextureParameterValue(Name,Tex)||GetNameSafe(Tex)!=FString::Printf(TEXT("T_Cabin%s%s"),Tile,Name))
                    return false;
            }
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR CABIN %s sections=%d triangles=%d"),Models[Ship->Model],Sections,Triangles);
        return Sections>0&&Triangles>0;
    }
    bool DisplayPixels(AVoyagerShip* Ship,bool Alternate)
    {
        // Slow GPU readback is confined to these two shots in the explicit
        // rendered audit. Never sample the RHI in the normal game or benchmark.
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))return true;
        auto* Display=Ship->Deck.Display.Get();
        auto* Screen=Ship->Deck.Screen.Get();
        if(!Display||!Screen||!Screen->IsVisible()||Display->SizeX!=VoyagerDeck::Helm::Width||
            Display->SizeY!=VoyagerDeck::Helm::Height)return false;
        bool Bound=false;
        for(int32 I=0;I<Screen->GetNumSections();++I)
        {
            auto* Part=Screen->GetProcMeshSection(I);
            if(!Part||Part->ProcIndexBuffer.IsEmpty())continue;
            auto* Mat=Screen->GetMaterial(I);
            UTexture* Tex=nullptr;
            float Brightness=0;
            if(!Part->bSectionVisible||!Mat||GetNameSafe(Mat->GetMaterial())!=TEXT("M_CockpitDisplay")||
               !Mat->GetScalarParameterValue(TEXT("Brightness"),Brightness)||Brightness<=0||
               (Alternate&&Brightness>=FullBrightness)||
               !Mat->GetTextureParameterValue(TEXT("PanelTex"),Tex)||Tex!=Display)return false;
            if(!Alternate)FullBrightness=Brightness;
            Bound=true;
        }
        TArray<FColor> Pixels;
        if(!Bound||!UKismetRenderingLibrary::ReadRenderTarget(Ship,Display,Pixels)||Pixels.IsEmpty())return false;
        int32 MinValue=255,MaxValue=0;
        for(FColor Color:Pixels)
        {
            const int32 Value=FMath::Max3(Color.R,Color.G,Color.B);
            MinValue=FMath::Min(MinValue,Value);MaxValue=FMath::Max(MaxValue,Value);
        }
        // Ignore the keys, whose legends also change with page and dimmer.
        const int32 Rows=VoyagerDeck::Helm::Instrument(Ship->Model,1).Pixels.Max.Y;
        if(Pixels.Num()!=Display->SizeY*Display->SizeX)return false;
        // A page can change shapes even if a font failed to render.
        // Each key must have contrasting lettering inside the solid fill,
        // away from the bright strip along its top edge.
        for(int32 Key=0;Key<VoyagerDeck::Helm::Keys;++Key)
        {
            const auto Box=VoyagerDeck::Helm::Switch(Ship->Model,Key).Pixels;
            int32 Contrast=0;
            const auto Back=Pixels[Box.Min.X+(Box.Min.Y+12)*Display->SizeX];
            for(int32 Y=Box.Min.Y+16;Y<Box.Max.Y-16;++Y)
                for(int32 X=Box.Min.X+8;X<Box.Max.X-8;++X)
                {
                    const auto Ink=Pixels[X+Y*Display->SizeX];
                    if(FMath::Abs(int32(Ink.G)-int32(Back.G))>30)++Contrast;
                }
            if(Contrast<64)
            {
                UE_LOG(LogTemp,Error,TEXT("VOYAGER HANGAR FAIL missing legend on key %d"),Key);
                return false;
            }
        }
        const uint32 CRC=FCrc::MemCrc32(Pixels.GetData(),Rows*Display->SizeX*int32(sizeof(FColor)));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR DISPLAY %s page=%d pixels=%dx%d range=%d crc=%08x"),
            Models[Ship->Model],int32(Ship->Deck.Page),Display->SizeX,Display->SizeY,MaxValue-MinValue,CRC);
        if(MaxValue-MinValue<8||(Alternate&&CRC==PanelCRC))return false;
        PanelCRC=CRC;
        return true;
    }
    void TestHelm(AVoyagerController* PC,AVoyagerShip* Ship,double Now)
    {
        auto& D=Ship->Deck;
        const double Elapsed=Now-HelmAt;
        const TCHAR* Name=Models[HelmModel];
        auto Advance=[&](EHelmStage Stage){HelmAt=Now;HelmStage=Stage;};
        auto Press=[&](int32 Key,bool Interact=false)
        {
            Ship->FreeLook();
            D.Look=(D.KeyCentre(Key)-VoyagerDeck::Eye()).Rotation();
            if(!Ship->InFreeLook()||D.Button()!=Key)return false;
            if(Interact)Ship->Interact();else Ship->StartFire();
            return !Ship->bFiring;
        };
        if(PC->GetPawn()!=Ship||Ship->Model!=HelmModel||!Ship->bLanded)
        {Fail(TEXT("parked cockpit possession"));return;}
        if(HelmStage==EHelmStage::Forward)
        {
            if(Elapsed<1.2)return;
            if(!Ship->bPilotSight||D.Mode!=VoyagerDeck::EMode::Cockpit||D.Button()!=INDEX_NONE||
               !D.Instruments.IsValid()||!D.Instruments->IsVisible()||!CabinFinish(Ship))
            {Fail(TEXT("pilot view, controls or cabin finish"));return;}
            if(!PanelFraming(Ship->Model)){Fail(TEXT("cockpit sightline or key framing"));return;}
            Capture(*FString::Printf(TEXT("Helm%s"),Name));
            Advance(EHelmStage::Panel);return;
        }
        if(HelmStage==EHelmStage::Panel)
        {
            if(!Ship->InFreeLook())
            {
                Ship->FreeLook();
                D.Look=FRotator(50,0,0);
                if(D.Button()!=INDEX_NONE||Ship->UseConsole()){Fail(TEXT("windscreen accepted a click"));return;}
                D.Look=FRotator(-21,0,0);HelmAt=Now;return;
            }
            if(Elapsed<.75)return;
            if(D.Page!=0||D.bDim||!DisplayPixels(Ship,false)){Fail(TEXT("primary display"));return;}
            Capture(*FString::Printf(TEXT("Panel%s"),Name));
            Advance(EHelmStage::Systems);return;
        }
        if(HelmStage==EHelmStage::Systems)
        {
            if(!D.bDim)
            {
                if(!Press(4)||D.Page==0||!Press(5,true)||!D.bDim){Fail(TEXT("page or dim input"));return;}
                D.Look=FRotator(-21,0,0);HelmAt=Now;return;
            }
            if(Elapsed<.75)return;
            if(!DisplayPixels(Ship,true)){Fail(TEXT("alternate display"));return;}
            Capture(*FString::Printf(TEXT("Systems%s"),Name));
            Advance(EHelmStage::Exit);return;
        }
        if(Elapsed<.25)return;
        if(!Press(5)||D.bDim||!Press(4,true)||D.Page!=0){Fail(TEXT("restore display"));return;}
        const int32 OldTarget=Ship->TargetPlanet;
        if(!Press(0)||Ship->TargetPlanet!=(OldTarget+1)%Voyager::PlanetCount){Fail(TEXT("select planet"));return;}
        if(!Press(1)||Ship->bCruising||!Ship->bLanded){Fail(TEXT("grounded cruise interlock"));return;}
        if(!Press(3)||!PC->bNavigationOpen||PC->MapTarget!=Ship->TargetPlanet){Fail(TEXT("cockpit map"));return;}
        PC->CloseNavigation();
        if(!Press(2)||Ship->Inside()||Ship->InFreeLook()||Ship->bPilotSight){Fail(TEXT("cockpit chase"));return;}
        Ship->ServerInteract();
        if(!Cast<AVoyagerCharacter>(PC->GetPawn())){Fail(TEXT("cockpit exit"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR HELM PASS %s buttons=6"),Name);
        ++HelmModel;
        Advance(EHelmStage::Board);
    }
    void Tick(UWorld* W,ELevelTick,float Delta)
    {
        if(Done||!W||!W->IsGameWorld()||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerHangarAudit"))||W->GetNetMode()!=NM_Standalone)return;
        auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
        auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
        auto* Port=AVoyagerHangar::Find(W);
        const double Now=W->TimeSeconds,T=Now-At;
        if(Now<10)return;
        if(!PC||!GM||!Port||!PC->GetPawn()||T>28){Fail(TEXT("world or timeout"));return;}
        auto* P=Cast<AVoyagerCharacter>(PC->GetPawn());
        auto* S=GM->ShipFor(PC);
        auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
        if(!S||!PS){Fail(TEXT("ship or player state missing"));return;}
        const auto Frame=Port->Datum();
        auto Next=[&]{UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR PASS step=%d elapsed=%.2f"),Step,T);At=Now;++Step;};
        auto Trace=[&]()
        {
            FHitResult Hit;
            const bool Block=W->LineTraceSingleByChannel(Hit,Frame.TransformPosition({0,0,730}),Frame.TransformPosition({0,0,1910}),ECC_Visibility);
            if(Block)UE_LOG(LogTemp,Display,TEXT("HANGAR ceiling=%s hit=%s"),*GetNameSafe(Hit.GetActor()),*Hit.ImpactPoint.ToString());
            return Block;
        };
        auto Approach=[&](int32 Model)
        {
            const FVector Hatch=Port->Bay(Model)+Frame.TransformVectorNoScale({Model==1?-1670.:-1020.,0,-57.});
            P->GetCharacterMovement()->StopMovementImmediately();
            P->SetActorLocationAndRotation(Hatch,Frame.Rotator(),false,nullptr,ETeleportType::TeleportPhysics);
            PC->SetControlRotation(Frame.Rotator());
        };
        if(Step==0)
        {
            if(!P){Fail(TEXT("start"));return;}
            S->ResetFlight(S->GetActorLocation()+FVector(0,16000,0),S->GetActorRotation(),true);
            P->TakeDamage(150,FDamageEvent(),nullptr,nullptr);
            if(P->Health<=0){Fail(TEXT("death recovery"));return;}
            Next();return;
        }
        if(Step==1)
        {
            if(T<.5)return;
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
            {
                if(!PC->bMenuVisible){PC->ToggleMenu();return;}
                if(T<1)return;
                if(!MenuShot){Capture(TEXT("Menu"));MenuShot=true;return;}
                if(T<2)return;
                PC->ToggleMenu();
            }
            if(T<2)return;
            PC->RecallShip();
            const double D=FVector::Dist(P->GetActorLocation(),S->GetActorLocation());
            if(D>4500||GM->ShipFor(PC)!=S){Fail(TEXT("recall"));return;}
            Next();return;
        }
        if(Step==2)
        {
            if(T<1)return;
            PC->HangarTravel();
            if(!Port->Inside(P->GetActorLocation())){Fail(TEXT("entry"));return;}
            Next();return;
        }
        if(Step==3)
        {
            if(T<4)return;
            int32 Mask=0;
            for(TActorIterator<AVoyagerShip> It(W);It;++It)
            {
                if(Port->Berth(*It)==INDEX_NONE)continue;
                if(It->Model>=AVoyagerShip::ModelCount||(Mask&(1<<It->Model))||
                    FVector::Dist(It->GetActorLocation(),Port->Bay(It->Model))>=1)
                {Fail(TEXT("misplaced or duplicate ship"));return;}
                if(!CheckHull(*It)){Fail(TEXT("hull geometry or finish"));return;}
                Mask|=1<<It->Model;
            }
            if(Mask!=(1<<AVoyagerShip::ModelCount)-1||!Port->Inside(P->GetActorLocation())||!Trace())
            {Fail(TEXT("four berths or roof"));return;}
            Capture(TEXT("Fleet"));Next();return;
        }
        if(Step==4)
        {
            if(T<1)return;
            PC->RoofSwitch();PC->SetControlRotation((Frame.GetRotation()*FRotator(22,0,0).Quaternion()).Rotator());
            Next();return;
        }
        if(Step==5)
        {
            if(T<4.5)return;
            if(!Port->Clear()||Trace()){Fail(TEXT("open roof obstructed"));return;}
            Capture(TEXT("OpenRoof"));Next();return;
        }
        if(Step==6)
        {
            if(T<1)return;
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
            {
                // Look across the starboard berth from the forward aisle. The open
                // shutters admit daylight, and the existing bay lights fill the hull.
                Showcase=W->SpawnActor<ACameraActor>();
                if(!Showcase.IsValid()){Fail(TEXT("showcase camera"));return;}
                const FVector Eye=Port->Bay(3)+Frame.TransformVectorNoScale({1500.,-1190.,735.});
                const FVector Focus=Port->Bay(3)+Frame.TransformVectorNoScale({-125.,50.,101.});
                Showcase->SetActorLocationAndRotation(Eye,FRotationMatrix::MakeFromXZ(Focus-Eye,Frame.GetUnitAxis(EAxis::Z)).Rotator());
                Showcase->GetCameraComponent()->SetFieldOfView(60.f);
                PC->SetViewTarget(Showcase.Get());
                if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
            }
            Next();return;
        }
        if(Step==7)
        {
            if(T<1.2)return;
            Capture(TEXT("Peregrine"));Next();return;
        }
        if(Step==8)
        {
            if(T<.8||FScreenshotRequest::IsScreenshotRequested())return;
            if(Showcase.IsValid())
            {
                if(HullView<AVoyagerShip::ModelCount)
                {
                    if(ViewAt==0)
                    {
                        const FVector Eye=Port->Bay(HullView)+Frame.TransformVectorNoScale(HullEyes[HullView]);
                        Showcase->SetActorLocationAndRotation(Eye,Frame.GetRotation()*HullAngle(HullView).Quaternion());
                        Showcase->GetCameraComponent()->SetFieldOfView(HullFov);
                        ViewAt=Now;
                    }
                    else if(Now-ViewAt>=1.2)
                    {
                        Capture(*FString::Printf(TEXT("Hull%s"),Models[HullView]));
                        ++HullView;
                        ViewAt=0;
                    }
                    return;
                }
                PC->SetViewTarget(P);
                Showcase->Destroy();
                if(auto* HUD=PC->GetHUD())HUD->bShowHUD=true;
            }
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerFleetOnly")))
            {
                Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR FLEET COMPLETE"));FPlatformMisc::RequestExit(false);
                return;
            }
            // Drive the same hatch and seat transitions as a local player. Do
            // not make parked ships active simultaneously for a camera sweep.
            if(HelmModel<AVoyagerShip::ModelCount)
            {
                if(HelmStage==EHelmStage::Board)
                {
                    if(!P){Fail(TEXT("walker missing before helm check"));return;}
                    Approach(HelmModel);
                    P->ServerEnterDeck();
                    S=GM->ShipFor(PC);
                    if(!S||S!=PC->GetPawn()||S->Model!=HelmModel||!S->WalkingDeck())
                    {Fail(TEXT("helm boarding"));return;}
                    S->ToggleDeck();
                    HelmStage=EHelmStage::Forward;HelmAt=Now;At=Now;
                    return;
                }
                TestHelm(PC,S,Now);
                return;
            }
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerHelmOnly")))
            {
                Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR HELM COMPLETE"));FPlatformMisc::RequestExit(false);
                return;
            }
            Approach(3);
            auto* Fighter=Port->Closest(P);
            if(!Fighter||!Fighter->IsInterceptor()){Fail(TEXT("interceptor hatch"));return;}
            P->ServerEnterDeck();
            if(PC->GetPawn()!=Fighter||GM->ShipFor(PC)!=Fighter||!Fighter->WalkingDeck())
            {Fail(TEXT("interceptor boarding"));return;}
            Next();return;
        }
        if(Step==9)
        {
            if(T<1)return;
            for(int I=0;I<60;++I)S->Deck.Move(1,0,.05f,false);
            if(!S->Deck.AtSeat()){Fail(TEXT("interceptor aisle"));return;}
            S->Interact();
            if(S->Deck.Mode!=VoyagerDeck::EMode::Cockpit||!S->bPilotSight)
            {Fail(TEXT("interceptor pilot view"));return;}
            S->SetFlightTestInput(0,1,false);
            Next();return;
        }
        if(Step==10)
        {
            if(Frame.InverseTransformPosition(S->GetActorLocation()).Z<9500)return;
            S->ClearFlightTestInput();
            if(S->bLanded||!S->Inside()||S->WalkingDeck()||!Port->Clear())
            {Fail(TEXT("interceptor launch"));return;}
            Capture(TEXT("PeregrineCockpit"));Next();return;
        }
        if(Step==11)
        {
            if(T<.8)return;
            S->ToggleView();
            if(S->Inside()||S->bPilotSight){Fail(TEXT("interceptor chase camera"));return;}
            S->SetFlightTestInput(.65f,.3f,false);Next();return;
        }
        if(Step==12)
        {
            if(T<1.3)return;
            S->ClearFlightTestInput();
            if(S->Speed<=0||S->bLanded){Fail(TEXT("interceptor thrust"));return;}
            Capture(TEXT("PeregrineChase"));
            const float PreviousShot=S->LastServerShot;
            S->ServerShoot();
            if(S->LastServerShot<=PreviousShot||S->LaserBeams.Num()!=2||
               !S->LaserBeams[0]->IsVisible()||!S->LaserBeams[1]->IsVisible())
            {Fail(TEXT("interceptor paired guns"));return;}
            Next();return;
        }
        if(Step==13)
        {
            if(T<1)return;
            PC->HangarTravel();
            if(!Cast<AVoyagerCharacter>(PC->GetPawn())||Port->Berth(S)!=3||
               FVector::Dist(S->GetActorLocation(),Port->Bay(3))>=1.)
            {Fail(TEXT("interceptor return"));return;}
            if(!GM->SaveExpedition(true)){Fail(TEXT("interceptor save"));return;}
            auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Hangar"),0));
            if(!Save||Save->ActiveShipModel!=3){Fail(TEXT("interceptor saved model"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR INTERCEPTOR PASS"));
            Next();return;
        }
        if(Step==14)
        {
            if(T<1)return;
            PC->RoofSwitch();
            Approach(2);
            P->ServerInteract();
            if(!Cast<AVoyagerShip>(PC->GetPawn())||GM->ShipFor(PC)->Model!=2){Fail(TEXT("courier boarding"));return;}
            Next();return;
        }
        if(Step==15)
        {
            if(T<1)return;
            S->ServerInteract();
            if(!Cast<AVoyagerCharacter>(PC->GetPawn())){Fail(TEXT("exit courier"));return;}
            Next();return;
        }
        if(Step==16)
        {
            if(T<1)return;
            Approach(1);
            P->ServerEnterDeck();
            auto* Ship=GM->ShipFor(PC);
            if(!Ship->LongShip()||!Ship->WalkingDeck()){Fail(TEXT("longship"));return;}
            Next();return;
        }
        auto& D=S->Deck;
        if(Step==17)
        {
            if(T<1.8)return;
            Capture(TEXT("Living"));Next();return;
        }
        if(Step==18)
        {
            if(T<1)return;
            D.Feet={-736,47};D.Look=FRotator(-25,90,0);
            PS->AddItem(EVoyagerItem::RawMeat,1);PS->AddMinerals(1);
            Meals=PS->ItemCount(EVoyagerItem::CookedMeat);
            S->Interact();
            if(PS->ItemCount(EVoyagerItem::CookedMeat)!=Meals+1){Fail(TEXT("galley"));return;}
            Next();return;
        }
        if(Step==19)
        {
            if(T<1.4)return;
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
            {
                if(!GalleyShot){Capture(TEXT("Galley"));GalleyShot=true;return;}
                if(T<1.8||FScreenshotRequest::IsScreenshotRequested())return;
            }
            D.Feet={-852,-35};D.Look=FRotator(-20,-90,0);Next();return;
        }
        if(Step==20)
        {
            if(T<.9)return;
            Capture(TEXT("Bunk"));Next();return;
        }
        if(Step==21)
        {
            if(T<.6)return;
            S->Interact();
            if(D.Using!=1){Fail(TEXT("bed"));return;}
            Next();return;
        }
        if(Step==22)
        {
            if(T<1.3)return;
            S->Interact();D.Feet={-975,26};D.Look=FRotator(-29,90,0);
            S->Interact();if(D.Using!=3){Fail(TEXT("washroom"));return;}
            Next();return;
        }
        if(Step==23)
        {
            if(T<1)return;
            Capture(TEXT("Washroom"));Next();return;
        }
        if(Step==24)
        {
            if(T<1)return;
            S->Interact();
            D.Feet={-1070,0};D.Look=FRotator::ZeroRotator;
            for(int I=0;I<105;++I)D.Move(1,0,.05f,false);
            if(!D.AtSeat()){Fail(TEXT("aisle to cockpit blocked"));return;}
            S->Interact();
            if(S->WalkingDeck()||!S->Inside()||S->OnCrewDeck()){Fail(TEXT("take helm"));return;}
            S->ToggleView();S->SetFlightTestInput(0,1,false);
            Next();return;
        }
        if(Step==25)
        {
            if(T<1)return;
            if(!S->bLanded||!Port->Opening()){Fail(TEXT("launch interlock"));return;}
            Next();return;
        }
        if(Step==26)
        {
            if(Frame.InverseTransformPosition(S->GetActorLocation()).Z<2600)return;
            S->ClearFlightTestInput();Capture(TEXT("Launch"));
            if(!Port->Toggle(false)){Fail(TEXT("roof close after launch"));return;}
            Next();return;
        }
        if(Step==27)
        {
            if(T<4.2)return;
            if(!Port->Closed()){Fail(TEXT("roof failed to close"));return;}
            if(T<5.7){S->SetFlightTestInput(0,-1,false);return;}
            S->ClearFlightTestInput();
            const double H=Frame.InverseTransformPosition(S->GetActorLocation()).Z;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR stopped above closed roof z_cm=%.3f parked=%d"),H,int(S->bLanded));
            if(H<1550||H>1650||S->bLanded){Fail(TEXT("descent through closed roof"));return;}
            PC->HangarTravel();
            if(!Cast<AVoyagerCharacter>(PC->GetPawn())||Port->Berth(S)!=1){Fail(TEXT("dock"));return;}
            if(!GM->SaveExpedition(true)){Fail(TEXT("save"));return;}
            auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Hangar"),0));
            if(!Save||Save->ActiveShipModel!=1){Fail(TEXT("save model"));return;}
            Next();return;
        }
        if(Step==28)
        {
            if(T<1)return;
            PC->HangarTravel();
            if(Port->Inside(P->GetActorLocation())){Fail(TEXT("plaza"));return;}
            Next();return;
        }
        if(Step==29)
        {
            if(T<2)return;
            PC->RecallShip();
            if(Port->Inside(S->GetActorLocation())||!S->LongShip()){Fail(TEXT("recall liveaboard"));return;}
            PC->ToggleNavigation();PC->SelectQuickSlot(4);PC->SelectQuickSlot(7);
            if(PC->MapTarget!=4){Fail(TEXT("numbered destination"));return;}
            PC->CloseNavigation();
            PC->Possess(S);P->Destroy();
            // Approach the bank from above, then let collision stream before pressing E.
            // Prefer the outer bank above the ice channel. Reject candidates
            // with a sharp local grade change before querying the full footprint.
            for(int Ray=0;Ray<32;++Ray)
            {
                const double Angle=Ray*UE_PI/16;
                const FVector Dir(FMath::Cos(Angle),FMath::Sin(Angle),0);
                const FVector Centre(30000,12000,Voyager::PlanetRadius(Voyager::HomeSystem,0));
                for(int Radius=47500;Radius<=51300;Radius+=250)
                {
                    const FVector Radial=Centre+Dir*Radius;
                    auto Height=[&](double X){return Voyager::TerrainHeight(Voyager::HomeSystem,0,Radial+Dir*X);};
                    const double Grade=(Height(750.)-Height(-750.))/1500.;
                    if(Grade<.32||Grade>.43)continue;
                    const FVector Up=Radial.GetSafeNormal();
                    const FVector Site=Voyager::SurfacePoint(Voyager::HomeSystem,0,Up,480);
                    S->ResetFlight(Site,Voyager::TangentRotation(Up,Dir),false);
                    FVector Spot;FRotator Facing;FString Reason;
                    if(VoyagerLanding::FindLanding(S,Spot,Facing,Reason)&&Facing.Quaternion().GetUpVector().Dot(Up)<.951)
                    {
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR outer bank ray=%d radius=%d"),Ray,Radius);
                        Next();return;
                    }
                }
            }
            Fail(TEXT("could not find a smooth hillside"));return;
        }
        if(Step==30)
        {
            if(T<4)return;
            S->ServerInteract();
            if(!S->bLanded||!Cast<AVoyagerCharacter>(PC->GetPawn())){Fail(TEXT("hillside touchdown and exit"));return;}
            const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,0,S->GetActorLocation());
            const double Tilt=FMath::RadiansToDegrees(FMath::Acos(S->GetActorUpVector().Dot(Up)));
            if(Tilt<17.||Tilt>25.){Fail(TEXT("landing attitude"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR hillside tilt=%.2f degrees"),Tilt);
            Next();return;
        }
        if(Step==31)
        {
            if(T<1)return;
            if(!P||P->GetVelocity().Size()>80){Fail(TEXT("unstable hillside exit"));return;}
            PC->SetControlRotation((S->GetActorLocation()-P->GetPawnViewLocation()).Rotation());
            Next();return;
        }
        if(Step==32)
        {
            if(T<.6)return;
            Capture(TEXT("Hillside"));Next();return;
        }
        if(Step==33)
        {
            if(T<1)return;
            Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER HANGAR COMPLETE"));FPlatformMisc::RequestExit(false);
        }
    }
};
namespace
{
struct FHangarRegistration
{
    FHangarAudit Audit;
    FDelegateHandle Handle;
    FHangarRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(&Audit,&FHangarAudit::Tick);}
    ~FHangarRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
} HangarRegistration;
}
