// Standalone Asterion regression. Only the explorer is repositioned for
// introductions. No animation, AI target or conversation state is injected.
#include "VoyagerCharacter.h"
#include "VoyagerVoice.h"
#include "Misc/FileHelper.h"
#include "VoyagerQuestions.h"
#include "VoyagerCitizen.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerHumanMesh.h"
#include "Camera/PlayerCameraManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerPresenceAudit
{
    enum class EStep : uint8 { Street, Shoulder, Armed, Blocked, Recovered, First, Meet, Talk, Reply, Typing, Answer, Spoken, Quiet, Done };

    bool CheckTopics()
    {
        using namespace VoyagerQuestions;
        const struct { const TCHAR* Text; int32 Topic; } Queries[]={
            {TEXT("Who are you?"),Identity},{TEXT("What is your name?"),Identity},
            {TEXT("How are you?"),Needs},{TEXT("What do you need?"),Needs},
            {TEXT("Where are you going?"),Destination},{TEXT("What do you do for a living?"),Work},
            {TEXT("Where do you work?"),Work},{TEXT("When does your shift start?"),Work},
            {TEXT("Where do you live?"),Home},{TEXT("Do you have money?"),Finance},
            {TEXT("How do I get a job?"),Hiring},{TEXT("How do I earn credits?"),Hiring},
            {TEXT("Where can I buy food?"),Market},{TEXT("How do I rent an apartment?"),Apartment},
            {TEXT("Where is my ship?"),Recall},{TEXT("Can I change my ship?"),Hangar},
            {TEXT("Where do I pay a fine?"),Law},{TEXT("How do I heal?"),Medicine},
            {TEXT("Where do I find ore?"),Mining},{TEXT("Where is the map?"),Navigation},
            {TEXT("How do I get ammo?"),Ammunition},{TEXT("Where can I explore?"),Discovery},
            {TEXT("Any tips?"),LocalTip},{TEXT("Where do I pay my bills?"),Household},
            {TEXT("How do I call my ship?"),Recall},{TEXT("What do you do for fun?"),Leisure},
            {TEXT("Thanks!"),Thanks},{TEXT("Your favorite thing?"),Favorite},
            {TEXT("Do you like ice cream?"),Unknown},{TEXT(""),Unknown}
        };
        const double StartTime=FPlatformTime::Seconds();
        for(const auto& Row:Queries)
        {
            const int32 Result=Resolve(Row.Text);
            if(Result!=Row.Topic)
            {
                UE_LOG(LogTemp,Error,TEXT("PRESENCE topic fixture '%s' expected=%d actual=%d"),Row.Text,Row.Topic,Result);
                return false;
            }
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER PRESENCE AUDIT topics=%d ms=%.3f"),int32(UE_ARRAY_COUNT(Queries)),(FPlatformTime::Seconds()-StartTime)*1000.);
        return Resolve(FString::ChrN(161,TEXT('a')))==Unknown;
    }

    struct FRun
    {
        EStep Stage=EStep::Street;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        TWeakObjectPtr<AVoyagerCitizen> Resident;
        TWeakObjectPtr<UStaticMeshComponent> Wall;
        FString Folder,Greeting;
        TArray<int32> Items;
        TArray<double> Frames;
        int32 Magazine=0,Minerals=0,Rescues=0,AttentiveFrames=0;
        float Health=0.f;
        double Since=0.,Previous=0.,LastTry=0.,MaxJaw=0.,JawArc=0.,EyeArc=0.,Turn=0.;
        FVector Start=FVector::ZeroVector,Aim=FVector::ZeroVector,OriginalFacing=FVector::ZeroVector;
        FQuat InitialJaw=FQuat::Identity,InitialEye=FQuat::Identity;
        bool Timed=false,Captured=false,Sampled=false;
        const bool VoiceTest=FParse::Param(FCommandLine::Get(),TEXT("VoyagerVoiceAudit"));
        bool ChatTurn=false;
        int32 Loud=0,Quiet=0,SpeakingFrames=0;
        double PeakEnvelope=0.,PeakMotion=0.;

        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER PRESENCE AUDIT FAIL stage=%d reason=%s"),int32(Stage),Reason);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Advance(EStep Next,double Now){Stage=Next;Since=Now;Captured=false;}
        bool Capture(const TCHAR* Name)
        {
            if(!Captured)
            {
                if(!Timed)FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),false,false);
                Captured=true;
                return false;
            }
            return !FScreenshotRequest::IsScreenshotRequested();
        }
        bool Visible(FName Tag)const
        {
            const auto* Part=Cast<USceneComponent>(Walker->FindComponentByTag(USceneComponent::StaticClass(),Tag));
            return Part&&Part->IsRegistered()&&Part->IsVisible();
        }
        bool View(AVoyagerController* PC,bool External,bool Armed)const
        {
            const auto* Mesh=Walker->GetMesh();
            const FVector Eye=Walker->GetPawnViewLocation();
            const FVector Offset=PC->PlayerCameraManager->GetCameraLocation()-Eye;
            const double Rearward=-Offset.Dot(Aim);
            const double AimDot=Walker->GetBaseAimRotation().Vector().Dot(Aim);
            const bool Body=Mesh&&Mesh->GetSkeletalMeshAsset()&&Mesh->IsVisible();
            const bool Pack=Visible(TEXT("VoyagerExplorerPack"));
            const bool Gun=Visible(TEXT("VoyagerWeapon"));
            const bool Hands=Visible(TEXT("VoyagerViewModel"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER PRESENCE AUDIT stage=%d rear_cm=%.1f aim_dot=%.4f body=%d pack=%d weapon=%d hands=%d"),
                int32(Stage),Rearward,AimDot,int32(Body),int32(Pack),int32(Gun),int32(Hands));
            return Walker->ExternalViewActive()==External&&Body==External&&Pack==External&&
                Gun==(External&&Armed)&&Hands==(!External&&Armed)&&Walker->bWeaponMode==Armed&&
                Walker->QuickSlot()==(Armed?1:0)&&AimDot>.999&&FVector::Dist(Walker->GetActorLocation(),Start)<8.&&
                (External?Rearward>70.:Offset.Size()<8.);
        }
        // A temporary wall behind the shoulder challenges the usual camera
        // sweep without moving the pawn, changing input or forcing a fallback.
        void BlockCamera()
        {
            auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
            if(!Cube)return Fail(TEXT("NO_COVER_MESH"));
            auto* Cover=NewObject<UStaticMeshComponent>(Walker->GetWorld()->GetWorldSettings());
            Cover->SetMobility(EComponentMobility::Static);
            Cover->SetStaticMesh(Cube);
            const FVector At=Walker->GetPawnViewLocation()-Aim*76.;
            Cover->SetWorldTransform(FTransform(Walker->GetActorQuat(),At,FVector(.21,2.,2.)));
            Cover->SetCollisionProfileName(TEXT("BlockAll"));
            Cover->SetGenerateOverlapEvents(false);
            Cover->RegisterComponent();
            Wall=Cover;
        }
        bool Introduce(AVoyagerController* PC)
        {
            auto* World=PC->GetWorld();
            AVoyagerCitizen* Best=nullptr;
            FVector Spot=FVector::ZeroVector;
            double Nearest=FMath::Square(10000.);
            for(TActorIterator<AVoyagerCitizen> It(World);It;++It)
            {
                if(!It->IsAlive()||It->IsIndoors()||It->IsAlarmed()||It->InHomeAction()||
                   It->SiteIndex()!=0||It->PlanetIndex()!=Voyager::HomePlanet||It->IsSecurityGuard())continue;
                const FVector Base=It->GetActorLocation();
                const double Distance=FVector::DistSquared(Base,Start);
                if(Distance>=Nearest||!It->FindComponentByClass<UVoyagerHumanMesh>())continue;
                const FVector Up=It->GetActorUpVector();
                FCollisionQueryParams Query(SCENE_QUERY_STAT(PresenceMeet),false,Walker.Get());
                Query.AddIgnoredActor(*It);
                for(double Angle:{80.,-80.,125.,-125.,55.,-55.})
                {
                    const FVector Foot=Base+It->GetActorForwardVector().RotateAngleAxis(Angle,Up)*123.;
                    FHitResult Floor;
                    if(!World->LineTraceSingleByChannel(Floor,Foot+Up*60.,Foot-Up*65.,ECC_Pawn,Query)||
                        Floor.bStartPenetrating||Floor.ImpactNormal.Dot(Up)<.90)continue;
                    const FVector Point=Floor.ImpactPoint+Up*93.;
                    if(World->OverlapBlockingTestByChannel(Point,FQuat::FindBetweenNormals(FVector::UpVector,Up),
                        ECC_Pawn,FCollisionShape::MakeCapsule(34.f,88.f),Query))continue;
                    if(World->LineTraceTestByChannel(Point+Up*64.,Base+Up*155.,ECC_Visibility,Query))continue;
                    Best=*It;Spot=Point;Nearest=Distance;
                    break;
                }
            }
            if(!Best)return false;
            const FVector Up=Best->GetActorUpVector();
            const FVector Face=Best->GetActorLocation()+Up*151.;
            const FRotator Facing=Voyager::TangentRotation(Up,Face-Spot);
            auto* Movement=Walker->GetCharacterMovement();
            Movement->StopMovementImmediately();
            Walker->SetActorLocationAndRotation(Spot,Facing,false,nullptr,ETeleportType::TeleportPhysics);
            Movement->SetGravityDirection(-Up);
            Movement->SetMovementMode(MOVE_Falling);
            PC->SetControlRotation(FRotationMatrix::MakeFromXZ(Face-Walker->GetPawnViewLocation(),Up).Rotator());
            if(Walker->FocusedCitizen()!=Best||!Walker->HomeUsePrompt().IsEmpty())return false;
            OriginalFacing=Best->GetActorForwardVector();
            Walker->ServerInteract();
            if(PC->ConversationTarget.Get()!=Best||PC->ConversationSpeech.IsEmpty())return false;
            Resident=Best;
            Greeting=PC->ConversationSpeech;
            return true;
        }

        void ObserveFace()
        {
            const auto* Mesh=Resident->FindComponentByClass<UVoyagerHumanMesh>();
            if(!Mesh||!Mesh->IsVisible()||!Mesh->IsAttending()||Mesh->IsRunningParallelEvaluation())return;
            if(Mesh->GetBoneIndex(TEXT("jaw"))==INDEX_NONE||Mesh->GetBoneIndex(TEXT("eye_L"))==INDEX_NONE)
                return Fail(TEXT("FACIAL_JOINTS"));
            ++AttentiveFrames;
            const auto Jaw=Mesh->GetSocketTransform(TEXT("jaw"),RTS_ParentBoneSpace).GetRotation();
            const auto Eye=Mesh->GetSocketTransform(TEXT("eye_L"),RTS_ParentBoneSpace).GetRotation();
            if(!Sampled)
            {
                InitialJaw=Jaw;
                InitialEye=Eye;
                Sampled=true;
            }
            JawArc=FMath::Max(JawArc,FMath::RadiansToDegrees(Jaw.AngularDistance(InitialJaw)));
            EyeArc=FMath::Max(EyeArc,FMath::RadiansToDegrees(Eye.AngularDistance(InitialEye)));
            MaxJaw=FMath::Max(MaxJaw,double(Mesh->JawOpeningDegrees()));
            Turn=FMath::Max(Turn,FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(OriginalFacing.Dot(Resident->GetActorForwardVector()),-1.,1.))));
        }

        void Finish(AVoyagerGameMode* GM)
        {
            if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE"));
            const auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Presence"),0));
            if(!Save||Save->bInvalidCityPayload||Save->Items!=Items||Save->Minerals!=Minerals||
                !Voyager::IsCityPlanet(Save->SystemSeed,Save->PlanetIndex))return Fail(TEXT("READBACK"));
            if(Timed&&Frames.Num()>1)
            {
                Frames.Sort();
                double Total=0.;
                for(double Ms:Frames)Total+=Ms;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER PRESENCE AUDIT TIMING frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                    Frames.Num(),1000.*Frames.Num()/Total,Frames[Frames.Num()*95/100],Frames.Last());
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER PRESENCE AUDIT COMPLETE third=1 armed=1 fallback=1 first=1 conversation=1 question=1 save=1 hp=%.1f magazine=%d"),
                Health,Magazine);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            const double Now=PC->GetWorld()->GetTimeSeconds();
            if(!Walker.IsValid()&&Stage==EStep::Street&&!Since)
            {
                Since=Now;
                if(!CheckTopics())return Fail(TEXT("TOPICS"));
                if(!FParse::Value(FCommandLine::Get(),TEXT("PresenceOutput="),Folder))return Fail(TEXT("FOLDER"));
                Timed=FParse::Param(FCommandLine::Get(),TEXT("PresenceNoCaptures"));
                Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
                if(!Walker.IsValid()||Walker->ThirdPersonEnabled()||Walker->QuickSlot()!=0)return Fail(TEXT("START"));
                Walker->DisableInput(PC);
                PC->SetIgnoreMoveInput(true);
                PC->SetIgnoreLookInput(true);
                Items=PS->Items;
                Health=Walker->Health;
                Magazine=PC->Magazine;
                Minerals=PS->Minerals;
                Rescues=Walker->RescueCount();
                Start=Walker->GetActorLocation();
                Aim=Walker->GetActorForwardVector();
                // Pick a free shoulder angle at the actual market spawn.
                const FVector Up=Walker->GetActorUpVector(),Eye=Walker->GetPawnViewLocation();
                FCollisionQueryParams Query(SCENE_QUERY_STAT(PresenceMarket),false,Walker.Get());
                bool Clear=false;
                for(double Angle:{0.,30.,-30.,65.,-65.,100.,-100.,135.,-135.,180.})
                {
                    const FVector Dir=Aim.RotateAngleAxis(Angle,Up);
                    const FVector Goal=Eye-Dir*250.+Up.Cross(Dir)*54.+Up*26.;
                    if(PC->GetWorld()->SweepTestByChannel(Eye,Goal,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(26.f),Query))continue;
                    Aim=Dir;
                    PC->SetControlRotation(FRotationMatrix::MakeFromXZ(Aim,Up).Rotator());
                    Clear=true;
                    break;
                }
                if(!Clear)
                {
                    FHitResult Hit;
                    PC->GetWorld()->SweepSingleByChannel(Hit,Eye,Eye-Aim*235.+Up*24.,FQuat::Identity,
                        ECC_Visibility,FCollisionShape::MakeSphere(16.f),Query);
                    UE_LOG(LogTemp,Error,TEXT("No shoulder clearance behind %s at %s. Hit %s %s dist=%.2f"), *Aim.ToString(),*Eye.ToString(),
                        *GetNameSafe(Hit.GetActor()),*GetNameSafe(Hit.GetComponent()),Hit.Distance);
                    return Fail(TEXT("MARKET_OBSTRUCTION"));
                }
            }
            const double Age=Now-Since;
            if(Age>(Stage==EStep::Spoken?33.:12.))return Fail(TEXT("TIMEOUT"));
            if(!Walker.IsValid()||PC->GetPawn()!=Walker.Get()||Walker->RescueCount()!=Rescues||
               Walker->Health!=Health||Health<=0.f||PS->WantedStars||PC->Magazine!=Magazine||PS->Items!=Items||
               PS->Minerals!=Minerals||!Voyager::IsCityPlanet(State->SystemSeed,State->PlanetIndex))return Fail(TEXT("STATE"));
            if(Timed)
            {
                const double WallTime=FPlatformTime::Seconds();
                if(Previous)Frames.Add((WallTime-Previous)*1000.);
                Previous=WallTime;
            }
            if(Stage<=EStep::First)
            {
                if(Age<(Stage==EStep::Blocked?.55:1.35))return;
                const bool Preference=Stage>=EStep::Shoulder&&Stage<=EStep::Recovered;
                const bool External=Preference&&Stage!=EStep::Blocked;
                if(Walker->ThirdPersonEnabled()!=Preference||Walker->ExternalViewActive()!=External)
                {
                    if(Age<3.)return;
                    UE_LOG(LogTemp,Error,TEXT("Camera preference=%d deployed=%d rig=%d up=%s forward=%s aim=%s location=%s"),
                        int32(Walker->ThirdPersonEnabled()),int32(Walker->ExternalViewActive()),int32(Walker->GetMesh()->GetSkeletalMeshAsset()!=nullptr),
                        *Walker->GetActorUpVector().ToString(),*Walker->GetViewRotation().Vector().ToString(),*Aim.ToString(),*Walker->GetActorLocation().ToString());
                    return Fail(TEXT("CAMERA_STATE"));
                }
                if(!Captured&&!View(PC,External,Stage>=EStep::Armed))return Fail(TEXT("PRESENTATION"));
                if(Stage==EStep::Street)
                {
                    if(!Capture(TEXT("Market")))return;
                    Walker->ToggleThirdPerson();
                    Advance(EStep::Shoulder,Now);
                }
                else if(Stage==EStep::Shoulder)
                {
                    if(!Capture(TEXT("Shoulder")))return;
                    Walker->ToggleWeapon();
                    Advance(EStep::Armed,Now);
                }
                else if(Stage==EStep::Armed)
                {
                    if(!Capture(TEXT("Armed")))return;
                    Advance(EStep::Blocked,Now);
                    BlockCamera();
                }
                else if(Stage==EStep::Blocked)
                {
                    if(!Wall.IsValid())return Fail(TEXT("WALL"));
                    Wall->DestroyComponent();
                    Advance(EStep::Recovered,Now);
                }
                else if(Stage==EStep::Recovered)
                {
                    Walker->ToggleThirdPerson();
                    Advance(EStep::First,Now);
                }
                else
                {
                    if(!Capture(TEXT("FirstPerson")))return;
                    Walker->ToggleWeapon();
                    Advance(EStep::Meet,Now);
                }
                return;
            }
            if(Stage==EStep::Meet)
            {
                if(Now-LastTry<.65||Age<.45)return;
                if(Walker->bWeaponMode||Walker->QuickSlot()!=0)return Fail(TEXT("STOW"));
                LastTry=Now;
                if(Introduce(PC))Advance(EStep::Talk,Now);
                return;
            }
            if(!Resident.IsValid()||PC->ConversationTarget.Get()!=Resident.Get()||!Resident->IsAlive()||
               PC->ConversationTime<=0.f||PC->ConversationSpeech.IsEmpty())return Fail(TEXT("CONVERSATION"));
            if(Stage==EStep::Typing)
            {
                if(Age<.3)return;
                auto& App=FSlateApplication::Get();
                const auto Press=[&App](FKey Key)
                {
                    const FKeyEvent Event(Key,FModifierKeysState(),0u,false,0,0);
                    App.ProcessKeyDownEvent(Event);
                    App.ProcessKeyUpEvent(Event);
                };
                if(!PC->IsAskingQuestion())return Fail(TEXT("QUESTION_FOCUS"));
                Press(EKeys::Escape);
                if(PC->IsAskingQuestion()||PC->bMenuVisible)return Fail(TEXT("QUESTION_CANCEL"));
                PC->BeginQuestion();
                for(const TCHAR C:FString(TEXT("How do I recall my ship?")))
                    App.ProcessKeyCharEvent(FCharacterEvent(C,FModifierKeysState(),0u,false));
                Press(EKeys::Enter);
                if(PC->IsAskingQuestion()||PC->bMenuVisible||!PC->ConversationSpeech.Contains(TEXT("[L]")))
                    return Fail(TEXT("RECALL_ADVICE"));
                Advance(EStep::Answer,Now);
                return;
            }
            if(Stage==EStep::Answer)
            {
                if(Age<1.15||!Capture(TEXT("ShipRecall")))return;
                if(VoiceTest)
                {
                    // PCM is a synthetic question supplied by the test runner.
                    // Never fall through to an actual input device.
                    TArray<uint8> Bytes;
                    if(!PC->DialogueVoice||!PC->DialogueVoice->CanSpeak()||
                       !FFileHelper::LoadFileToArray(Bytes,*(Folder/TEXT("Question.pcm")))||
                       Bytes.Num()!=128000)return Fail(TEXT("VOICE_SETUP"));
                    TArray<int16> Samples;
                    Samples.SetNumUninitialized(Bytes.Num()/2);
                    FMemory::Memcpy(Samples.GetData(),Bytes.GetData(),Bytes.Num());
                    PC->DialogueVoice->Push(MoveTemp(Samples));
                    Advance(EStep::Spoken,Now);
                    return;
                }
                Walker->ServerEndTalk();
                Finish(GM);
                return;
            }
            if(Stage==EStep::Spoken)
            {
                auto& Audio=*PC->DialogueVoice;
                if(!Audio.HasAudio())
                {
                    if(Audio.IsBusy())return;
                    if(!SpeakingFrames)
                    {
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE no playback status=%s"),*Audio.Status());
                        return Fail(TEXT("VOICE_PLAYBACK"));
                    }
                    Advance(EStep::Quiet,Now);
                    return;
                }
                const auto* Face=Resident->FindComponentByClass<UVoyagerHumanMesh>();
                if(!Face||!Face->IsAttending())return;
                ++SpeakingFrames;
                PeakEnvelope=FMath::Max(PeakEnvelope,double(Audio.Opening()));
                PeakMotion=FMath::Max(PeakMotion,double(Face->JawOpeningDegrees()));
                if(Audio.Opening()>.35f&&Face->JawOpeningDegrees()>1.2f)++Loud;
                if(Audio.Opening()<.05f&&Face->JawOpeningDegrees()<1.f)++Quiet;
                if(Loud>=6&&!Captured)Capture(ChatTurn?TEXT("SmallTalk"):TEXT("Spoken"));
                return;
            }
            if(Stage==EStep::Quiet)
            {
                if(Age<.4)return;
                const auto& Audio=*PC->DialogueVoice;
                const auto* Face=Resident->FindComponentByClass<UVoyagerHumanMesh>();
                UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE SYNC frames=%d voiced=%d quiet=%d peak=%.3f jaw=%.2f rest=%.2f"),
                    SpeakingFrames,Loud,Quiet,PeakEnvelope,PeakMotion,Face?Face->JawOpeningDegrees():-1.f);
                if(!Face||Loud<12||Quiet<3||Face->JawOpeningDegrees()>.12f||PeakMotion>7.51||
                   Audio.UsedOllama()==FParse::Param(FCommandLine::Get(),TEXT("NoVoyagerLocalAI")))
                    return Fail(TEXT("VOICE_SYNC_OR_MODEL"));
                if(!ChatTurn)
                {
                    if(!Audio.Transcript().Contains(TEXT("ship"))||Audio.Topic()!=VoyagerQuestions::Recall||
                       !PC->ConversationSpeech.Contains(TEXT("[L]")))return Fail(TEXT("VOICE_ANSWER"));
                    if(Audio.UsedOllama())
                    {
                        TArray<uint8> Bytes;
                        if(!FFileHelper::LoadFileToArray(Bytes,*(Folder/TEXT("SmallTalk.pcm")))||
                           Bytes.Num()!=128000)return Fail(TEXT("CHAT_FIXTURE"));
                        TArray<int16> Samples;
                        Samples.SetNumUninitialized(Bytes.Num()/2);
                        FMemory::Memcpy(Samples.GetData(),Bytes.GetData(),Bytes.Num());
                        ChatTurn=true;
                        Loud=Quiet=SpeakingFrames=0;
                        PeakEnvelope=PeakMotion=0.;
                        PC->DialogueVoice->Push(MoveTemp(Samples));
                        Advance(EStep::Spoken,Now);
                        return;
                    }
                }
                else if(!Audio.Transcript().Contains(TEXT("music"))||Audio.Topic()!=VoyagerQuestions::Unknown||
                        PC->ConversationSpeech==VoyagerQuestions::Advice(VoyagerQuestions::Unknown,0,0))
                    return Fail(TEXT("CHAT_ANSWER"));
                PC->ToggleVoices();
                if(Audio.CanSpeak()||Audio.HasAudio())return Fail(TEXT("VOICE_MUTE"));
                PC->ToggleVoices();
                PC->BeginQuestion();
                if(Audio.IsBusy()||Audio.HasAudio()||!PC->IsAskingQuestion())return Fail(TEXT("VOICE_CANCEL"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE PASS recognition=1 answer=1 playback=1 jaw=1 mute=1 cancel=1"));
                Walker->ServerEndTalk();
                Finish(GM);
                return;
            }
            ObserveFace();
            if(Stage==EStep::Done)return;
            if(Stage==EStep::Talk)
            {
                if(VoiceTest&&PC->DialogueVoice->IsBusy())return;
                if(VoiceTest&&Age>10.&&MaxJaw<2.)
                {
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE greeting frames=%d jaw=%.3f playing=%d status=%s"),
                        AttentiveFrames,MaxJaw,int32(PC->DialogueVoice->HasAudio()),*PC->DialogueVoice->Status());
                    return Fail(TEXT("GREETING_AUDIO"));
                }
                if(Age<1.2||!Capture(TEXT("Resident"))||Age<2.7||(VoiceTest&&MaxJaw<2.))return;
                Walker->ServerTalk(1);
                Advance(EStep::Reply,Now);
                return;
            }
            if(Age<2.1)return;
            const auto ToPlayer=FVector::VectorPlaneProject(Walker->GetActorLocation()-Resident->GetActorLocation(),
                Resident->GetActorUpVector()).GetSafeNormal();
            const double Alignment=ToPlayer.Dot(Resident->GetActorForwardVector());
            UE_LOG(LogTemp,Display,TEXT("VOYAGER PRESENCE AUDIT citizen=%d turn_deg=%.1f facing_dot=%.3f attention_frames=%d jaw_deg=%.2f jaw_arc_deg=%.3f eye_arc_deg=%.3f"),
                Resident->OrdinalIndex(),Turn,Alignment,AttentiveFrames,MaxJaw,JawArc,EyeArc);
            if(Turn<25.||Alignment<.95||Greeting==PC->ConversationSpeech||AttentiveFrames<3||
               MaxJaw<.5||JawArc<.1||EyeArc<.02)return Fail(TEXT("GAZE_OR_SPEECH"));
            PC->BeginQuestion();
            if(!PC->IsAskingQuestion())return Fail(TEXT("QUESTION_OPEN"));
            Advance(EStep::Typing,Now);
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerPresenceAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<10.)return;
        static FRun Run;
        if(Run.Stage==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(!PC||!GM||!State||!PS||!PC->GetPawn()||!PC->PlayerCameraManager)return;
        Run.Update(PC,GM,State,PS);
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
