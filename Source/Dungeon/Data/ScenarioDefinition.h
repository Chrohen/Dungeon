#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Objectives/ObjectiveTypes.h"
#include "ScenarioDefinition.generated.h"

UCLASS(BlueprintType)
class DUNGEON_API UScenarioDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EScenarioType Type = EScenarioType::OpenPassage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText MainObjective;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<int32> SealIds;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 ProtectedObjectId = INDEX_NONE;
	// Stable SpawnId in the floor schedule, resolved to UnitId when spawned.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 GuardianSpawnId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 PassageIntentPhases = 2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 ProtectionIntentPhases = 5;

	bool ValidateConfiguration(TArray<FString>& Errors) const;
	FScenarioState MakeInitialState() const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
