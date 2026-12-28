
#include "UI/RichInlineHyperlinkDecorator.h"

#include "Framework/Text/SlateHyperlinkRun.h"
#include "UI/DialogTextChunkWidget.h"
#include "Interfaces/DialogDisplayInterface.h"
#include "Widgets/Input/SRichTextHyperlink.h"

class FRichInlineHyperlinkDecorator : public FRichTextDecorator
{
protected:
	virtual TSharedPtr<SWidget> CreateDecoratorWidget(const FTextRunInfo& RunInfo,
	                                                  const FTextBlockStyle& TextStyle) const override;
	FHyperlinkStyle LinkStyle;
	TWeakObjectPtr<UDialogTextChunkWidget> Chunk;
	TWeakObjectPtr<URichInlineHyperlinkDecorator> LocalDecorator;

public:
	FRichInlineHyperlinkDecorator(URichTextBlock* InOwner, class URichInlineHyperlinkDecorator* Decorator);
	virtual bool Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const override;
};

//----------------------------------------------------------------------------------------------------------------------

URichInlineHyperlinkDecorator::URichInlineHyperlinkDecorator(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

//----------------------------------------------------------------------------------------------------------------------

FRichInlineHyperlinkDecorator::FRichInlineHyperlinkDecorator(URichTextBlock* InOwner,
                                                             URichInlineHyperlinkDecorator* Decorator)
	: FRichTextDecorator(InOwner)
{
	LinkStyle = Decorator->Style;
	LocalDecorator = Decorator;
	Chunk = InOwner->GetTypedOuter<UDialogTextChunkWidget>();
}

//----------------------------------------------------------------------------------------------------------------------

bool FRichInlineHyperlinkDecorator::Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const

{
	return RunParseResult.Name == TEXT("DialogLink") && RunParseResult.MetaData.Contains(TEXT("id"));
}

//----------------------------------------------------------------------------------------------------------------------

TSharedPtr<SWidget> FRichInlineHyperlinkDecorator::CreateDecoratorWidget(
	const FTextRunInfo& RunInfo, const FTextBlockStyle& TextStyle) const
{
	// The lookup key may differ from the displayed phrase.
	const FString* IDPtr = RunInfo.MetaData.Find(TEXT("id"));
	const FString LookupKey = IDPtr ? *IDPtr : RunInfo.Content.ToString();

	if (Chunk.IsValid())
	{
		if (TSharedPtr<SWidget> CustomLink = Chunk->CreateTopicLink(LookupKey, RunInfo.Content))
			return CustomLink;
	}

	auto Model = MakeShared<FSlateHyperlinkRun::FWidgetViewModel>();
	return SNew(SRichTextHyperlink, Model)
		.Text(RunInfo.Content)
		.Style(&LinkStyle)
		.OnNavigate(FSimpleDelegate::CreateLambda([Decorator = LocalDecorator, LookupKey]()
		{
			if (Decorator.IsValid())
				Decorator->ClickFun(LookupKey);
		}));
}

//----------------------------------------------------------------------------------------------------------------------

TSharedPtr<ITextDecorator> URichInlineHyperlinkDecorator::CreateDecorator(URichTextBlock* InOwner)
{
	TSharedPtr<ITextDecorator> Output = MakeShareable(new FRichInlineHyperlinkDecorator(InOwner, this));
	return Output;
}

//----------------------------------------------------------------------------------------------------------------------

void URichInlineHyperlinkDecorator::ClickFun_Implementation(const FString& ID)
{
	const auto* Owner = GetTypedOuter<UUserWidget>();
	APlayerController* PlayerController = Owner ? Owner->GetOwningPlayer() : nullptr;
	if (PlayerController && PlayerController->Implements<UDialogDisplayInterface>())
		IDialogDisplayInterface::Execute_TriggerDialogOption(PlayerController, ID);
}
