#pragma once
#include "CoreMinimal.h"
#include "Expedition/ExpeditionState.h"

struct DUNGEON_API FTownRules
{
	static int32 LivingCount(const FExpeditionSaveState& State)
	{
		int32 Count = 0;
		for (const FHeroRecord& H : State.Heroes) { if (!H.bPermanentlyDead && H.Health > 0) { ++Count; } }
		return Count;
	}
	static int32 HirePrice(const FExpeditionSaveState& State) { return LivingCount(State) < 3 ? 0 : 100; }
	static bool ValidateSelection(const FExpeditionSaveState& State, const TArray<FGuid>& Ids)
	{
		// Empty town selection is valid while assembling; departure checks it separately.
		if (Ids.Num() > 3) { return false; }
		TSet<FGuid> Seen;
		for (const FGuid& Id : Ids)
		{
			const FHeroRecord* H = State.Heroes.FindByPredicate([&](const FHeroRecord& Hero) { return Hero.HeroId == Id; });
			if (H == nullptr || H->bPermanentlyDead || H->Health <= 0 || Seen.Contains(Id)) { return false; }
			Seen.Add(Id);
		}
		return true;
	}
};
