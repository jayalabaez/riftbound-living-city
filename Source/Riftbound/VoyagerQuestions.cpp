#include "VoyagerQuestions.h"
#include "VoyagerVoice.h"
#include "VoyagerCharacter.h"
#include "VoyagerCitizen.h"
#include "VoyagerLocalAI.h"
#include "RiftboundACE.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace VoyagerQuestions
{
    namespace
    {
        struct FEntry
        {
            ETopic Topic;
            const TCHAR* Terms;
            const TCHAR* Answer;
        };

        // A topic is a question, never a command. Answers for personal questions
        // use the speaking citizen's authoritative view in TalkTo.
        constexpr FEntry Entries[] = {
            {Identity, TEXT("name called introduce yourself hello hey hi meet who identity profession occupation"), nullptr},
            {Work, TEXT("work shift schedule employer hours employed job workplace start finish duty living"), nullptr},
            {Home, TEXT("live home address house apartment residence neighborhood stay sleep family"), nullptr},
            {Needs, TEXT("feel feeling doing okay alright tired thirsty hungry need worried health sick mood trouble"), nullptr},
            {Destination, TEXT("going headed heading destination next stop path walking running way travel busy tonight"), nullptr},
            {Finance, TEXT("balance account savings wealthy rich poor wallet debts money credits afford"), nullptr},
            {Market, TEXT("food buy market shop groceries shopping price prices water eat drink cafe hungry supplies sell trade"),
                TEXT("Look for a cafe or market. Once you're inside, open Market on your phone [P]. I always check the price before buying. It moves with stock.")},
            {Hiring, TEXT("apply hiring get earn credits job employment hired wage pay income make money salary"),
                TEXT("Find a workplace you like and step inside. On your phone [P], go to Work & Home. Apply there first, then start your shift. Only time on the job earns pay.")},
            {Apartment, TEXT("rent housing apartment lease move flat room house home residence building place stay"),
                TEXT("Open Work & Home on your phone [P] to rent a place. Once you've got an address, [N] cycles the entrance guide. Check the floor before you take the lift.")},
            {Law, TEXT("law police patrol crime justice wanted arrest fine ticket citation pay security guard"),
                TEXT("Check Justice on your phone [P]. If there's a fine, pay it inside Civic Security. Losing a patrol won't clear the bill.")},
            {Recall, TEXT("lost missing ship call recall summon spaceship starship parked retrieve stranded"),
                TEXT("Stand somewhere clear and press [L] on foot. Give your ship room to land.")},
            {Hangar, TEXT("hangar fleet change swap fly fighter peregrine underground base asterion"),
                TEXT("On Asterion Prime, [K] takes you to the underground hangar with your ship. That's where you can change ships.")},
            {Medicine, TEXT("medicine medkit healing heal hurt injury treatment clinic health aid wounded"),
                TEXT("For field injuries, check your backpack [I] for a medkit. For daily care, the city phone tracks your medicine separately under Overview.")},
            {Mining, TEXT("mining extraction excavate rocks stone crystals mine minerals ore dig terrain"),
                TEXT("Use the extraction tool on exposed ground. If you're still holding supplies, cycle through them with [Q] until you get back to the tool. Stay clear of buildings.")},
            {Navigation, TEXT("map directions lost navigate navigation around guide streets route landmarks location planet space"),
                TEXT("Use [M] for the map. In town I use [N] to cycle between home, work, the market and Civic Security. Follow the marker to the door.")},
            {Ammunition, TEXT("weapons gun ammo ammunition reload energy cells shooting rifle shotgun pistol"),
                TEXT("Those weapons share energy cells. Check your backpack [I] for supplies before you reload [R]. A shotgun blast costs three cells.")},
            {Discovery, TEXT("explore exploring discovery scan scanning caves hollow vesper grotto asteroid survey reward"),
                TEXT("If you're heading for Vesper Hollow, look for the side bridges from the central crossing. Take a scanner [F] into Tideglass Grotto or Amethyst Vault.")},
            {Household, TEXT("electricity utilities power disconnect bills hygiene furniture wash bathroom shower kitchen"),
                TEXT("At home, check the Work & Home page for utility bills. Keep some food and water in your city inventory if you're planning to use the kitchen.")},
            {LocalTip, TEXT("tips advice help recommend story news important learn interesting town local district city living here"), nullptr}
        };

        const FRiftboundTopicIndex& Topics()
        {
            static const FRiftboundTopicIndex Index([]
            {
                TArray<FString> Terms;
                Terms.SetNum(Count);
                for (const auto& Row : Entries) Terms[Row.Topic] = Row.Terms;
                return Terms;
            }());
            return Index;
        }
    }

    void Prepare() { (void)Topics(); }

    int32 Resolve(const FString& Question)
    {
        if (Question.IsEmpty() || Question.Len() > 160) return Unknown;
        // BM25 drops common pronouns and verbs. Keep their meaning for
        // questions with no nouns, and distinguish the visitor from the speaker.
        FString Phrase = TEXT(" ");
        for (const TCHAR Ch : Question)
        {
            if (FChar::IsAlpha(Ch)) Phrase.AppendChar(FChar::ToLower(Ch));
            else if (Phrase[Phrase.Len()-1] != TEXT(' ')) Phrase.AppendChar(TEXT(' '));
        }
        Phrase += TEXT(" ");
        if (Phrase.Contains(TEXT(" who are you ")) || Phrase.Contains(TEXT(" are you a ")) || Phrase.Contains(TEXT(" are you an "))) return Identity;
        if (Phrase.Contains(TEXT(" what do you do ")) && !Phrase.Contains(TEXT(" for fun "))) return Work;
        if (Phrase.TrimStartAndEnd() == TEXT("how are you")) return Needs;
        if (Phrase.Contains(TEXT(" i ")) || Phrase.Contains(TEXT(" my ")))
        {
            if (Phrase.Contains(TEXT(" hungry ")) || Phrase.Contains(TEXT(" thirsty "))) return Market;
            if (Phrase.Contains(TEXT(" house ")) || Phrase.Contains(TEXT(" apartment ")) || Phrase.Contains(TEXT(" place to live "))) return Apartment;
            if (Phrase.Contains(TEXT(" job ")) || Phrase.Contains(TEXT(" earn "))) return Hiring;
        }
        if (Phrase.Contains(TEXT(" thanks ")) || Phrase.Contains(TEXT(" thank you "))) return Thanks;
        if (Phrase.Contains(TEXT(" hobby ")) || Phrase.Contains(TEXT(" hobbies ")) || Phrase.Contains(TEXT(" for fun ")) ||
            Phrase.Contains(TEXT(" free time ")) || Phrase.Contains(TEXT(" day off "))) return Leisure;
        if (Phrase.Contains(TEXT(" favorite ")) || Phrase.Contains(TEXT(" favourite "))) return Favorite;
        const int32 Match = Topics().FindTopic(Question);
        return Match == INDEX_NONE ? Unknown : Match;
    }

    FString Advice(int32 Topic, int32 Role, int32 Seed)
    {
        // Personal tastes remain stable for the same resident on every visit.
        const uint32 Choice = (uint32(Seed) >> 7) % 4;
        if (Topic == Thanks)
        {
            static constexpr const TCHAR* Lines[] = {
                TEXT("Any time. Safe flight!"), TEXT("Sure thing. Take care of yourself out there."),
                TEXT("Glad I could help."), TEXT("You're welcome. See you around.")};
            return Lines[Choice];
        }
        if (Topic == Leisure)
        {
            static constexpr const TCHAR* Lines[] = {
                TEXT("I sketch the ships coming in. I can never quite get the wings right."),
                TEXT("I like cooking for friends. It's my excuse to make too much food."),
                TEXT("I take the long way home and watch the city lights come on."),
                TEXT("I fix old radios. Sometimes I just like the sound of the static.")};
            return Lines[Choice];
        }
        if (Topic == Favorite)
        {
            static constexpr const TCHAR* Lines[] = {
                TEXT("I love the moment a ship lifts off. That little pause before the engines catch."),
                TEXT("A warm meal with friends. Hard to beat that after a long day."),
                TEXT("Dusk. I love seeing the lights come on, one window at a time."),
                TEXT("A clear night and a quiet place to sit. That's about perfect for me.")};
            return Lines[Choice];
        }
        if (Topic == LocalTip)
        {
            static constexpr ETopic Specialties[][2] = {
                {Apartment, Household}, {Recall, Mining}, {Market, Hiring},
                {Medicine, Market}, {Law, Ammunition}, {Navigation, Hangar}
            };
            Topic = Specialties[FMath::Clamp(Role, 0, 5)][uint32(Seed) % 2];
        }
        for (const auto& Row : Entries)
            if (Topic == Row.Topic && Row.Answer) return Row.Answer;
        return TEXT("I'm not sure about that. Try asking about my shift or where to find supplies.");
    }
}

