#include "VoyagerVoice.h"
#include "VoyagerCharacter.h"
#include "VoyagerCitizen.h"
#include "VoyagerGameMode.h"
#include "VoyagerLocalAI.h"
#include "VoyagerQuestions.h"
#include "VoyagerSpeechWorker.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Sound/SoundWaveProcedural.h"

namespace
{
    bool Foreground()
    {
        return FSlateApplication::IsInitialized() && FSlateApplication::Get().IsActive();
    }

    bool VoiceAudit()
    {
        return FParse::Param(FCommandLine::Get(),TEXT("VoyagerVoiceAudit"));
    }
}

void AVoyagerController::BeginSpeech()
{
    if(DialogueVoice&&ConversationTime>0.f&&Foreground())DialogueVoice->Push();
}
void AVoyagerController::EndSpeech()
{
    if(DialogueVoice&&Foreground())DialogueVoice->Release();
    else if(DialogueVoice&&DialogueVoice->IsBusy())DialogueVoice->Interrupt();
}
void AVoyagerController::ToggleVoices()
{
    if(DialogueVoice&&ConversationTime>0.f&&!bMenuVisible)DialogueVoice->Toggle();
}

FVoyagerVoice::FVoyagerVoice(AVoyagerController* InOwner) : Owner(InOwner)
{
    Installed=!FParse::Param(FCommandLine::Get(),TEXT("NoVoyagerVoice")) &&
        (!FApp::IsUnattended()||VoiceAudit()) && FVoyagerSpeechWorker::Installed();
    if(Installed)Worker=MakeShared<FVoyagerSpeechWorker>();
}

FVoyagerVoice::~FVoyagerVoice()
{
    Close();
    if(Worker)Worker->Shutdown();
}

bool FVoyagerVoice::CanSpeak() const
{
    return Installed&&!Muted&&Owner.IsValid()&&Owner->GetWorld()&&Owner->GetWorld()->AllowAudioPlayback();
}

bool FVoyagerVoice::HasAudio() const
{
    return Sound.IsValid()&&Sound->IsPlaying();
}

bool FVoyagerVoice::IsBusy() const
{
    return Waiting||Recording.IsValid()||Reasoning.IsValid()||Awaiting!=INDEX_NONE;
}

bool FVoyagerVoice::Current(uint64 Id) const
{
    auto* PC=Owner.Get();
    const auto* Citizen=Speaker.Get();
    if(Id!=Generation||!PC||!Citizen||PC->ConversationTarget!=Speaker||!Citizen->IsAlive()||
       !PC->IsLocalController()||PC->ConversationTime<=0.f||PC->bMenuVisible||PC->bCityPhoneVisible||
       PC->bNavigationOpen||PC->bBackpackVisible||!PC->GetWorld())return false;
    const auto* Pawn=Cast<AVoyagerCharacter>(PC->GetPawn());
    const auto* State=PC->GetWorld()->GetGameState<AVoyagerState>();
    return Pawn&&Pawn->Health>0&&State&&!State->bTransitioning&&Citizen->SystemIndex()==State->SystemSeed&&
        FVector::DistSquared(Pawn->GetActorLocation(),Citizen->GetActorLocation())<=FMath::Square(500.);
}

void FVoyagerVoice::Interrupt()
{
    ++Generation;
    VoyagerMicrophone::Cancel(MoveTemp(Recording));
    VoyagerSpokenQuestion::Cancel(MoveTemp(Reasoning));
    if(Worker)Worker->Cancel();
    if(auto* Source=Sound.Get())Source->Stop();
    Sound.Reset();
    Waiting=Held=UsedModel=false;
    Stream.Reset();
    Envelope.Reset();
    PlaybackStart=-1.;
    Awaiting=INDEX_NONE;
    Caption.Reset();
    Heard.Reset();
    SocialLine.Reset();
}

void FVoyagerVoice::Close()
{
    Interrupt();
    Speaker.Reset();
    LastTopic=INDEX_NONE;
}

void FVoyagerVoice::Reply(int32 NewTopic)
{
    auto* PC=Owner.Get();
    if(!PC)return;
    const bool Answer=Speaker==PC->ConversationTarget&&Awaiting==NewTopic;
    FString Prior=Answer?MoveTemp(Heard):FString();
    const bool Model=Answer&&UsedModel;
    if(Answer&&NewTopic==VoyagerQuestions::Unknown&&Speaker.IsValid()&&!Speaker->IsAlarmed()&&
       !SocialLine.IsEmpty()&&PC->ConversationSpeech==VoyagerQuestions::Advice(NewTopic,0,0))
        PC->ConversationSpeech=MoveTemp(SocialLine);
    Interrupt();
    Speaker=PC->ConversationTarget;
    LastTopic=NewTopic;
    Heard=MoveTemp(Prior);
    UsedModel=Model;
    if(!Current(Generation))return;
    if(CanSpeak())
    {
        Say(PC->ConversationSpeech);
        if(NewTopic==VoyagerQuestions::Greeting)VoyagerSpokenQuestion::Prepare();
    }
    else if(!Installed)Caption=TEXT("TEXT ONLY   /   Voice pack unavailable");
    else if(Muted)Caption=TEXT("VOICES MUTED");
}

