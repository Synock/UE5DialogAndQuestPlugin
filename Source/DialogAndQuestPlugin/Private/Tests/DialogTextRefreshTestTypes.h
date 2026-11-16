#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/QuestBearerInterface.h"
#include "UI/DialogTextWidget.h"
#include "UI/DialogWindow.h"
#include "DialogTextRefreshTestTypes.generated.h"

UCLASS()
class ADialogTextRefreshTestController : public APlayerController, public IQuestBearerInterface
{
	GENERATED_BODY()

public:
	ADialogTextRefreshTestController();
	virtual UQuestBearerComponent* GetQuestBearerComponent() override { return QuestBearer; }
	virtual const UQuestBearerComponent* GetQuestBearerComponentConst() const override { return QuestBearer; }

private:
	UPROPERTY()
	TObjectPtr<UQuestBearerComponent> QuestBearer;
};

UCLASS()
class UDialogTextRefreshTestWidget : public UDialogTextWidget
{
	GENERATED_BODY()

public:
	void SetList(UListView* List) { ListViewWidget = List; }
};

UCLASS()
class UDialogTextRefreshTestWindow : public UDialogWindow
{
	GENERATED_BODY()

public:
	void Configure(UDialogComponent* Dialog, UDialogTextWidget* Text);
};

UCLASS()
class UDialogTextRefreshTestEntry : public UDialogTextChunkWidget
{
	GENERATED_BODY()

public:
	void SetTextBlock(URichTextBlock* Text) { TextBlock = Text; }
	const FDialogTextData& GetLocalData() const { return LocalData; }
};
