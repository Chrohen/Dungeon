#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Battle/BattleState.h"
#include "Grid/GridModel.h"
#include "FloorDefinition.generated.h"

class UBattlefieldConfig;
class UScenarioDefinition;

UENUM(BlueprintType)
enum class EDungeonDataProfile : uint8
{
	LegacyClearance,
	ScenarioPrototype,
	TargetProgression
};

USTRUCT(BlueprintType)
struct FObjectiveObjectDefinition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ObjectId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EObjectiveObjectType Type = EObjectiveObjectType::Seal;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Position = FIntPoint::ZeroValue;
	// Zero for seals/caches, positive for mechanisms/sources.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MaxHealth = 0;

	FObjectiveObjectState MakeInitialState() const;
};

UCLASS(BlueprintType)
class DUNGEON_API UFloorDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EDungeonDataProfile Profile = EDungeonDataProfile::ScenarioPrototype;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bRequirePreparationConfirmation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UBattlefieldConfig> Battlefield = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UScenarioDefinition> Scenario = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FObjectiveObjectDefinition> Objects;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FIntPoint> EntranceTiles;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FIntPoint> ExitTiles;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 MainRewardGold = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FWaveDefinition> Waves;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FCacheGenerationConfig CacheConfig;

	// Runtime and editor use the same placement/reachability checks.
	bool ValidateConfiguration(TArray<FString>& Errors) const;
	// Atomic: outputs remain unchanged on invalid data. Creates no unit actors.
	bool BuildInitialState(FGridModel& OutGrid, FBattleState& OutState, TArray<FString>& Errors) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
