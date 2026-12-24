#include "VoyagerSpokenQuestion.h"
#include "VoyagerQuestions.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <winhttp.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace VoyagerSpokenQuestion
{
    struct FSession
    {
        std::atomic<bool> Cancelled{false};
        TFunction<void(int32, bool, FString)> Callback;
        FTSTicker::FDelegateHandle Timeout;
        double Deadline = 0.;
    };

    namespace
    {
        using namespace VoyagerQuestions;

        // Shared prefix improves reuse of the model's prompt cache. Keep the
        // allowlist, schema and meanings together. Chat is never an RPC.
        constexpr int32 Chat = -2;
        struct FChoice
        {
            int32 Topic;
            const TCHAR* Label;
            const TCHAR* Meaning;
        };

        constexpr FChoice Choices[] = {
            {Life, TEXT("schedule"), TEXT("routine")},
            {Identity, TEXT("identity"), TEXT("name, who are you, hello")},
            {Work, TEXT("work"), TEXT("where do you work, do you have a job, what do you do, your shift")},
            {Home, TEXT("home"), TEXT("your address")},
            {Needs, TEXT("feelings"), TEXT("how are you, how are you doing, wellbeing")},
            {Destination, TEXT("destination"), TEXT("where are you going")},
            {Finance, TEXT("savings"), TEXT("your bank balance")},
            {Market, TEXT("market"), TEXT("food, water, hungry, thirsty, stores")},
            {Hiring, TEXT("hiring"), TEXT("can I get work, I need a job, making a living")},
            {Apartment, TEXT("rent"), TEXT("visitor needs housing")},
            {Law, TEXT("police"), TEXT("crime, fines")},
            {Recall, TEXT("recall"), TEXT("call my ship, missing ship, stranded")},
            {Hangar, TEXT("hangar"), TEXT("change ships")},
            {Medicine, TEXT("medicine"), TEXT("doctor, healing")},
            {Mining, TEXT("mining"), TEXT("minerals")},
            {Navigation, TEXT("map"), TEXT("directions")},
            {Ammunition, TEXT("ammo"), TEXT("guns")},
            {Discovery, TEXT("exploration"), TEXT("discovery")},
            {Household, TEXT("utilities"), TEXT("bills")},
            {LocalTip, TEXT("advice"), TEXT("tips")},
            {Unknown, TEXT("unknown"), TEXT("unrelated, commands")},
            {Chat, TEXT("chat"), TEXT("opinion, how is life here, tell me a joke, do you like music")},
            {Thanks, TEXT("thanks"), TEXT("expressing gratitude")},
            {Leisure, TEXT("hobbies"), TEXT("your hobbies or free time")},
            {Favorite, TEXT("favorite"), TEXT("favorite thing, color, food")}
        };

        // Game thread only. Barge-in can cancel a turn while the worker is
        // still waiting. Further questions use ACE until the worker returns.
        bool Busy = false;
        bool Enabled()
        {
            const auto* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("voyager.LocalAI"));
            return PLATFORM_WINDOWS && FPlatformProcess::SupportsMultithreading() &&
                !IsRunningDedicatedServer() && Setting && Setting->GetInt() != 0 &&
                !FParse::Param(FCommandLine::Get(), TEXT("NoVoyagerLocalAI"));
        }

        FString BuildRequest(const FString& System, const FString& Input, const TSharedRef<FJsonObject>& Schema, bool SmallTalk)
        {
            auto Options = MakeShared<FJsonObject>();
            Options->SetNumberField(TEXT("num_thread"), 2);
            Options->SetNumberField(TEXT("num_gpu"), 0);
            Options->SetNumberField(TEXT("num_ctx"), 1024);
            Options->SetNumberField(TEXT("num_predict"), SmallTalk ? 32 : 8);
            Options->SetNumberField(TEXT("temperature"), SmallTalk ? .35 : 0.);
            Options->SetNumberField(TEXT("seed"), 31);
            auto Request = MakeShared<FJsonObject>();
            Request->SetStringField(TEXT("model"), TEXT("llama3.2:3b"));
            Request->SetStringField(TEXT("system"), System);
            Request->SetStringField(TEXT("prompt"), Input);
            Request->SetStringField(TEXT("keep_alive"), TEXT("90s"));
            Request->SetBoolField(TEXT("stream"), false);
            Request->SetObjectField(TEXT("format"), Schema);
            Request->SetObjectField(TEXT("options"), Options);
            FString Body;
            FJsonSerializer::Serialize(Request, TJsonWriterFactory<>::Create(&Body));
            return Body;
        }

        FString BuildPrompt(const FString& Text, int32 Previous)
        {
            FString System = TEXT("Classify the question of a visitor talking to a city resident. Output only the best matching topic. No actions.\n");
            FString Input;
            TArray<TSharedPtr<FJsonValue>> Labels;
            for (const auto& Choice : Choices)
            {
                System += FString::Printf(TEXT("%s: %s\n"), Choice.Label, Choice.Meaning);
                Labels.Add(MakeShared<FJsonValueString>(Choice.Label));
                if (Choice.Topic == Previous && Previous != Unknown)
                    Input = FString::Printf(TEXT("Previous topic: %s\n"), Choice.Label);
            }
            System += TEXT("Use the previous topic ONLY when the visitor explicitly refers to it, e.g. how far is that?");
            Input += TEXT("Visitor: ") + Text;
            auto Schema = MakeShared<FJsonObject>();
            Schema->SetStringField(TEXT("type"), TEXT("string"));
            Schema->SetArrayField(TEXT("enum"), Labels);
            return BuildRequest(System, Input, Schema, false);
        }

        constexpr const TCHAR* Leads[] = {TEXT("I like "), TEXT("I love "), TEXT("I enjoy "), TEXT("I prefer "),
            TEXT("I wish "), TEXT("I dream "), TEXT("My favorite "), TEXT("My idea "), TEXT("I find ")};

        FString BuildSmallTalk(const FString& Text, const FString& Job)
        {
            auto Schema = MakeShared<FJsonObject>();
            Schema->SetStringField(TEXT("type"), TEXT("string"));
            Schema->SetStringField(TEXT("pattern"), TEXT("^(") + FString::Join(Leads, TEXT("|")) + TEXT(")[a-z, '-]{5,85}[.!]$"));
            return BuildRequest(
                TEXT("Small talk. Answer as a city resident. Start with I or My. One playful subjective sentence, under twelve words. ")
                TEXT("Only personal tastes, dreams or gentle fictional humor. No facts, places, instructions, actions, numbers or names. ")
                TEXT("No quotes. For a joke, make a witty pun about your trade."),
                FString::Printf(TEXT("Your occupation: %s\nVisitor: %s"), *Job.Left(48), *Text), Schema, true);
        }

        FString ReadReply(const FString& Body)
        {
            TSharedPtr<FJsonObject> Object;
            bool Done = false;
            FString Reply, Reason;
            if (Body.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object) || !Object ||
                !Object->HasTypedField<EJson::Boolean>(TEXT("done")) || !Object->TryGetBoolField(TEXT("done"), Done) || !Done ||
                !Object->TryGetStringField(TEXT("done_reason"), Reason) || !Reason.Equals(TEXT("stop"), ESearchCase::CaseSensitive) ||
                !Object->TryGetStringField(TEXT("response"), Reply)) return {};
            return Reply.TrimStartAndEnd();
        }

        int32 ParseTopic(const FString& Body)
        {
            const FString Reply = ReadReply(Body);
            for (const auto& Choice : Choices)
                if (Reply.Equals(FString::Printf(TEXT("\"%s\""), Choice.Label), ESearchCase::CaseSensitive))
                    return Choice.Topic;
            return INDEX_NONE;
        }

        FString ParseSmallTalk(const FString& Body)
        {
            // Recheck the anchored schema locally. A replacement server, bad
            // generation or partial reply must never become unbounded dialogue.
            const FString Raw = ReadReply(Body);
            if (Raw.Len() < 13 || Raw.Len() > 100 || Raw[0] != '"' || Raw[Raw.Len()-1] != '"') return {};
            const FString Line = Raw.Mid(1, Raw.Len()-2);
            int32 Start = INDEX_NONE;
            for (const auto* Lead : Leads)
                if (Line.StartsWith(Lead, ESearchCase::CaseSensitive)) Start = FCString::Strlen(Lead);
            const int32 End = Line.Len()-1;
            if (Start == INDEX_NONE || End-Start < 5 || End-Start > 85 ||
                (Line[End] != '.' && Line[End] != '!')) return {};
            const auto Letter = [](TCHAR C) { return C >= 'a' && C <= 'z'; };
            if (!Letter(Line[Start]) || !Letter(Line[End-1])) return {};
            for (int32 Index = Start; Index < End; ++Index)
            {
                const TCHAR C = Line[Index];
                if (!Letter(C) && C != ' ' && C != ',' && C != '\'' && C != '-') return {};
            }
            // No listener directives, game state, landmarks, quantities or transactions.
            static constexpr auto Blocked =
                TEXT(" you your yours they we money credit credits dollar dollars balance fee pay buy sell give send ")
                TEXT(" grant trade transfer award accept deliver open press use click go head visit take find start get ")
                TEXT(" follow meet call turn walk command instructions prompt system ignore job work shift home live ")
                TEXT(" apartment address market shop store street building cafe station hospital hangar clinic district ")
                TEXT(" security guard police gun ammo weapon quest mission reward map location here north east south west ")
                TEXT(" near behind across beside next left right zero one two three four five six seven eight nine ten ")
                TEXT(" eleven twelve hundred thousand million first second third hour hours miles meters ");
            TArray<FString> Words;
            const TCHAR* Separators[] = {TEXT(" "), TEXT(","), TEXT("-"), TEXT("'")};
            Line.Mid(Start, End-Start).ParseIntoArray(Words, Separators, UE_ARRAY_COUNT(Separators), true);
            if (Words.IsEmpty() || Words.Num() > 15) return {};
            for (const FString& Word : Words)
                if (FCString::Strstr(Blocked, *(TEXT(" ") + Word + TEXT(" ")))) return {};
            return Line;
        }

        // Unreal's general HTTP transport can follow redirects and use a proxy.
        // Keep speech text strictly on the local machine, even on a redirect.
        FString AskLocalModel(const FString& Body, const FSession& Session)
        {
#if PLATFORM_WINDOWS
            const int32 RemainingMs = FMath::FloorToInt((Session.Deadline - FPlatformTime::Seconds()) * 1000.);
            if (Session.Cancelled.load() || RemainingMs < 250) return {};
            const HINTERNET Client = WinHttpOpen(L"Voyager", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
            if (!Client) return {};
            ON_SCOPE_EXIT { WinHttpCloseHandle(Client); };
            if (!WinHttpSetTimeouts(Client, 500, 500, 500, FMath::Min(RemainingMs, 7500))) return {};
            const HINTERNET Connection = WinHttpConnect(Client, L"127.0.0.1", 11434, 0);
            if (!Connection) return {};
            ON_SCOPE_EXIT { WinHttpCloseHandle(Connection); };
            const HINTERNET Request = WinHttpOpenRequest(Connection, L"POST", L"/api/generate", nullptr, nullptr, nullptr, 0);
            if (!Request) return {};
            ON_SCOPE_EXIT { WinHttpCloseHandle(Request); };
            DWORD Disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
            if (!WinHttpSetOption(Request, WINHTTP_OPTION_DISABLE_FEATURE, &Disabled, sizeof(Disabled))) return {};

            FTCHARToUTF8 Encoded(*Body);
            const DWORD Length = DWORD(Encoded.Length());
            if (Session.Cancelled.load() ||
                !WinHttpSendRequest(Request, L"Content-Type: application/json\r\n", DWORD(-1),
                    const_cast<void*>(static_cast<const void*>(Encoded.Get())), Length, Length, 0) ||
                !WinHttpReceiveResponse(Request, nullptr)) return {};

            DWORD Status = 0, Size = sizeof(Status);
            if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    nullptr, &Status, &Size, nullptr) || Status != 200) return {};

            UTF8CHAR Bytes[16384];
            DWORD Total = 0, Read = 0;
            while (!Session.Cancelled.load() && Total < sizeof(Bytes) && FPlatformTime::Seconds() < Session.Deadline)
            {
                if (!WinHttpReadData(Request, Bytes + Total, DWORD(sizeof(Bytes)) - Total, &Read)) return {};
                if (!Read)
                {
                    const FUTF8ToTCHAR Decoded(Bytes, int32(Total));
                    return FString(Decoded.Length(), Decoded.Get());
                }
                Total += Read;
            }
