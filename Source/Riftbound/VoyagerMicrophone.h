#pragma once

#include "CoreMinimal.h"

namespace VoyagerMicrophone
{
    struct FSession;
    using FHandle = TSharedPtr<FSession, ESPMode::ThreadSafe>;

    // Game thread only. Captures up to eight seconds of mono, 16 kHz PCM16.
    // Callback on the game thread receives either samples or a short error.
    FHandle Begin(TFunction<void(TArray<int16> Samples, FString Error)> Callback);

    // Release submits the utterance. Cancel discards it, including any result
    // that has already been queued for delivery on the game thread.
    void Release(FHandle Session);
    void Cancel(FHandle Session);
}
