#include "Components/DialogComponent.h"
#include "Engine/AssetManager.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/DialogGameModeInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DialogAndQuestPluginHelper.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"


// Sets default values for this component's properties
UDialogComponent::UDialogComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

//----------------------------------------------------------------------------------------------------------------------

// Called when the game starts
void UDialogComponent::BeginPlay()
{
	Super::BeginPlay();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::StopVoiceover()
{
	++VoiceoverSerial;
	OnVoiceoverStop.Broadcast();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::RequestVoiceover(const TSoftObjectPtr<USoundBase>& VoiceoverCue,
	const FName VoiceoverEventName, const float VoiceoverDuration)
{
	StopVoiceover();

	if (USoundBase* LoadedSound = VoiceoverCue.Get())
	{
		OnVoiceoverRequested.Broadcast(LoadedSound, VoiceoverDuration);
	}
	else if (!VoiceoverCue.IsNull())
	{
		TWeakObjectPtr<UDialogComponent> WeakThis(this);
		UAssetManager::GetStreamableManager().RequestAsyncLoad(
			VoiceoverCue.ToSoftObjectPath(),
			FStreamableDelegate::CreateWeakLambda(this,
				[WeakThis, SoftCue = VoiceoverCue, VoiceoverDuration, Serial = VoiceoverSerial]()
				{
					if (UDialogComponent* Dialog = WeakThis.Get(); Dialog && Dialog->VoiceoverSerial == Serial)
					{
						if (USoundBase* Sound = SoftCue.Get())
							Dialog->OnVoiceoverRequested.Broadcast(Sound, VoiceoverDuration);
					}
				}));
	}

	if (!VoiceoverEventName.IsNone())
		OnMiddlewareVoiceoverRequested.Broadcast(VoiceoverEventName);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::OnRep_DialogData()
{
	DialogTopic.Reset();
	DialogTopicLUT.Reset();
	for (auto& DialogData : DialogTopicData)
	{
		DialogTopic.FindOrAdd(DialogData.Id, DialogData);
		DialogTopicLUT.FindOrAdd(DialogData.Topic.ToLower(), DialogData.Id);
	}
	MarkTopicKeysDirty();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::InitDialogFromAsset(UDialogAsset* Asset, float FactionGreetingLimit)
{
	if (GetOwnerRole() != ROLE_Authority)
		return;

	if (!Asset)
	{
		UE_LOG(LogTemp, Warning, TEXT("UDialogComponent::InitDialogFromAsset — null asset"));
		return;
	}

	GoodGreeting              = Asset->GoodGreeting;
	BadGreeting               = Asset->BadGreeting;
	ConditionalGreetings      = Asset->ConditionalGreetings;

	// If the asset uses the sentinel (-1), fall back to the faction-wide default.
	// Otherwise the asset's own value takes precedence (allows per-NPC overrides).
	GreetingLimit = (Asset->MinimumRelation >= 0.f)
		? Asset->MinimumRelation
		: (FactionGreetingLimit >= 0.f ? FactionGreetingLimit : 0.375f);

	GoodGreetingVoiceover     = Asset->GoodGreetingVoiceover;
	BadGreetingVoiceover      = Asset->BadGreetingVoiceover;
	GoodGreetingVoiceoverPath = GoodGreetingVoiceover.ToSoftObjectPath().ToString();
	BadGreetingVoiceoverPath  = BadGreetingVoiceover.ToSoftObjectPath().ToString();
	for (FConditionalGreeting& Greeting : ConditionalGreetings)
		Greeting.VoiceoverPath = Greeting.Voiceover.ToSoftObjectPath().ToString();

	DialogTopicData.Reset();
	DialogTopic.Reset();
	DialogTopicLUT.Reset();
	UsedTopics.Reset();

	// AddTopicsFromAsset visits shared assets before applying this NPC's overrides.
	TSet<UDialogAsset*> Visited;
	AddTopicsFromAsset(Asset, Visited);
	bDialogInitialized = true;
}

void UDialogComponent::AddTopicsFromAsset(UDialogAsset* Asset, TSet<UDialogAsset*>& Visited)
{
	if (!Asset)
		return;

	// Circular reference guard — a content error, but must not crash the server.
	if (Visited.Contains(Asset))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("UDialogComponent::AddTopicsFromAsset — circular SharedTopicAssets reference detected. "
			     "AssetName='%s'  Path='%s'. "
			     "Open this asset in the Editor and remove the self/circular entry from SharedTopicAssets."),
			*Asset->AssetName, *Asset->GetPathName());
		return;
	}
	Visited.Add(Asset);

	// Depth-first recursion through nested shared assets.
	for (const TSoftObjectPtr<UDialogAsset>& SharedRef : Asset->SharedTopicAssets)
	{
		if (UDialogAsset* Shared = SharedRef.LoadSynchronous())
			AddTopicsFromAsset(Shared, Visited);
	}

	for (const FDialogTopicStruct& Topic : Asset->Topics)
	{
		// Overwrite any previously-added entry with the same ID.
		// Because shared assets are processed before this asset's direct topics,
		// and because the main NPC asset is always the last AddTopicsFromAsset call
		// from InitDialogFromAsset, NPC-specific topics naturally win on ID collision.
		if (DialogTopic.Contains(Topic.Id))
		{
			// Replace in the replicated array as well.
			for (FDialogTopicStruct& Existing : DialogTopicData)
			{
				if (Existing.Id == Topic.Id)
				{
					const FString OldKey = Existing.Topic.ToLower();
					if (DialogTopicLUT.FindRef(OldKey) == Existing.Id)
						DialogTopicLUT.Remove(OldKey);
					Existing = Topic;
					break;
				}
			}
		}
		else
		{
			DialogTopicData.Add(Topic);
		}
		DialogTopic.Add(Topic.Id, Topic);
		DialogTopicLUT.Add(Topic.Topic.ToLower(), Topic.Id);
	}
	MarkTopicKeysDirty();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::InitDialogFromID(int64 ID)
{
	if (GetOwnerRole() != ROLE_Authority)
		return;

	IDialogGameModeInterface* GM = Cast<IDialogGameModeInterface>(UGameplayStatics::GetGameMode(GetWorld()));
	if (!GM)
		return;

	UDialogMainComponent* MainDialog = GM->GetMainDialogComponent();
	if (!MainDialog)
		return;

	// Guard: if the MetaBundle isn't registered yet (e.g. asset not in BP_MainGameMode.DialogAssets,
	// or InitDialog fired before StartPlay finished), do NOT mark as initialized — the NPC's retry
	// timer in InitDialog() depends on bDialogInitialized remaining false.
	if (!MainDialog->HasMetaBundle(ID))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("UDialogComponent::InitDialogFromID — MetaBundle %lld not found in DialogMainComponent. "
			     "Ensure the UDialogAsset is listed in BP_MainGameMode.DialogAssets."), ID);
		return;
	}

	GoodGreeting            = MainDialog->GetGoodGreeting(ID);
	BadGreeting             = MainDialog->GetBadGreeting(ID);
	GreetingLimit           = MainDialog->GetGreetingRelationLimit(ID);
	GoodGreetingVoiceover   = MainDialog->GetGoodGreetingVoiceover(ID);
	BadGreetingVoiceover    = MainDialog->GetBadGreetingVoiceover(ID);
	GoodGreetingVoiceoverPath = GoodGreetingVoiceover.ToSoftObjectPath().ToString();
	BadGreetingVoiceoverPath  = BadGreetingVoiceover.ToSoftObjectPath().ToString();
	ConditionalGreetings      = MainDialog->GetConditionalGreetings(ID);
	for (FConditionalGreeting& Greeting : ConditionalGreetings)
		Greeting.VoiceoverPath = Greeting.Voiceover.ToSoftObjectPath().ToString();
	bDialogInitialized      = true;

	for (const FDialogTopicStruct& DialogData : MainDialog->GetAllDialogTopicForMetaBundle(ID))
	{
		DialogTopicData.Add(DialogData);
		DialogTopic.FindOrAdd(DialogData.Id, DialogData);
		DialogTopicLUT.FindOrAdd(DialogData.Topic.ToLower(), DialogData.Id);
	}
	MarkTopicKeysDirty();
}

//----------------------------------------------------------------------------------------------------------------------

const FDialogTopicStruct* UDialogComponent::GetDialogTopicSafe(int64 ID) const
{
	if (const FDialogTopicStruct* Found = DialogTopic.Find(ID))
		return Found;

	UDialogAndQuestPluginHelper::Warning(FString::Printf(TEXT("Dialog topic ID %lld not found"), ID));
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------

FDialogTopicStruct UDialogComponent::GetDialogTopicByID(int64 ID, bool& bFound) const
{
	if (const FDialogTopicStruct* Found = DialogTopic.Find(ID))
	{
		bFound = true;
		return *Found;
	}

	bFound = false;
	return {};
}

//----------------------------------------------------------------------------------------------------------------------

int64 UDialogComponent::GetDialogTopicID(const FString& ID) const
{
	// LUT keys are stored lowercase — normalize the lookup to match.
	if (const int64* Found = DialogTopicLUT.Find(ID.ToLower()))
		return *Found;

	return 0;
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::RebuildSortedTopicKeysIfNeeded() const
{
	if (!bTopicKeysDirty)
		return;

	SortedTopicKeys.Empty(DialogTopicLUT.Num());
	for (const auto& Pair : DialogTopicLUT)
		SortedTopicKeys.Add(Pair.Key);

	// Longest key first — ensures multi-word phrases are matched before any
	// single-word sub-match (e.g. "lost sword" is tested before "lost").
	SortedTopicKeys.Sort([](const FString& A, const FString& B)
	{
		return A.Len() > B.Len();
	});

	bTopicKeysDirty = false;
}

//----------------------------------------------------------------------------------------------------------------------

FString UDialogComponent::ParseTextHyperlink(const FString& OriginalString, const AActor* DialogActor,
                                             const APlayerController* Controller) const
{
	RebuildSortedTopicKeysIfNeeded();

	// Returns true for characters that are valid word boundaries (whitespace or punctuation).
	auto IsBoundary = [](TCHAR C) -> bool
	{
		return FChar::IsWhitespace(C)
			|| C == '.' || C == ',' || C == '!' || C == '?' || C == ':' || C == ';';
	};

	const int32 TextLen = OriginalString.Len();
	FString Result;
	Result.Reserve(TextLen * 2); // over-estimate to avoid reallocations from markup

	int32 Pos = 0;
	while (Pos < TextLen)
	{
		// Only try to match a topic keyword at word-start positions.
		const bool bAtWordStart = (Pos == 0) || IsBoundary(OriginalString[Pos - 1]);

		bool bMatched = false;
		if (bAtWordStart)
		{
			for (const FString& Key : SortedTopicKeys)
			{
				// Keys are stored lowercase; Key.Len() == the original topic length.
				const int32 KeyLen = Key.Len();
				if (KeyLen == 0 || Pos + KeyLen > TextLen)
					continue;

				// Quick first-char reject using lowercase comparison.
				if (FChar::ToLower(OriginalString[Pos]) != Key[0])
					continue;

				// Full case-insensitive substring comparison.
				if (OriginalString.Mid(Pos, KeyLen).ToLower() != Key)
					continue;

				// Verify the matched phrase ends at a word boundary.
				const int32 AfterPos = Pos + KeyLen;
				TCHAR SupChar = 0;   // trailing punctuation to re-emit after </>
				int32 AdvanceExtra = 0;

				if (AfterPos == TextLen)
				{
					// End of string — valid boundary, nothing to capture.
				}
				else if (FChar::IsWhitespace(OriginalString[AfterPos]))
				{
					// Space follows — valid boundary; space will be copied in next iteration.
				}
				else if (IsBoundary(OriginalString[AfterPos]))
				{
					// Non-space punctuation (e.g. ',' or '.') — capture it so it appears
					// after </> in the output, then skip it in the main loop.
					SupChar      = OriginalString[AfterPos];
					AdvanceExtra = 1;
				}
				else
				{
					// Mid-word — not a real boundary; reject this key.
					continue;
				}

				// Condition gate — respect quest-state / relation / item requirements.
				// LUT key is lowercase; Key is already lowercase.
				const int64* TopicIDPtr = DialogTopicLUT.Find(Key);
				const FDialogTopicStruct* TopicPtr = TopicIDPtr ? DialogTopic.Find(*TopicIDPtr) : nullptr;
				if (!TopicPtr || !CanDiscuss(*TopicPtr, DialogActor, Controller))
					continue; // condition failed; fall through to plain-text copy

				// id attribute = lowercase key (for LUT lookup on click).
				// Visible content = original-case text from the author's dialog string.
				const FString OriginalText = OriginalString.Mid(Pos, KeyLen);
				Result += FString::Printf(TEXT("<DialogLink id=\"%s\">%s</>"), *Key, *OriginalText);
				if (SupChar != 0)
					Result += SupChar;

				Pos += KeyLen + AdvanceExtra;
				bMatched = true;
				break;
			}
		}

		if (!bMatched)
		{
			Result += OriginalString[Pos];
			++Pos;
		}
	}

	return Result;
}

//----------------------------------------------------------------------------------------------------------------------

bool UDialogComponent::CanDiscuss(const FDialogTopicStruct& Topic, const AActor* Actor, const APlayerController* Player) const
{
	if (Topic.TopicCondition.bConsumeOnUse && Player)
	{
		const auto* Used = UsedTopics.Find(Player);
		if (Used && Used->Contains(Topic.Id))
			return false;
	}
	return Topic.TopicCondition.VerifyCondition(Actor, Player);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::MarkTopicUsed(int64 ID, APlayerController* Player)
{
	if (!Player)
		return;

	for (auto It = UsedTopics.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
			It.RemoveCurrent();
	}
	UsedTopics.FindOrAdd(Player).Add(ID);
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::ConsumeTopicByID(int64 TopicID)
{
	DialogTopic.Remove(TopicID);

	// Also remove from replicated array and LUT
	for (int32 i = DialogTopicData.Num() - 1; i >= 0; --i)
	{
		if (DialogTopicData[i].Id == TopicID)
		{
			// LUT keys are lowercase — normalize the removal key to match.
			DialogTopicLUT.Remove(DialogTopicData[i].Topic.ToLower());
			DialogTopicData.RemoveAt(i);
			break;
		}
	}
	MarkTopicKeysDirty();
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::OnRep_GreetingVoiceovers()
{
	if (!GoodGreetingVoiceoverPath.IsEmpty())
		GoodGreetingVoiceover = TSoftObjectPtr<USoundBase>(FSoftObjectPath(GoodGreetingVoiceoverPath));
	if (!BadGreetingVoiceoverPath.IsEmpty())
		BadGreetingVoiceover = TSoftObjectPtr<USoundBase>(FSoftObjectPath(BadGreetingVoiceoverPath));
}

void UDialogComponent::OnRep_ConditionalGreetings()
{
	for (FConditionalGreeting& Greeting : ConditionalGreetings)
	{
		if (!Greeting.VoiceoverPath.IsEmpty())
			Greeting.Voiceover = TSoftObjectPtr<USoundBase>(FSoftObjectPath(Greeting.VoiceoverPath));
	}
}

bool UDialogComponent::FindConditionalGreeting(const AActor* DialogActor, const APlayerController* Controller,
	FText& OutText, TSoftObjectPtr<USoundBase>& OutVoiceover) const
{
	if (const FConditionalGreeting* Greeting = FindBestMatchingConditionalGreeting(ConditionalGreetings, DialogActor, Controller))
	{
		OutText = Greeting->Text;
		OutVoiceover = Greeting->GetVoiceover();
		return true;
	}

	return false;
}

//----------------------------------------------------------------------------------------------------------------------

void UDialogComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDialogComponent, DialogTopicData);
	DOREPLIFETIME(UDialogComponent, DialogName);
	DOREPLIFETIME(UDialogComponent, GoodGreeting);
	DOREPLIFETIME(UDialogComponent, BadGreeting);
	DOREPLIFETIME(UDialogComponent, GreetingLimit);
	DOREPLIFETIME(UDialogComponent, bDialogInitialized);
	DOREPLIFETIME(UDialogComponent, GoodGreetingVoiceoverPath);
	DOREPLIFETIME(UDialogComponent, BadGreetingVoiceoverPath);
	DOREPLIFETIME(UDialogComponent, ConditionalGreetings);
}