void FVoyagerVoice::Toggle()
{
    if(!Installed)return;
    Interrupt();
    Muted=!Muted;
    if(CanSpeak()&&Current(Generation))
    {
        UVoyagerLocalAI::CancelConversation(Owner.Get());
        Say(Owner->ConversationSpeech);
    }
    else Caption=Muted?TEXT("VOICES MUTED"):TEXT("AUDIO UNAVAILABLE");
}

void FVoyagerVoice::Say(const FString& Line)
{
    const uint32 Seed=Speaker->VoiceSeed();
    const bool Female=!Speaker->IsSecurityGuard()&&Seed%3==0;
    const uint32 Voice=((Seed>>5)%4)*2+uint32(Female);
    // Measured on the same two-sentence line. Two voices naturally take
    // about 50% longer than the rest at a common speed.
    const uint32 Rate=(Voice==1||Voice==6?110u:99u)+(Seed>>13)%6;
    Waiting=true;
    Caption=TEXT("PREPARING VOICE");
    Started=FPlatformTime::Seconds();
    Worker->Speak(Line,Voice,Rate,[Weak=AsWeak(),Id=Generation,Voice](TArray<uint8> Audio)
    {
        auto Self=Weak.Pin();
        if(!Self||!Self->Current(Id))return;
        Self->Waiting=false;
        if(VoiceAudit())
            UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE AUDIO speaker=%u bytes=%d ready_ms=%.1f"),
                Voice,Audio.Num(),(FPlatformTime::Seconds()-Self->Started)*1000.);
        Self->Play(MoveTemp(Audio));
    });
}

void FVoyagerVoice::Play(TArray<uint8> Audio)
{
    Caption=TEXT("VOICE UNAVAILABLE   /   Subtitles active");
    if(!CanSpeak()||Audio.IsEmpty())return;
    auto* Wave=NewObject<USoundWaveProcedural>();
    Wave->SetSampleRate(24000);
    Wave->NumChannels=1;
    Wave->Duration=Audio.Num()/48000.f;
    Wave->SoundGroup=SOUNDGROUP_Voice;
    // Keep consuming the current line when the mixer attenuates a
    // background window. Do not override any device or volume settings.
    Wave->VirtualizationMode=EVirtualizationMode::PlayWhenSilent;
    Wave->QueueAudio(Audio.GetData(),Audio.Num());
    auto* Source=UGameplayStatics::CreateSound2D(Owner.Get(),Wave,.92f);
    if(!Source)return;
    Sound=Source;
    Caption.Reset();
    // Measure the actual synthesized PCM before device gain or focus mute.
    // One 20 ms window per value, at most 950 floats for the current line.
    Stream=Wave;
    TotalBytes=Audio.Num();
    const auto* Samples=reinterpret_cast<const int16*>(Audio.GetData());
    const int32 Count=TotalBytes/2;
    constexpr int32 Window=480;
    Envelope.Reserve((Count+Window-1)/Window);
    for(int32 Begin=0;Begin<Count;Begin+=Window)
    {
        const int32 End=FMath::Min(Begin+Window,Count);
        double Energy=0.;
        for(int32 I=Begin;I<End;++I)Energy+=double(Samples[I])*Samples[I];
        const double Rms=FMath::Sqrt(Energy/(End-Begin))/32768.;
        Envelope.Add(float(FMath::Sqrt(FMath::Clamp((Rms-.007)*6.,0.,1.))));
    }
    Source->Play();
    Source->StopDelayed(Wave->Duration+.15f);
}

float FVoyagerVoice::Opening() const
{
    if(!Installed)return -1.f;
    auto* Wave=Stream.Get();
    const UWorld* World=Owner.IsValid()?Owner->GetWorld():nullptr;
    if(!Wave||!World||!HasAudio()||PlaybackStart<0.)return 0.f;
    // Mixer reads are batched and can run ahead of the speaker. Smooth the
    // cursor with game time, never advancing beyond samples actually read.
    const double Read=(TotalBytes-Wave->GetAvailableAudioByteCount())/48000.;
    const double Played=World->GetTimeSeconds()-PlaybackStart;
    const double Position=FMath::Min(Played,Read)*50.;
    const int32 Index=FMath::FloorToInt(Position);
    if(!Envelope.IsValidIndex(Index))return 0.f;
    const float Next=Envelope.IsValidIndex(Index+1)?Envelope[Index+1]:0.f;
    return FMath::Lerp(Envelope[Index],Next,float(Position-Index));
}

