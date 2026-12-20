#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleTypes.h"
#include "Input/InputTypes.h"
#include "Components/Button.h"
#include "BattleActionPanelWidget.generated.h"

class UBattleSelectionComponent;
class UBattleSubsystem;
class UButton;
class UBorder;
class UTextBlock;
class UVerticalBox;
class UWrapBox;
class AHeroUnit;
class ADungeonUnit;

class UBattleActionPanelWidget;
UCLASS()
class UAbilityTileChoiceButton : public UButton
{
 GENERATED_BODY()
public:
 UPROPERTY() TObjectPtr<UBattleActionPanelWidget> Panel;
 FIntPoint Tile;
 bool bFollowUp = false;
 UFUNCTION() void Choose();
};

// Native controls also work with the existing HUD Blueprint.
UCLASS()
class DUNGEON_API UBattleActionPanelWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void ChooseTile(FIntPoint Tile, bool bFollowUp);
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	UFUNCTION() void Refresh();
	UFUNCTION() void SelectionChanged(ESelectionState State, AHeroUnit* Hero, int32 AbilityIndex);
	UFUNCTION() void Interact();
	UFUNCTION() void Evacuate();
	UFUNCTION() void Accept();
	UFUNCTION() void Cancel();
	UFUNCTION() void UnitChanged(ADungeonUnit* Unit);
	UFUNCTION() void PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase);
	UFUNCTION() void ToggleAbilityMode();
	UFUNCTION() void TogglePushDistance();
	UFUNCTION() void ToggleDashStop();
	UFUNCTION() void ConfirmAbility();
	UFUNCTION() void ClearFollowUp();
	UPROPERTY() TObjectPtr<UButton> DashStopButton;
	UPROPERTY() TObjectPtr<UButton> ConfirmAbilityButton;
	UPROPERTY() TObjectPtr<UButton> ClearFollowUpButton;
	UPROPERTY() TObjectPtr<UWrapBox> TileChoices;

	UPROPERTY(Transient) TObjectPtr<UButton> AbilityModeButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AbilityModeText;
	UPROPERTY(Transient) TObjectPtr<UButton> PushDistanceButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PushDistanceText;
	UPROPERTY(Transient) TObjectPtr<UButton> InteractButton;
	UPROPERTY(Transient) TObjectPtr<UButton> EvacuateButton;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ConfirmationBox;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ConfirmationText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ResourceText;
	UPROPERTY(Transient) TObjectPtr<class UHorizontalBox> ActionBox;
	UPROPERTY(Transient) TObjectPtr<UBorder> OptionsPanel;
	UPROPERTY(Transient) TObjectPtr<UBorder> ConfirmationPanel;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSelectionComponent> Selection;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSubsystem> Battle;
};
