#include "UI/DialogWindow.h"

#include "Components/WidgetSwitcher.h"
#include "Components/Button.h"
#include "Engine/AssetManager.h"
#include "Interfaces/DialogConsequenceInterface.h"
#include "Interfaces/DialogInterface.h"
#include "Interfaces/QuestBearerInterface.h"
#include "Sound/SoundBase.h"
#include "UI/DialogBankWidget.h"
#include "UI/DialogFooterWidget.h"
#include "UI/DialogGiveWidget.h"
#include "UI/DialogHeaderWidget.h"
#include "UI/DialogRepairWidget.h"
#include "UI/DialogTextWidget.h"
#include "UI/DialogTopicWidget.h"
#include "UI/DialogTradeWidget.h"
#include "UI/DialogTrainWidget.h"

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::NativeConstruct()
{
	Super::NativeConstruct();

	if (!Footer || !Header || !TopicList || !TopicText || !WidgetSwitcher)
	{
		UE_LOG(LogTemp, Error, TEXT("UDialogWindow: Required widgets not bound. Check Blueprint widget names match BindWidget properties."));
	}
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::AddTradeWidget(UDialogTradeWidget* TradeWidget)
{
	TradeWidgetPointer = TradeWidget;
	if (TradeWidgetPointer)
		TradeWidgetPointer->InitDialog(this);
	if (WidgetSwitcher && TradeWidgetPointer)
		WidgetSwitcher->AddChild(TradeWidgetPointer);
}

void UDialogWindow::AddGiveWidget(UDialogGiveWidget* GiveWidget)
{
	GiveWidgetPointer = GiveWidget;
	if (GiveWidgetPointer)
		GiveWidgetPointer->InitDialog(this);
	if (WidgetSwitcher && GiveWidgetPointer)
		WidgetSwitcher->AddChild(GiveWidgetPointer);
}

void UDialogWindow::AddTrainWidget(UDialogTrainWidget* TrainWidget)
{
	TrainWidgetPointer = TrainWidget;
	if (TrainWidgetPointer)
		TrainWidgetPointer->InitDialog(this);
	if (WidgetSwitcher && TrainWidgetPointer)
		WidgetSwitcher->AddChild(TrainWidgetPointer);
}

void UDialogWindow::AddBankWidget(UDialogBankWidget* BankWidget)
{
	BankWidgetPointer = BankWidget;
	if (BankWidgetPointer)
		BankWidgetPointer->InitDialog(this);
	if (WidgetSwitcher && BankWidgetPointer)
		WidgetSwitcher->AddChild(BankWidgetPointer);
}

void UDialogWindow::AddRepairWidget(UDialogRepairWidget* RepairWidget)
{
	RepairWidgetPointer = RepairWidget;
	if (RepairWidgetPointer)
		RepairWidgetPointer->InitDialog(this);
	if (WidgetSwitcher && RepairWidgetPointer)
		WidgetSwitcher->AddChild(RepairWidgetPointer);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::InitializeServiceWidgets()
{
	if (TradeWidgetPointer)
		TradeWidgetPointer->InitDialog(this);
	if (GiveWidgetPointer)
		GiveWidgetPointer->InitDialog(this);
	if (TrainWidgetPointer)
		TrainWidgetPointer->InitDialog(this);
	if (BankWidgetPointer)
		BankWidgetPointer->InitDialog(this);
	if (RepairWidgetPointer)
		RepairWidgetPointer->InitDialog(this);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::InitDialogWindow_Implementation(UDialogComponent* InputDialogComponent, AActor* ActorDialog)
{
	if (!IsValid(InputDialogComponent) || !Header || !Footer || !TopicText || !TopicList || !WidgetSwitcher)
		return;

	if (DialogComponent)
		EndConversation();
	bClosed = false;
	RelationValue = 0.5f;
	RelationString.Reset();

	DialogActor = ActorDialog;

	IDialogInterface* DialogActorInterface = Cast<IDialogInterface>(DialogActor);
	if (DialogActor && DialogActorInterface)
	{
		RelationValue  = DialogActorInterface->GetRelation(GetOwningPlayerPawn());
		RelationString = DialogActorInterface->GetRelationString(RelationValue);
		DialogComponent = DialogActorInterface->GetDialogComponent();
	}
	else
	{
		DialogComponent = InputDialogComponent;
		PostInitRelation();
	}

	if (!IsValid(DialogComponent))
		DialogComponent = InputDialogComponent;

	Footer->InitDialog(this);
	Header->InitDialog(this);
	TopicText->InitDialog(this);
	TopicList->InitDialog(this);
	InitializeServiceWidgets();
	DisplayMainDialogWidget_Implementation();

	if (Header && DialogActorInterface)
	{
		Header->ConfigureButtons(
			DialogActorInterface->CanTrade(),
			DialogActorInterface->CanGive(),
			DialogActorInterface->CanTrainPlayer(GetOwningPlayerPawn()),
			DialogActorInterface->CanBank(),
			DialogActorInterface->CanRepair()
		);
		// Disable service buttons when relation is below the NPC's greeting threshold.
		// Buttons remain visible but greyed-out so the player can see what they're missing.
		const bool bRelationOK = RelationValue >= DialogComponent->GetGreetingLimit();
		Header->SetServiceButtonsEnabled(bRelationOK);
		Header->SetRelationValue(RelationValue);
		Header->SetRelationString(RelationString);
		Header->SetDialogName(DialogActorInterface->GetCharacterNameForDialog().ToString());
	}

	else
	{
		Header->ConfigureButtons(false, false, false, false, false);
		Header->SetRelationValue(RelationValue);
		Header->SetRelationString(RelationString);
	}

	TopicText->ClearList();
	TopicList->UpdateTopicData();

	FText GreetingText;
	TSoftObjectPtr<USoundBase> GreetingVO;
	const bool bHasConditionalGreeting = DialogComponent->FindConditionalGreeting(
		DialogActor, GetOwningPlayer(), GreetingText, GreetingVO);
	const bool bGoodGreeting = RelationValue >= DialogComponent->GetGreetingLimit();
	if (!bHasConditionalGreeting && bGoodGreeting)
	{
		GreetingText = DialogComponent->GetGoodGreeting();
		GreetingVO = DialogComponent->GetGoodGreetingVoiceover();
	}
	else if (!bHasConditionalGreeting)
	{
		// Allow the NPC (or any IDialogInterface implementor) to supply a context-aware
		// Falls back to the static BadGreeting in the DialogComponent when not overridden.
		FText ChosenBadGreeting = DialogActorInterface
			? DialogActorInterface->GetContextualBadGreeting(RelationValue, GetOwningPlayerPawn())
			: DialogComponent->GetBadGreeting();
		GreetingText = ChosenBadGreeting;
		GreetingVO = DialogComponent->GetBadGreetingVoiceover();
	}
	TopicText->AddEmptyTopicData(GreetingText.ToString());

	RequestGreetingVoiceover(GreetingVO);

	if (IQuestBearerInterface* BearerInterface = Cast<IQuestBearerInterface>(GetOwningPlayer()))
	{
		if (auto* Bearer = BearerInterface->GetQuestBearerComponent())
			Bearer->KnownQuestDispatcher.AddUniqueDynamic(this, &UDialogWindow::DisplayJournalUpdate);
	}
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::EndConversation()
{
	if (bClosed)
		return;

	bClosed = true;
	StopVoiceoverForServiceTab();
	if (auto* Player = Cast<IQuestBearerInterface>(GetOwningPlayer()))
	{
		if (auto* Bearer = Player->GetQuestBearerComponent())
			Bearer->KnownQuestDispatcher.RemoveAll(this);
	}
	DialogActor = nullptr;
	DialogComponent = nullptr;
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::CloseWindow_Implementation()
{
	if (bClosed)
		return;

	EndConversation();
	DisplayMainDialogWidget_Implementation();
#if WITH_AUTOMATION_WORKER || (WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS)
	++CloseWindowBroadcastCountForTests;
#endif
	OnExit.Broadcast();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::RefreshDialogOptions_Implementation()
{
#if WITH_AUTOMATION_WORKER || (WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS)
	++RefreshDialogOptionsCountForTests;
#endif
	if (bClosed || !TopicList || !TopicText || !IsValid(DialogComponent))
		return;

	RefreshRelation();
	TopicList->UpdateTopicData();
	TopicText->ReprocessTopicLinks();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::DisplayDialogTopic_Implementation(int64 ID)
{
	if (bClosed || !IsValid(DialogComponent) || !TopicText || (WidgetSwitcher && WidgetSwitcher->GetActiveWidget() != TopicText))
		return;

	bool bFound = false;
	const FDialogTopicStruct Topic = DialogComponent->GetDialogTopicByID(ID, bFound);
	// A stale link must not display, consume or voice a topic that just became unavailable.
	if (!bFound || !DialogComponent->CanDiscuss(Topic, DialogActor.Get(), GetOwningPlayer()))
	{
		RefreshDialogOptions_Implementation();
		return;
	}

	InvalidatePendingGreetingVoiceover();
	UDialogComponent* Source = DialogComponent;
	TopicText->AddTopicText(ID);

	if (Topic.Consequence.HasConsequence())
	{
		if (IDialogConsequenceInterface* Handler = Cast<IDialogConsequenceInterface>(GetOwningPlayer()))
			Handler->HandleDialogConsequence(Topic.Id, DialogActor.Get());
	}

	if (DialogComponent != Source || bClosed)
		return;

	if (Topic.TopicCondition.bConsumeOnUse)
		DialogComponent->MarkTopicUsed(ID, GetOwningPlayer());

	DialogComponent->RequestVoiceover(Topic.VoiceoverCue, Topic.VoiceoverEventName, Topic.VoiceoverDuration);


	RefreshDialogOptions_Implementation();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::DisplayDialogTopicFromString_Implementation(const FString& ID)
{
	if (IsValid(DialogComponent))
	{
		const int64 TopicID = DialogComponent->GetDialogTopicID(ID);
		if (TopicID != 0)
			DisplayDialogTopic_Implementation(TopicID);
	}
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::DisplayPlainString_Implementation(const FString& PlainString)
{
	if (!bClosed && TopicText && IsValid(DialogComponent))
		TopicText->AddEmptyTopicData(PlainString);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::DisplayJournalUpdate()
{
	if (bClosed || !TopicText)
		return;

	RefreshDialogOptions_Implementation();
	TopicText->AddEmptyTopicData(TEXT("<Important>Your quest journal has been updated.</>"));
}

//----------------------------------------------------------------------------------------------------------------------

bool UDialogWindow::RefreshRelation()
{
	const auto* Actor = Cast<IDialogInterface>(DialogActor.Get());
	if (!Actor || !Header || !IsValid(DialogComponent))
		return false;

	const float Current = Actor->GetRelation(GetOwningPlayerPawn());
	if (Current == RelationValue)
		return false;

	RelationValue = Current;
	RelationString = Actor->GetRelationString(Current);
	Header->SetRelationValue(Current);
	Header->SetRelationString(RelationString);
	Header->SetServiceButtonsEnabled(Current >= DialogComponent->GetGreetingLimit());
	return true;
}

//----------------------------------------------------------------------------------------------------------------------

bool UDialogWindow::IsDisplayingTradeWidget() const
{
	return TradeWidgetPointer && WidgetSwitcher && WidgetSwitcher->GetActiveWidget() == TradeWidgetPointer;
}

//----------------------------------------------------------------------------------------------------------------------

bool UDialogWindow::CanOpenService(const UButton* Button) const
{
	return !bClosed && (!DialogComponent || !Button || (Button->GetVisibility() == ESlateVisibility::Visible && Button->GetIsEnabled()));
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::UpdateServiceState(UButton* Button)
{
	if (TopicList)
		TopicList->SetIsEnabled(!Button);
	if (Header)
		Header->SetActiveService(Button);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogWindow::DisplayMainDialogWidget_Implementation()
{
	if (IsDisplayingGiveWidget())
		GiveWidgetPointer->EndGive();

#if WITH_AUTOMATION_WORKER || (WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS)
	++MainDialogDisplayCountForTests;
#endif
	if (TopicText && WidgetSwitcher)
		WidgetSwitcher->SetActiveWidget(TopicText);
	UpdateServiceState(nullptr);
}

void UDialogWindow::DisplayTradeWidget_Implementation()
{
	UButton* Button = Header ? Header->GetTradeButton() : nullptr;
	if (!CanOpenService(Button))
		return;

	StopVoiceoverForServiceTab();
	OnTrade.Broadcast();
	if (TradeWidgetPointer && WidgetSwitcher)
	{
		WidgetSwitcher->SetActiveWidget(TradeWidgetPointer);
		UpdateServiceState(Button);
	}
}

void UDialogWindow::DisplayGiveWidget_Implementation()
{
	UButton* Button = Header ? Header->GetGiveButton() : nullptr;
	if (!CanOpenService(Button))
		return;

	if (IsDisplayingGiveWidget())
		return;

	StopVoiceoverForServiceTab();
	OnGive.Broadcast();
	if (GiveWidgetPointer && WidgetSwitcher)
	{
		WidgetSwitcher->SetActiveWidget(GiveWidgetPointer);
		GiveWidgetPointer->OnDisplayed();
		UpdateServiceState(Button);
	}
}

bool UDialogWindow::IsDisplayingGiveWidget() const
{
	return GiveWidgetPointer && WidgetSwitcher && WidgetSwitcher->GetActiveWidget() == GiveWidgetPointer;
}

void UDialogWindow::DisplayTrainDialogWidget_Implementation()
{
	UButton* Button = Header ? Header->GetTrainButton() : nullptr;
	if (!CanOpenService(Button) || (TrainWidgetPointer && WidgetSwitcher && WidgetSwitcher->GetActiveWidget() == TrainWidgetPointer))
		return;

	StopVoiceoverForServiceTab();
	OnTrain.Broadcast();
	if (TrainWidgetPointer && WidgetSwitcher)
	{
		WidgetSwitcher->SetActiveWidget(TrainWidgetPointer);
		UpdateServiceState(Button);
		TrainWidgetPointer->DoOnDisplay();
	}
}

void UDialogWindow::DisplayBankDialogWidget_Implementation()
{
	UButton* Button = Header ? Header->GetBankButton() : nullptr;
	if (!CanOpenService(Button) || (BankWidgetPointer && WidgetSwitcher && WidgetSwitcher->GetActiveWidget() == BankWidgetPointer))
		return;

	StopVoiceoverForServiceTab();
	OnBank.Broadcast();
	if (BankWidgetPointer && WidgetSwitcher)
	{
		WidgetSwitcher->SetActiveWidget(BankWidgetPointer);
		UpdateServiceState(Button);
		BankWidgetPointer->DoOnDisplay();
	}
}

void UDialogWindow::DisplayRepairDialogWidget_Implementation()
{
	UButton* Button = Header ? Header->GetRepairButton() : nullptr;
	if (!CanOpenService(Button) || (RepairWidgetPointer && WidgetSwitcher && WidgetSwitcher->GetActiveWidget() == RepairWidgetPointer))
		return;

	StopVoiceoverForServiceTab();
	OnRepair.Broadcast();
	if (RepairWidgetPointer && WidgetSwitcher)
	{
		WidgetSwitcher->SetActiveWidget(RepairWidgetPointer);
		UpdateServiceState(Button);
		RepairWidgetPointer->DoOnDisplay();
	}
}

void UDialogWindow::InvalidatePendingGreetingVoiceover()
{
	++GreetingVoiceoverRequestSerial;
}

void UDialogWindow::StopVoiceoverForServiceTab()
{
	InvalidatePendingGreetingVoiceover();

	if (DialogComponent)
	{
		DialogComponent->StopVoiceover();
	}
}

void UDialogWindow::RequestGreetingVoiceover(const TSoftObjectPtr<USoundBase>& GreetingVoiceover)
{
	if (GreetingVoiceover.IsNull())
	{
		return;
	}

	const int32 RequestSerial = GreetingVoiceoverRequestSerial;
	TWeakObjectPtr<UDialogComponent> WeakComp(DialogComponent.Get());
	UAssetManager::GetStreamableManager().RequestAsyncLoad(
		GreetingVoiceover.ToSoftObjectPath(),
		FStreamableDelegate::CreateWeakLambda(this,
			[WeakComp, SoftVO = GreetingVoiceover, WeakWindow = TWeakObjectPtr<UDialogWindow>(this), RequestSerial]()
			{
				UDialogWindow* Window = WeakWindow.Get();
				if (!Window || !Window->ShouldPlayPendingGreetingVoiceover(RequestSerial))
				{
					return;
				}

				if (UDialogComponent* DC = WeakComp.Get())
				{
					if (USoundBase* Sound = SoftVO.Get())
					{
						DC->OnVoiceoverRequested.Broadcast(Sound, 0.f);
					}
				}
			})
	);
}

bool UDialogWindow::ShouldPlayPendingGreetingVoiceover(int32 RequestSerial) const
{
	return GreetingVoiceoverRequestSerial == RequestSerial &&
		DialogComponent &&
		WidgetSwitcher &&
		TopicText &&
		WidgetSwitcher->GetActiveWidget() == TopicText;
}
