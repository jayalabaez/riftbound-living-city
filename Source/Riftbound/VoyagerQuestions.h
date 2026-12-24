#pragma once
#include "CoreMinimal.h"

namespace VoyagerQuestions
{
    // Existing greeting, daily life and directions keep their wire values.
    enum ETopic : int32
    {
        Greeting, Life, Directions, Identity, Work, Home, Needs, Destination, Finance,
        Market, Hiring, Apartment, Law, Recall, Hangar, Medicine, Mining, Navigation,
        Ammunition, Discovery, Household, LocalTip, Unknown, Thanks, Leisure, Favorite, Count
    };

    constexpr float ConversationSeconds = 40.f;
    void Prepare();
    int32 Resolve(const FString& Question);
    FString Advice(int32 Topic, int32 Role, int32 Seed);
}
