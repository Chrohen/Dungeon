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
	static FText MakeSummary(const UBattleSubsystem& Battle);
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	static void BuildSummary(const UBattleSubsystem& Battle, TArray<FString>& Lines, TArray<FString>& Details);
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
