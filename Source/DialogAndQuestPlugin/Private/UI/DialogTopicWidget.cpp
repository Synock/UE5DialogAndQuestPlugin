#include "UI/DialogTopicWidget.h"

void UDialogTopicWidget::InitDialog(UObject* InputParentDialog)
{
	ParentDialogObject = InputParentDialog;
	DialogComponent    = IDialogWindowInterface::Execute_GetDialogComponent(InputParentDialog);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogTopicWidget::ClearList()
{
	if (TopicListView)
		TopicListView->ClearListItems();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogTopicWidget::AddTopicData(const FDialogTextData& DialogTopic)
{
	if (!TopicListView)
		return;

	UDialogTextChunkData* Data = NewObject<UDialogTextChunkData>(this);
	Data->Data   = DialogTopic;
	Data->Parent = ParentDialogObject;
	TopicListView->AddItem(Data);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogTopicWidget::UpdateTopicData()
{
	if (!TopicListView)
		return;
	if (!DialogComponent || !ParentDialogObject)
	{
		ClearList();
		return;
	}

	AActor* DialogActor = IDialogWindowInterface::Execute_GetDialogActor(ParentDialogObject.Get());
	APlayerController* ConditionController = GetOwningPlayer();
#if WITH_AUTOMATION_WORKER || (WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS)
	if (!ConditionController)
		ConditionController = ConditionControllerForTests.Get();
#endif

	TArray<FDialogTextData> Available;
	for (const auto& Topic : DialogComponent->GetAllDialogTopic())
	{
		if (DialogComponent->CanDiscuss(Topic, DialogActor, ConditionController))
		{
			FDialogTextData TextData;
			TextData.Id        = Topic.Id;
			TextData.TopicName = Topic.Topic;
			TextData.TopicText = Topic.TopicText.ToString();
			Available.Add(MoveTemp(TextData));
		}
	}

	// An unrelated inventory refresh must not recycle a button under the mouse.
	bool bChanged = Available.Num() != TopicListView->GetNumItems();
	for (int32 Index = 0; !bChanged && Index < Available.Num(); ++Index)
	{
		const auto* Entry = Cast<UDialogTextChunkData>(TopicListView->GetItemAt(Index));
		const auto& Topic = Available[Index];
		bChanged = !Entry || Entry->Parent != ParentDialogObject || Entry->Data.Id != Topic.Id ||
			Entry->Data.TopicName != Topic.TopicName || Entry->Data.TopicText != Topic.TopicText;
	}
	if (!bChanged)
		return;

	ClearList();
	for (const auto& Topic : Available)
		AddTopicData(Topic);
}