void AVoyagerController::BeginQuestion()
{
    auto* World = GetWorld();
    auto* Viewport = World ? World->GetGameViewport() : nullptr;
    if (!Viewport || !IsLocalController() || bMenuVisible || bNavigationOpen || IsAskingQuestion() ||
        !Cast<AVoyagerCharacter>(GetPawn()) || !ConversationTarget.IsValid() || ConversationTime <= 0.f) return;

    if(DialogueVoice)DialogueVoice->Interrupt();
    UVoyagerLocalAI::CancelConversation(this);
    FlushPressedKeys();
    bMenuVisible = true;
    const TWeakObjectPtr<AVoyagerController> SpeakerController(this);
    TSharedPtr<SEditableTextBox> Input;
    QuestionOverlay = SNew(SOverlay)
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(20,0,20,64)
        [
            SNew(SBox).WidthOverride(620)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SAssignNew(Input, SEditableTextBox)
                    .HintText(FText::FromString(TEXT("Ask about work, home, the market or your ship...")))
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 16))
                    .Padding(FMargin(12, 8))
                    .ClearKeyboardFocusOnCommit(false)
                    .OnVerifyTextChanged_Lambda([](const FText& Text, FText& Error)
                    {
                        if (Text.ToString().Len() <= 160) return true;
                        Error = FText::FromString(TEXT("Please use 160 characters or fewer."));
                        return false;
                    })
                    .OnKeyDownHandler_Lambda([SpeakerController](const FGeometry&, const FKeyEvent& Event)
                    {
                        if (Event.GetKey() != EKeys::Escape) return FReply::Unhandled();
                        if (SpeakerController.IsValid()) SpeakerController->EndQuestion();
                        return FReply::Handled();
                    })
                    .OnTextCommitted_Lambda([SpeakerController](const FText& Text, ETextCommit::Type Method)
                    {
                        if (!SpeakerController.IsValid()) return;
                        if (Method == ETextCommit::OnEnter) SpeakerController->SubmitQuestion(Text.ToString());
                        else SpeakerController->EndQuestion();
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0,4)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("ENTER  Ask     ESC  Cancel     /     English questions up to 160 characters")))
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                    .ColorAndOpacity(FLinearColor(.78f,.95f,.92f))
                    .ShadowOffset(FVector2D(1,1)).ShadowColorAndOpacity(FLinearColor::Black)
                ]
            ]
        ];
    Viewport->AddViewportWidgetContent(QuestionOverlay.ToSharedRef(), 105);
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(Input).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);
}

void AVoyagerController::EndQuestion()
{
    if (!IsAskingQuestion()) return;
    // Releasing focus can synchronously trigger another text commit.
    const TSharedPtr<SWidget> Removed = MoveTemp(QuestionOverlay);
    bMenuVisible = false;
    if (GetWorld())
    {
        if (auto* Viewport = GetWorld()->GetGameViewport())
            Viewport->RemoveViewportWidgetContent(Removed.ToSharedRef());
        if (IsLocalController()) SetInputMode(FInputModeGameOnly());
    }
}

void AVoyagerController::SubmitQuestion(const FString& Question)
{
    if (!IsAskingQuestion() || Question.Len() > 160) return;
    const FString Clean = Question.TrimStartAndEnd();
    EndQuestion();
    if (Clean.IsEmpty() || ConversationTime <= 0.f || !ConversationTarget.IsValid()) return;
    // Free text is never replicated, logged, or interpolated into a model prompt.
    if (auto* Explorer = Cast<AVoyagerCharacter>(GetPawn()))
        Explorer->ServerTalk(VoyagerQuestions::Resolve(Clean));
}
