#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "Battle/BattleTypes.h"
#include "Expedition/FloorResult.h"
#include "Objectives/ObjectiveTypes.h"
#include "DungeonBattleAudioSubsystem.generated.h"

class UBattleSubsystem;
class ADungeonUnit;
class AHeroUnit;
class UAbilityDefinition;
class UMonsterDefinition;

// Converts committed battle events into audio requests. It does not change rules.
UCLASS(Config = Game, DefaultConfig)
class DUNGEON_API UDungeonBattleAudioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Legacy abilities and monster types use this shared presentation table.
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TArray<TSoftObjectPtr<UAbilityDefinition>> MagicAbilities;
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TArray<TSoftObjectPtr<UMonsterDefinition>> UndeadTypes;
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TArray<TSoftObjectPtr<UAbilityDefinition>> MetalContactAbilities;

	// These requests remain observable in headless tests without an audio device.
	DECLARE_MULTICAST_DELEGATE_OneParam(FSoundRequested, EDungeonSound);
	FSoundRequested OnSoundRequested;
	DECLARE_MULTICAST_DELEGATE_OneParam(FSceneRequested, EDungeonAudioScene);
	FSceneRequested OnSceneRequested;
	EDungeonAudioScene GetScene() const { return Scene; }

private:
	UPROPERTY(Transient)
	TObjectPtr<UBattleSubsystem> Battle;
	TMap<int32, FObjectiveObjectState> KnownObjects;
	TSet<int32> AnnouncedSpawns;
	TMap<int32, int32> PreparedMagicTurns;
	bool bExitOpen = false;
	bool bWaveHasArrival = false;
	bool bMetalContact = false;
	EDungeonAudioScene Scene = EDungeonAudioScene::Silent;

	void Play(EDungeonSound Sound);
	void SetScene(EDungeonAudioScene InScene);
	void SyncScene();
	bool CanPlay() const;
	bool IsMagic(const ADungeonUnit* Unit, int32 AbilityIndex) const;
	bool UsesMetalContact(const ADungeonUnit* Unit, int32 AbilityIndex) const;
	void HandleWalked(ADungeonUnit* Unit);
	void HandleAbilityStarted(ADungeonUnit* Unit, int32 AbilityIndex);
	void HandleUnitDamaged(ADungeonUnit* Unit, int32 Amount, bool bCollision);
	void HandleObjectDamaged(int32 ObjectId, int32 Amount);

	UFUNCTION() void HandleBattleStarted();
	UFUNCTION() void HandleTransition(EFloorTransitionRequest Destination);
	UFUNCTION() void HandlePhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase);
	UFUNCTION() void HandleUnitSpawned(ADungeonUnit* Unit);
	UFUNCTION() void HandleWaveChanged(int32 CurrentWave, int32 TotalWaves);
	UFUNCTION() void HandleUnitDied(ADungeonUnit* Unit, ADungeonUnit* Killer);
	UFUNCTION() void HandleObjectChanged(int32 ObjectId);
	UFUNCTION() void HandleScenarioChanged();
	UFUNCTION() void HandleSpawnQueueChanged();
	UFUNCTION() void HandleIntentsChanged();
	UFUNCTION() void HandleHeroEvacuated(AHeroUnit* Hero);
	UFUNCTION() void HandleAbilityUsed(ADungeonUnit* Unit, int32 AbilityIndex, FIntPoint TargetPoint);
};