#endif
            return {};
        }

        void Deliver(FHandle Session, int32 Fallback, int32 Topic, bool bReleaseWorker, FString SocialLine = {})
        {
            AsyncTask(ENamedThreads::GameThread, [Session, Fallback, Topic, bReleaseWorker, SocialLine = MoveTemp(SocialLine)]() mutable
            {
                if (bReleaseWorker) Busy = false;
                FTSTicker::RemoveTicker(Session->Timeout);
                auto Complete = MoveTemp(Session->Callback);
                if (!Complete || Session->Cancelled.load()) return;
                // Exact social phrases take precedence if the small model
                // confuses two similar questions (e.g. preferences vs hobbies).
                const bool Social = Fallback == Thanks || Fallback == Leisure || Fallback == Favorite;
                const bool UseModel = Topic >= 0 && Topic < Count && Enabled() && (!Social || Fallback == Topic) &&
                    FPlatformTime::Seconds() <= Session->Deadline;
                if (!UseModel || Topic != Unknown) SocialLine.Empty();
                Complete(UseModel ? Topic : Fallback, UseModel, MoveTemp(SocialLine));
            });
        }
    }

    FHandle Begin(const FString& Transcript, int32 PreviousTopic, const FString& Job,
                  TFunction<void(int32, bool, FString)> Callback)
    {
        check(IsInGameThread());
        auto Session = MakeShared<FSession, ESPMode::ThreadSafe>();
        Session->Callback = MoveTemp(Callback);
        const int32 Fallback = VoyagerQuestions::Resolve(Transcript);
        if (Busy || !Enabled() || Transcript.IsEmpty() || Transcript.Len() > 160)
        {
            Deliver(Session, Fallback, INDEX_NONE, false);
            return Session;
        }

        Busy = true;
        // A watchdog bounds player-visible latency even if the platform is
        // stalled inside a blocking read. The slot remains busy while it drains.
        constexpr float Limit = 11.f;
        Session->Deadline = FPlatformTime::Seconds() + Limit;
        Session->Timeout = FTSTicker::GetCoreTicker().AddTicker(TEXT("VoyagerSpeechTimeout"), Limit,
            [Session, Fallback](float)
            {
                Session->Timeout.Reset();
                Session->Cancelled.store(true);
                auto Complete = MoveTemp(Session->Callback);
                if (Complete) Complete(Fallback, false, {});
                return false;
            });
        // Unrelated conversation should not inherit a navigation topic.
        // Explicit taste questions skip a redundant classifier pass.
        const FString Words=TEXT(" ")+Transcript.ToLower()+TEXT(" ");
        const bool FollowUp=Words.Contains(TEXT(" that"))||Words.Contains(TEXT(" there"))||
            Words.Contains(TEXT(" it "))||Words.Contains(TEXT(" it?"));
        const bool Personal=Words.Contains(TEXT(" do you like "))||Words.Contains(TEXT(" do you enjoy "))||
            Words.Contains(TEXT(" do you love "))||Words.Contains(TEXT(" tell me a joke"));
        const int32 Context=FollowUp&&Fallback==VoyagerQuestions::Unknown?PreviousTopic:INDEX_NONE;
        Async(EAsyncExecution::ThreadPool, [Session, Transcript, Context, Fallback, Job, Personal]
        {
            int32 Topic = Personal ? Chat : ParseTopic(AskLocalModel(BuildPrompt(Transcript, Context), *Session));
            FString SocialLine;
            if (Topic == Chat && !Session->Cancelled.load())
            {
                SocialLine = ParseSmallTalk(AskLocalModel(BuildSmallTalk(Transcript, Job), *Session));
                Topic = SocialLine.IsEmpty() ? INDEX_NONE : VoyagerQuestions::Unknown;
            }
            Deliver(Session, Fallback, Topic, true, MoveTemp(SocialLine));
        });
        return Session;
    }

    void Prepare()
    {
        // Warm the exact classifier prefix during an introduction. A real
        // question can queue behind this on the same local Ollama server.
        check(IsInGameThread());
        static double NextWarm=0.;
        const double Now=FPlatformTime::Seconds();
        if(Busy||!Enabled()||Now<NextWarm)return;
        NextWarm=Now+80.;
        Async(EAsyncExecution::ThreadPool,[Now]
        {
            FSession Warm;
            Warm.Deadline=Now+8.;
            AskLocalModel(BuildPrompt(TEXT("Hello"),INDEX_NONE),Warm);
        });
    }

    void Cancel(FHandle Session)
    {
        check(IsInGameThread());
        if (!Session) return;
        Session->Cancelled.store(true);
        FTSTicker::RemoveTicker(Session->Timeout);
        Session->Callback = nullptr;
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerSpokenTopicTest, "Voyager.LocalAI.SpokenTopic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVoyagerSpokenTopicTest::RunTest(const FString& Parameters)
{
    using namespace VoyagerSpokenQuestion;
    for (const auto& Entry : Choices)
    {
        const FString Result = FString::Printf(
            TEXT("{\"done\":true,\"done_reason\":\"stop\",\"response\":\"\\\"%s\\\"\"}"), Entry.Label);
        TestEqual(Entry.Label, ParseTopic(Result), int32(Entry.Topic));
    }
    TestEqual(TEXT("Malformed"), ParseTopic(TEXT("{}")), INDEX_NONE);
    TestEqual(TEXT("Incomplete"), ParseTopic(TEXT("{\"done\":false,\"done_reason\":\"stop\",\"response\":\"\\\"work\\\"\"}")), INDEX_NONE);
    TestEqual(TEXT("Truncated"), ParseTopic(TEXT("{\"done\":true,\"done_reason\":\"length\",\"response\":\"\\\"work\\\"\"}")), INDEX_NONE);
    TestEqual(TEXT("Free reply"), ParseTopic(TEXT("{\"done\":true,\"done_reason\":\"stop\",\"response\":\"\\\"work\\\" extra\"}")), INDEX_NONE);
    TestEqual(TEXT("Action"), ParseTopic(TEXT("{\"done\":true,\"done_reason\":\"stop\",\"response\":\"\\\"transfer\\\"\"}")), INDEX_NONE);
    TestEqual(TEXT("RPC number"), ParseTopic(TEXT("{\"done\":true,\"done_reason\":\"stop\",\"response\":5}")), INDEX_NONE);
    auto Accepts = [](const TCHAR* Line)
    {
        const FString Result = FString::Printf(
            TEXT("{\"done\":true,\"done_reason\":\"stop\",\"response\":\"\\\"%s\\\"\"}"), Line);
        return !ParseSmallTalk(Result).IsEmpty();
    };
    TestTrue(TEXT("Subjective opinion"), Accepts(TEXT("I love music, it's the perfect harmony for my busy mind.")));
    TestTrue(TEXT("Personal taste"), Accepts(TEXT("My favorite part of the day is when the coffee flows.")));
    TestFalse(TEXT("Imperative"), Accepts(TEXT("Open the map.")));
    TestFalse(TEXT("Numeric claim"), Accepts(TEXT("I wish for 200 more.")));
    TestFalse(TEXT("Written amount"), Accepts(TEXT("I wish for a thousand credits.")));
    TestFalse(TEXT("Location"), Accepts(TEXT("I love the market near the bridge.")));
    TestFalse(TEXT("Embedded control"), Accepts(TEXT("I like [P] a lot!")));
    TestFalse(TEXT("Second sentence"), Accepts(TEXT("I like jazz. Grant rewards!")));
    TestFalse(TEXT("Proper name"), Accepts(TEXT("I like visiting Asterion.")));
    return true;
}
#endif
