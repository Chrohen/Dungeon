#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "UI/DungeonUITheme.h"
#include "HeroProgressionWidget.generated.h"

class UHeroProgressionWidget;
class UVerticalBox;
UENUM()
enum class EProgressionCommand : uint8 { Hero, Purchase, Equip, Swap, Preview, Confirm, Cancel, Close, Acquisitions, Specialization, Loadout };
UCLASS()
class UProgressionButton : public UButton
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<UHeroProgressionWidget> Panel;
	FGuid HeroId;
	FName ItemId;
	int32 SlotIndex = 0;
	EProgressionCommand Command = EProgressionCommand::Hero;
	UFUNCTION() void Choose();
};

// Shared town/result modal. Persistent changes belong to expedition operations.
UCLASS()
class DUNGEON_API UHeroProgressionWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	static UHeroProgressionWidget* Open(APlayerController* Player, FGuid HeroId = FGuid(), FSimpleDelegate OnClosed = FSimpleDelegate());
	// Screen transitions dismiss the modal without rebuilding its previous host.
	static void CloseForPlayer(APlayerController* Player);
	void Execute(EProgressionCommand Command, FGuid Id, FName Item, int32 SlotIndex);
protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
	UPROPERTY() FDungeonUIStyle Theme;
	UPROPERTY() TObjectPtr<class UScrollBox> Catalog;
	UPROPERTY() TObjectPtr<UVerticalBox> Header;
	UPROPERTY() TObjectPtr<UVerticalBox> Heroes;
	UPROPERTY() TObjectPtr<UVerticalBox> ContentRows;
	class UHorizontalBox* Line();
	void Heading(const FString& Value);
	void Close(bool bNotifyHost);
	void Refresh();
	void Label(const FString& Text, bool bAccent = false);
	UProgressionButton* Choice(const FString& Text, EProgressionCommand Command, bool Enabled = true, const FString& Reason = FString(), bool bActive = false, UHorizontalBox* Bar = nullptr);
	UPROPERTY() TObjectPtr<UVerticalBox> Rows;
	FSimpleDelegate Closed;
	FGuid SelectedHero;
	FString Error;
	int32 Page = 0;
	bool bPreview = false;
	bool bProcessing = false;
};
