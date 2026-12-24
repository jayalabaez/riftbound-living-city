#pragma once

#include "CoreMinimal.h"

namespace VoyagerSpokenQuestion
{
    struct FSession;
    using FHandle = TSharedPtr<FSession, ESPMode::ThreadSafe>;

    // Game thread only, including deferred completion. Submit only the topic.
    // SocialLine is local flavor for an acknowledged Unknown reply. Never send it.
    FHandle Begin(const FString& Transcript, int32 PreviousTopic, const FString& Job,
                  TFunction<void(int32 Topic, bool bUsedModel, FString SocialLine)> Callback);
    void Cancel(FHandle Session);
    void Prepare();
}
