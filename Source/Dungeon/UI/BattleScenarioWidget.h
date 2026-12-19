#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleTypes.h"
#include "BattleScenarioWidget.generated.h"

class UBattleSubsystem;
class UTextBlock;
class AHeroUnit;
class ADungeonUnit;

UCLASS()
class DUNGEON_API UBattleScenarioWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	static constexpr float RightInset = 20.f;
	static constexpr float TopInset = 80.f;
	static constexpr float PanelWidth = 360.f;
	static constexpr float PanelHeight = 320.f;
	static constexpr float PanelPadding = 10.f;
	static FText MakeSummary(const UBattleSubsystem& Battle);
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	UFUNCTION() void Refresh();
	UFUNCTION() void PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase);
	UFUNCTION() void ObjectChanged(int32 Id);
	UFUNCTION() void WaveChanged(int32 Current, int32 Total);
	UFUNCTION() void Evacuated(AHeroUnit* Hero);
	UFUNCTION() void UnitChanged(ADungeonUnit* Unit);
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Summary;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Status;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSubsystem> Battle;
};
