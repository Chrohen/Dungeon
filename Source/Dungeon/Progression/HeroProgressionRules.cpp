#include "Progression/HeroProgressionRules.h"
#include "Expedition/HeroRecord.h"

namespace { constexpr int32 Thresholds[] = {0, 4, 9, 14, 20, 30, 42, 56}; }

int32 FHeroProgressionRules::LevelForExperience(int64 ExperienceSixths)
{
	int32 Level = 1;
	while (Level < UE_ARRAY_COUNT(Thresholds) && ExperienceSixths >= int64(Thresholds[Level]) * 6) { ++Level; }
	return Level;
}

int64 FHeroProgressionRules::NextLevelExperienceSixths(int32 Level)
{
	return int64(Thresholds[FMath::Clamp(Level, 1, 7)]) * 6;
}

void FHeroProgressionRules::AddExperience(FHeroRecord& Hero, int64 AmountSixths)
{
	if (Hero.bPermanentlyDead || AmountSixths <= 0) { return; }
	const int64 Available = MaxExperienceSixths - Hero.ExperienceSixths;
	Hero.ExperienceSixths += FMath::Min(AmountSixths, Available);
	const int32 NewLevel = LevelForExperience(Hero.ExperienceSixths);
	Hero.UnspentPoints += NewLevel - Hero.Level;
	Hero.Level = NewLevel;
	Hero.OpenAbilitySlots = Hero.Level >= 3 ? 2 : 1;
}

bool FHeroProgressionRules::IsValid(const FHeroRecord& Hero)
{
	return Hero.HeroId.IsValid() && !Hero.Definition.IsNull() && Hero.MaxHealth > 0
		&& Hero.Health >= 0 && Hero.Health <= Hero.MaxHealth && Hero.bPermanentlyDead == (Hero.Health == 0)
		&& Hero.ExperienceSixths >= 0 && Hero.ExperienceSixths <= MaxExperienceSixths
		&& Hero.Level == LevelForExperience(Hero.ExperienceSixths) && Hero.UnspentPoints == Hero.Level - 1
		&& Hero.OpenAbilitySlots == (Hero.Level >= 3 ? 2 : 1);
}