void FVoyagerVoice::Push(TArray<int16> Fixture)
{
    if(!Current(Generation))return;
    const bool Test=!Fixture.IsEmpty()&&VoiceAudit();
    if(!Test&&(!Fixture.IsEmpty()||FApp::IsUnattended()||!Foreground()))return;
    Interrupt();
    if(!Worker){Caption=TEXT("Voice pack missing. Press 4 to type.");return;}
    UVoyagerLocalAI::CancelConversation(Owner.Get());
    Started=FPlatformTime::Seconds();
    if(Test){Transcribe(MoveTemp(Fixture),{});return;}
    Held=true;
    Caption=TEXT("LISTENING   /   Release T to send");
    Recording=VoyagerMicrophone::Begin([Weak=AsWeak(),Id=Generation](TArray<int16> Samples,FString Error)
    {
        auto Self=Weak.Pin();
        if(!Self||!Self->Current(Id)||!Foreground())return;
        Self->Transcribe(MoveTemp(Samples),MoveTemp(Error));
    });
}

void FVoyagerVoice::Release()
{
    if(!Recording||!Held)return;
    Held=false;
    Caption=TEXT("TRANSCRIBING");
    VoyagerMicrophone::Release(Recording);
}

void FVoyagerVoice::Transcribe(TArray<int16> Samples,FString Error)
{
    Recording.Reset();
    Held=false;
    if(!Error.IsEmpty()){Caption=MoveTemp(Error);return;}
    Caption=TEXT("TRANSCRIBING");
    Waiting=true;
    Started=FPlatformTime::Seconds();
    Worker->Recognize(MoveTemp(Samples),[Weak=AsWeak(),Id=Generation](TArray<uint8> Bytes)
    {
        auto Self=Weak.Pin();
        if(!Self||!Self->Current(Id))return;
        Self->Waiting=false;
        if(Bytes.IsEmpty()){Self->Caption=TEXT("Didn't catch that. Try again or press 4 to type.");return;}
        Bytes.Add(0);
        const FString Question=UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData()));
        if(VoiceAudit())
            UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE TRANSCRIBED chars=%d elapsed_ms=%.1f"),
                Question.Len(),(FPlatformTime::Seconds()-Self->Started)*1000.);
        Self->Route(Question);
    });
}

void FVoyagerVoice::Route(const FString& Question)
{
    if(Question.IsEmpty()||Question.Len()>160){Caption=TEXT("Try a shorter question.");return;}
    Heard=Question;
    Caption=TEXT("THINKING");
    Started=FPlatformTime::Seconds();
    Reasoning=VoyagerSpokenQuestion::Begin(Heard,LastTopic,Speaker->RoleName(),
        [Weak=AsWeak(),Id=Generation](int32 TopicId,bool Model,FString Chat)
        {
            auto Self=Weak.Pin();
            if(!Self||!Self->Current(Id))return;
            Self->Reasoning.Reset();
            Self->Sent=FPlatformTime::Seconds();
            Self->Caption=TEXT("WAITING FOR REPLY");
            Self->Awaiting=TopicId;
            Self->UsedModel=Model;
            Self->SocialLine=MoveTemp(Chat);
            if(VoiceAudit())
                UE_LOG(LogTemp,Display,TEXT("VOYAGER VOICE TOPIC id=%d ollama=%d social=%d elapsed_ms=%.1f"),
                    TopicId,int32(Model),int32(!Self->SocialLine.IsEmpty()),(Self->Sent-Self->Started)*1000.);
            if(auto* Pawn=Cast<AVoyagerCharacter>(Self->Owner->GetPawn()))Pawn->ServerTalk(TopicId);
        });
}

void FVoyagerVoice::Update()
{
    const double Now=FPlatformTime::Seconds();
    if(!Current(Generation)||(!VoiceAudit()&&IsBusy()&&!Foreground()))
    {
        if(IsBusy()||Sound.IsValid()||!Heard.IsEmpty())Interrupt();
        return;
    }
    if(PlaybackStart<0.&&Stream.IsValid()&&Stream->GetAvailableAudioByteCount()<TotalBytes)
        PlaybackStart=Owner->GetWorld()->GetTimeSeconds();
    if(Held&&Now-Started>=8.)Release();
    if((Awaiting!=INDEX_NONE&&Now-Sent>3.)||((Recording||Waiting||Reasoning)&&Now-Started>13.))
    {
        Interrupt();
        Caption=TEXT("No reply. Move closer or try again.");
    }
}
