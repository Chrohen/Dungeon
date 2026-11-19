#pragma once

#include "CoreMinimal.h"

struct FHeroRecord;

// TD 6.4. No purchases yet: all earned points remain unspent.
struct DUNGEON_API FHeroProgressionRules
{
	static constexpr int64 MaxExperienceSixths = 56 * 6;
	static int32 LevelForExperience(int64 ExperienceSixths);
	static int64 NextLevelExperienceSixths(int32 Level);
	static void AddExperience(FHeroRecord& Hero, int64 AmountSixths);
	static bool IsValid(const FHeroRecord& Hero);
};
