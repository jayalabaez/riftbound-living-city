#pragma once
#include "CoreMinimal.h"

// Private Win64 model process. Serializes both directions of inference and
// keeps only the newest unstarted request if the player interrupts a line.
class FVoyagerSpeechWorker : public TSharedFromThis<FVoyagerSpeechWorker>
{
public:
    using FCallback = TFunction<void(TArray<uint8>)>;
    static bool Installed();
    void Speak(const FString& Line, uint32 Speaker, uint32 Rate, FCallback Callback);
    void Recognize(TArray<int16> Samples, FCallback Callback);
    void Cancel();
    void Shutdown();

private:
    struct FJob
    {
        uint32 Operation=0, Speaker=0, Rate=0;
        TArray<uint8> Data;
        FCallback Callback;
    };
    struct FPipe;
    TSharedPtr<FPipe, ESPMode::ThreadSafe> Pipe;
    FJob Next;
    bool Busy=false;
    uint64 Serial=0;
    void Queue(FJob Job);
};
