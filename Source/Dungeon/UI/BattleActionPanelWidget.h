#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleTypes.h"
#include "Input/InputTypes.h"
#include "BattleActionPanelWidget.generated.h"

class UBattleSelectionComponent;
class UBattleSubsystem;
class UButton;
class UTextBlock;
class UVerticalBox;
class AHeroUnit;

// Native controls also work with the existing HUD Blueprint.
UCLASS()
class DUNGEON_API UBattleActionPanelWidget : public UUserWidget
{
	GENERATED_BODY()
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
	UPROPERTY(Transient) TObjectPtr<UButton> InteractButton;
	UPROPERTY(Transient) TObjectPtr<UButton> EvacuateButton;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> ConfirmationBox;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ConfirmationText;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSelectionComponent> Selection;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSubsystem> Battle;
};
