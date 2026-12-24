#pragma once
#include "CoreMinimal.h"

// In-memory CPU index. Each document's array position is its topic ID.
// Only the selected topic leaves the local player's conversation UI.
class RIFTBOUNDACE_API FRiftboundTopicIndex
{
public:
    explicit FRiftboundTopicIndex(const TArray<FString>& Documents);
    ~FRiftboundTopicIndex();
    FRiftboundTopicIndex(const FRiftboundTopicIndex&) = delete;
    FRiftboundTopicIndex& operator=(const FRiftboundTopicIndex&) = delete;
    int32 FindTopic(const FString& Question) const;
private:
    struct FIndex;
    TUniquePtr<FIndex> Index;
};
