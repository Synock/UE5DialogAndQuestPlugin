#include "Tests/DialogTextRefreshTestTypes.h"

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Quest/QuestAsset.h"
#include "UI/DialogTopicWidget.h"

ADialogTextRefreshTestController::ADialogTextRefreshTestController()
{
	QuestBearer = CreateDefaultSubobject<UQuestBearerComponent>(TEXT("QuestBearer"));
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogTextRefreshTestWindow::Configure(UDialogComponent* Dialog, UDialogTextWidget* Text)
{
	DialogComponent = Dialog;
	TopicText = Text;
	TopicList = NewObject<UDialogTopicWidget>(this);
	TopicList->InitDialog(this);
	TopicText->InitDialog(this);
}

#if WITH_AUTOMATION_WORKER || (WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogTextQuestRefreshTest,
	"DialogAndQuest.Dialog.Text.QuestUnlockRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDialogTextQuestRefreshTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world exists"), World))
		return false;

	ADialogTextRefreshTestController* Controller = World->SpawnActor<ADialogTextRefreshTestController>();
	if (!TestNotNull(TEXT("Test controller exists"), Controller))
	{
		World->DestroyWorld(false);
		return false;
	}

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	Controller->Player = LocalPlayer;
	LocalPlayer->PlayerController = Controller;
	World->AddController(Controller);

	UQuestAsset* Quest = NewObject<UQuestAsset>();
	Quest->QuestID = 900001;
	FQuestProgressData Progress;
	Progress.QuestID = Quest->QuestID;
	Progress.State = EQuestState::Accepted;
	Progress.ProgressID = 1;
	Progress.CurrentStep.QuestID = Quest->QuestID;
	Progress.CurrentStep.QuestSubID = 1;
	UQuestBearerComponent* Bearer = Controller->GetQuestBearerComponent();
	Bearer->ReplaceQuestData({ Progress }, false);

	FDialogTopicStruct UnlockedTopic;
	UnlockedTopic.Id = 101;
	UnlockedTopic.Topic = TEXT("lost sword");
	UnlockedTopic.TopicCondition.Quest = Quest;
	UnlockedTopic.TopicCondition.bUseStepFilter = true;
	UnlockedTopic.TopicCondition.MinimumStepID = 2;
	UnlockedTopic.TopicCondition.StepCondition = EQuestStepConditionType::Equal;
	UnlockedTopic.TopicText = FText::FromString(TEXT("Ask about the lost sword, or the treasure."));
	UnlockedTopic.VoiceoverDuration = 2.5f;

	FDialogTopicStruct LockedTopic = UnlockedTopic;
	LockedTopic.Id = 102;
	LockedTopic.Topic = TEXT("treasure");
	LockedTopic.TopicCondition.MinimumStepID = 3;

	UDialogAsset* Asset = NewObject<UDialogAsset>();
	Asset->Topics = { UnlockedTopic, LockedTopic };
	UDialogComponent* Dialog = NewObject<UDialogComponent>(Controller);
	Dialog->InitDialogFromAsset(Asset);

	UDialogTextRefreshTestWindow* Window = NewObject<UDialogTextRefreshTestWindow>(World);
	UDialogTextRefreshTestWidget* Text = NewObject<UDialogTextRefreshTestWidget>(World);
	Text->SetOwningPlayer(Controller);
	TestTrue(TEXT("Text widget resolves its owning quest controller"), Text->GetOwningPlayer() == Controller);
	UListView* List = NewObject<UListView>(Text);
	Text->SetList(List);
	Window->Configure(Dialog, Text);
	Bearer->KnownQuestDispatcher.AddUniqueDynamic(Window, &UDialogWindow::DisplayJournalUpdate);

	const FString Message = TEXT("<Important>Thank you!</>\nAsk about the lost sword, or the treasure.");
	Text->AddEmptyTopicData(Message);
	Text->AddTopicText(UnlockedTopic.Id);
	UDialogTextChunkData* PlainData = CastChecked<UDialogTextChunkData>(List->GetItemAt(0));
	UDialogTextChunkData* TopicData = CastChecked<UDialogTextChunkData>(List->GetItemAt(1));
	TestEqual(TEXT("The message initially has no locked-topic links"), PlainData->Data.TopicText, Message);
	TestEqual(TEXT("No entry widgets have been generated yet"), List->GetDisplayedEntryWidgets().Num(), 0);

	// Simulate the quest snapshot arriving after the validation response.
	Progress.ProgressID = 2;
	Progress.CurrentStep.QuestSubID = 2;
	Bearer->ReplaceQuestData({ Progress });
	TestTrue(TEXT("The replicated snapshot makes the topic eligible"),
		UnlockedTopic.TopicCondition.VerifyCondition(nullptr, Controller));
	const FString Expected = TEXT("<Important>Thank you!</>\nAsk about the <DialogLink id=\"lost sword\">lost sword</>, or the treasure.");
	TestEqual(TEXT("Quest notification refreshes a message without an entry widget"), PlainData->Data.TopicText, Expected);
	TestEqual(TEXT("Source retains authored formatting and line breaks"), PlainData->SourceText, Message);
	TestTrue(TEXT("Topic responses use the same refresh path"), TopicData->Data.TopicText.Contains(TEXT("<DialogLink id=\"lost sword\">")));
	TestFalse(TEXT("A still-locked topic remains unlinked"), TopicData->Data.TopicText.Contains(TEXT("id=\"treasure\"")));
	TestEqual(TEXT("The topic ID is unchanged"), TopicData->Data.Id, UnlockedTopic.Id);
	TestEqual(TEXT("The voiceover duration is unchanged"), TopicData->Data.VoiceoverDuration, UnlockedTopic.VoiceoverDuration);
	TestTrue(TEXT("Existing message order is unchanged"), List->GetItemAt(0) == PlainData && List->GetItemAt(1) == TopicData);

	Text->ReprocessTopicLinks();
	Text->ReprocessTopicLinks();
	TestEqual(TEXT("Repeated refreshes do not nest or duplicate links"), PlainData->Data.TopicText, Expected);

	UDialogTextRefreshTestEntry* Entry = NewObject<UDialogTextRefreshTestEntry>(World);
	Entry->SetTextBlock(NewObject<URichTextBlock>(Entry));
	Entry->NativeOnListItemObjectSet(PlainData);
	TestEqual(TEXT("A later-created entry uses the refreshed stored text"), Entry->GetTextData().ToString(), Expected);
	Entry->SetTextData(FText::FromString(Message));
	TestEqual(TEXT("Visible text updates keep the entry's local data in sync"), Entry->GetLocalData().TopicText, Message);
	Entry->NativeOnListItemObjectSet(PlainData);
	TestEqual(TEXT("A recycled entry restores current stored text"), Entry->GetTextData().ToString(), Expected);

	Text->AddEmptyTopicData(Message);
	UDialogTextChunkData* LaterData = CastChecked<UDialogTextChunkData>(List->GetItemAt(List->GetNumItems() - 1));
	TestEqual(TEXT("State arriving before the message produces links immediately"), LaterData->Data.TopicText, Expected);
	TestEqual(TEXT("The link resolves to the correct topic"), Dialog->GetDialogTopicID(TEXT("lost sword")), UnlockedTopic.Id);

	// Link eligibility must continue to follow current conditions on later refreshes.
	Progress.ProgressID = 3;
	Progress.CurrentStep.QuestSubID = 3;
	Bearer->ReplaceQuestData({ Progress });
	TestFalse(TEXT("An exact-step topic loses its link after leaving that step"), PlainData->Data.TopicText.Contains(TEXT("id=\"lost sword\"")));
	TestTrue(TEXT("The newly eligible topic gains its link"), PlainData->Data.TopicText.Contains(TEXT("id=\"treasure\"")));

	Bearer->KnownQuestDispatcher.RemoveAll(Window);
	World->DestroyWorld(false);
	return true;
}

#endif
