#pragma once

#include "CoreMinimal.h"
#include "Abilities/AbilityTypes.h"

struct FHeroRecord;

struct DUNGEON_API FHeroRespecPreview
{
	int32 ReturnedPoints = 0;
	int32 ResultingUnspentPoints = 0;
	int64 Price = 0;
};

// Pure rules; the subsystem supplies phase and transaction boundaries.
struct DUNGEON_API FHeroProgressionRules
{
	static constexpr int64 MaxExperienceSixths = 56 * 6;
	static int32 LevelForExperience(int64 ExperienceSixths);
	static int64 NextLevelExperienceSixths(int32 Level);
	static void AddExperience(FHeroRecord& Hero, int64 AmountSixths);
	static void Initialize(FHeroRecord& Hero);
	static bool Purchase(FHeroRecord& Hero, FName AcquisitionId, FString& Error);
	static constexpr const TCHAR* LockedSlotReason = TEXT("Слот закрыт до уровня 3");
	static bool SetLoadout(FHeroRecord& Hero, const TArray<FName>& Slots, FString& Error);
	static bool PreviewRespec(const FHeroRecord& Hero, FHeroRespecPreview& Out, FString& Error);
	static bool Respec(FHeroRecord& Hero, int64& TownGold, FString& Error);
	static TArray<FUnitAbilityState> BuildLoadout(const FHeroRecord& Hero);
	static bool IsValid(const FHeroRecord& Hero);
};
