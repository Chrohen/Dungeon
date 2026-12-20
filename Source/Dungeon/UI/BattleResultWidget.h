#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleTypes.h"
#include "UI/UITypes.h"
#include "Expedition/FloorResult.h"
#include "BattleResultWidget.generated.h"

class UButton;
class UTextBlock;

// Frozen results for victory, retreat and defeat. Native scrolling UMG layout.
// Scenario travel stays disabled until an expedition consumer commits the result.
UCLASS(Abstract)
class DUNGEON_API UBattleResultWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// Открывает экран Rewards (победа) или Defeat (поражение). None скрывает окно
	void ShowResult(EBattleResult Result);
	void ShowFloorResult(const FFloorResult& Result, EFloorPhase Phase, EFloorTransitionRequest Request);
	static FText MakeFloorSummary(const FFloorResult& Result, const class UExpeditionSubsystem* Expedition = nullptr);

	// Скрывает окно
	void Hide();

	EBattleResultScreen GetScreen() const { return Screen; }

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION()
	void OnPrimaryClicked();

	UFUNCTION()
	void OnSecondaryClicked();
	UFUNCTION() void OpenProgression();
	UPROPERTY() TObjectPtr<UButton> ProgressionButton;

	void ShowScreen(EBattleResultScreen NewScreen);

	// Решение 13: GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>()->RestartBattle(). Без GameMode - предупреждение
	void RestartBattle();
	UPROPERTY(Transient)
	FFloorResult FrozenResult;
	EFloorTransitionRequest TransitionRequest = EFloorTransitionRequest::None;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> RewardsText;

	UPROPERTY(Transient)
	TObjectPtr<class UHorizontalBox> Portraits;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> PrimaryButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PrimaryText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SecondaryButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SecondaryText;

	UPROPERTY(Transient)
	EBattleResultScreen Screen = EBattleResultScreen::None;
};
