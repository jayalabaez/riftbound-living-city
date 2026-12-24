#pragma once
#include "CoreMinimal.h"
#include "VoyagerMicrophone.h"
#include "VoyagerSpokenQuestion.h"

class AVoyagerController;
class AVoyagerCitizen;
class UAudioComponent;
class USoundWaveProcedural;
class FVoyagerSpeechWorker;

// One local conversation channel, independent of the population size.
class FVoyagerVoice : public TSharedFromThis<FVoyagerVoice>
{
public:
    explicit FVoyagerVoice(AVoyagerController* InOwner);
    ~FVoyagerVoice();
    void Reply(int32 Topic);
    void Interrupt();
    void Close();
    void Push(TArray<int16> Fixture = {});
    void Release();
    void Toggle();
    void Update();
    float Opening() const;
    const FString& Status() const { return Caption; }
    const FString& Transcript() const { return Heard; }
    bool HasAudio() const;
    bool CanSpeak() const;
    bool IsBusy() const;
    bool UsedOllama() const { return UsedModel; }
    int32 Topic() const { return LastTopic; }
private:
    TWeakObjectPtr<AVoyagerController> Owner;
    TWeakObjectPtr<AVoyagerCitizen> Speaker;
    TWeakObjectPtr<UAudioComponent> Sound;
    TWeakObjectPtr<USoundWaveProcedural> Stream;
    TArray<float> Envelope;
    int32 TotalBytes=0;
    double PlaybackStart=-1.;
    TSharedPtr<FVoyagerSpeechWorker> Worker;
    VoyagerMicrophone::FHandle Recording;
    VoyagerSpokenQuestion::FHandle Reasoning;
    FString Caption, Heard, SocialLine;
    uint64 Generation=0;
    double Started=0., Sent=0.;
    int32 LastTopic=INDEX_NONE, Awaiting=INDEX_NONE;
    bool Muted=false, Waiting=false, Held=false, UsedModel=false, Installed=false;

    void Say(const FString& Line);
    void Play(TArray<uint8> Audio);
    void Transcribe(TArray<int16> Samples, FString Error);
    void Route(const FString& Question);
    bool Current(uint64 Id) const;
};
