#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleTypes.h"
#include "UnitTooltipWidget.generated.h"

class ADungeonUnit;
class AMonsterUnit;
class UBattleSubsystem;
class UHealthPipsWidget;
class UTextBlock;

// World hover source for the shared viewport tooltip.
UCLASS(Abstract)
class DUNGEON_API UUnitTooltipWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// Показывает подсказку юнита, nullptr (или погибший юнит) скрывает её (Collapsed)
	void SetUnit(ADungeonUnit* InUnit);
	void SetObject(int32 Id);

	// Имя, деления и намерение по текущему состоянию юнита
	void Refresh();

	ADungeonUnit* GetUnit() const;

	// Наибольшее TileDamage намерения (решение 12): для удара по клетке это урон удара, для способности
	// по площади - урон по центру. 0, если урона нет
	static int32 GetIntentDamage(const FIntentView& View);

	// «<способность>, урон N, порядок K» или «Нет намерения», если у монстра нет намерения среди Views
	static FText MakeIntentText(const AMonsterUnit& Monster, const TArray<FIntentView>& Views);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<class UImage> Portrait;

	UFUNCTION()
	void OnUnitChanged(ADungeonUnit* Unit);

	UFUNCTION()
	void OnIntentsChanged();

	UFUNCTION()
	void OnObjectChanged(int32 Id);

	UPROPERTY(Transient) TObjectPtr<UWidget> UnitDetails;
	int32 ObjectId = INDEX_NONE;
	FString Forecast(FBattleTargetRef Target, FIntPoint Tile) const;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHealthPipsWidget> Pips;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> HealthText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> IntentText;

	UPROPERTY(Transient)
	TWeakObjectPtr<ADungeonUnit> Unit;

	UPROPERTY(Transient)
	TWeakObjectPtr<UBattleSubsystem> BoundBattle;
};
