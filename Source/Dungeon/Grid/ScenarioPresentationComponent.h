#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Battle/BattleTypes.h"
#include "ScenarioPresentationComponent.generated.h"

class AObjectiveObject;
class UBattleSubsystem;
class UWidgetComponent;
class AHeroUnit;

// Reconciles visual objects and markers from battle state, including restored saves.
UCLASS(ClassGroup = (Dungeon))
class DUNGEON_API UScenarioPresentationComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	UScenarioPresentationComponent();
	AObjectiveObject* FindObject(int32 Id) const;
	UFUNCTION() void Refresh();
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	UFUNCTION() void ObjectChanged(int32 Id);
	UFUNCTION() void PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase);
	UFUNCTION() void WaveChanged(int32 Current, int32 Total);
	UFUNCTION() void HeroEvacuated(AHeroUnit* Hero);
	void RefreshObjectLabels();
	void AddMarker(int32 Index, FIntPoint Tile, const FText& Text, FLinearColor Color);
	UPROPERTY(Transient) TMap<int32, TObjectPtr<AObjectiveObject>> Objects;
	UPROPERTY(Transient) TArray<TObjectPtr<UWidgetComponent>> Markers;
	UPROPERTY(Transient) TWeakObjectPtr<UBattleSubsystem> Battle;
};
