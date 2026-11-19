#pragma once

#include "CoreMinimal.h"
#include "HeroRecord.generated.h"

class UUnitDefinition;

// Persistent identity and progression. Battle actors only carry a projection of this record.
USTRUCT(BlueprintType)
struct DUNGEON_API FHeroRecord
{
	GENERATED_BODY()
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FGuid HeroId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FText Name;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	TSoftObjectPtr<UUnitDefinition> Definition;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 Health = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 MaxHealth = 1;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 ExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 Level = 1;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 UnspentPoints = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 OpenAbilitySlots = 1;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	bool bPermanentlyDead = false;
};
