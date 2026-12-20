#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/WorldSubsystem.h"
#include "Battle/BattleTypes.h"
#include "DungeonTooltip.generated.h"

struct FDungeonHint
{
	FString Details;
	FString Reason;
	FString Text() const { return Reason.IsEmpty() ? Details : Details.IsEmpty() ? Reason : Details + TEXT("\n") + Reason; }
	static FString Explain(EBattleActionResult Result);
};

UCLASS()
class UDungeonTooltipWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void Present(const FString& Value, UWidget* Extra);
	void Place(UWidget* Anchor);
	static FVector2D Position(FVector2D Min, FVector2D Max, FVector2D Size, FVector2D Start, FVector2D End);
private:
	UPROPERTY() TObjectPtr<class UTextBlock> Label;
	UPROPERTY() TObjectPtr<class UVerticalBox> Stack;
	FVector2D LastPosition{-1,-1};
};

UCLASS()
class UDungeonTooltipService : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UDungeonTooltipService* Get(const UWidget* Widget);
	void Request(UWidget* Source, const FDungeonHint& Hint, bool WorldTarget = false, UWidget* Extra = nullptr);
	void Cancel(UWidget* Source = nullptr);
#if WITH_DEV_AUTOMATION_TESTS
	UDungeonTooltipWidget* GetPopup() const { return Popup; }
#endif
	virtual void Deinitialize() override;
private:
	void Update();
	TWeakObjectPtr<UWidget> Owner;
	TWeakObjectPtr<UWidget> Content;
	TWeakObjectPtr<UPanelWidget> OriginalParent;
	UPROPERTY() TObjectPtr<UDungeonTooltipWidget> Popup;
	FString Value;
	bool bCursor = false;
	FTimerHandle Delay;
};
