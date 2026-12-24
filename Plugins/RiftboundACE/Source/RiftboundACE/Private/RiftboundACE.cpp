#include "RiftboundACE.h"
#include "Modules/ModuleManager.h"

THIRD_PARTY_INCLUDES_START
#include <algorithm>
#include <tuple>
#include "bm25.cpp"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_MODULE(FDefaultModuleImpl, RiftboundACE)

namespace
{
    // The upstream tokenizer calls C tolower on individual chars. Restrict
    // search terms to ASCII, splitting around punctuation and non-ASCII.
    std::string SearchTerms(const FString& Text)
    {
        std::string Result;
        for (TCHAR C : Text)
        {
            if ((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9'))
                Result.push_back(static_cast<char>(C));
            else if (!Result.empty() && Result.back() != ' ')
                Result.push_back(' ');
        }
        return Result;
    }
}

struct FRiftboundTopicIndex::FIndex
{
    explicit FIndex(const std::vector<gcutils::BM25Document>& Docs) : Search(Docs) {}
    gcutils::BM25 Search;
};

FRiftboundTopicIndex::~FRiftboundTopicIndex() = default;

FRiftboundTopicIndex::FRiftboundTopicIndex(const TArray<FString>& Documents)
{
    try
    {
        std::vector<gcutils::BM25Document> Docs;
        for (int32 Id = 0; Id < Documents.Num(); ++Id)
        {
            const auto Terms = SearchTerms(Documents[Id]);
            if (!Terms.empty()) Docs.emplace_back(Terms, "", "", "", Id);
        }
        if (!Docs.empty()) Index = MakeUnique<FIndex>(Docs);
    }
    catch (const std::exception&)
    {
        UE_LOG(LogTemp, Warning, TEXT("ACE Game Agent could not index citizen topics."));
    }
}

int32 FRiftboundTopicIndex::FindTopic(const FString& Question) const
{
    if (!Index || Question.IsEmpty() || Question.Len() > 160) return INDEX_NONE;
    try
    {
        std::vector<gcutils::searchResult_t> Results;
        if (Index->Search.retrieve(SearchTerms(Question), 1, Results) &&
            !Results.empty() && Results.front().getDistance() > 0.f)
            return Results.front().getDocStoreIndex();
    }
    catch (const std::exception&)
    {
        UE_LOG(LogTemp, Warning, TEXT("ACE Game Agent could not match a citizen topic."));
    }
    return INDEX_NONE;
}
