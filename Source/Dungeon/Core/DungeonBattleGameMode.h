#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "DungeonBattleGameMode.generated.h"

class ADungeonGridActor;
class UBattlefieldConfig;
class UFloorDefinition;

// Точка входа боевого уровня: строит сетку, ставит камеру и запускает бой
UCLASS(Blueprintable)
class DUNGEON_API ADungeonBattleGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADungeonBattleGameMode();

	virtual void StartPlay() override;

	// DA_Battlefield_Default
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle")
	TObjectPtr<UBattlefieldConfig> BattlefieldConfig;
	// Optional scenario floor; unset retains the legacy battle for debugging.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle")
	TObjectPtr<UFloorDefinition> FloorDefinition;

	// BP_DungeonGridActor
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle")
	TSubclassOf<ADungeonGridActor> GridActorClass;

	// Созданный в StartPlay актёр сетки
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Battle")
	TObjectPtr<ADungeonGridActor> GridActor;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Save")
	bool bAutoSaveEnabled = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Save")
	bool bResumeSavedBattle = true;

	// PIE uses a separate slot. Editor sessions cannot replace the game save.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Save")
	FString SaveSlotName = TEXT("Dungeon_Autosave");

	UFUNCTION(BlueprintCallable, Category = "Save")
	bool LoadSavedBattle();

	// Menu and battle worlds must use the same slot policy.
	static FString ResolveSaveSlot(const UWorld* World, const FString& BaseSlot);

	// Explicit legacy/debug restart. Scenario floors reject this operation.
	UFUNCTION(BlueprintCallable, Category = "Battle")
	void RestartBattle();

private:
	FString GetSaveSlot() const;
	void CenterCamera() const;
};
