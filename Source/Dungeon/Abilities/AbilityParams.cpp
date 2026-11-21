#include "Abilities/AbilityParams.h"
#include "Data/AbilityDefinition.h"
#include "Progression/HeroProgressionConfig.h"

DEFINE_LOG_CATEGORY(LogDungeonAbilities);

bool FAbilityParams::ValidateUpgrade(const UAbilityDefinition* Def, const FAbilityUpgrade& Upgrade, FString& Error)
{
	Error.Reset();
	if (!IsValid(Def)) { Error = TEXT("Upgrade requires an ability definition."); return false; }
	for (const FAbilityParamValue& Change : Upgrade.Changes)
	{
		if (!Def->HasParam(Change.Key)) { Error = TEXT("Upgrade addresses an absent parameter."); return false; }
		if (Change.Key.Param == EAbilityParam::PushDistance && Def->Effects[Change.Key.EffectIndex].Type != EAbilityEffectType::Push)
		{ Error = TEXT("Push distance requires a push effect."); return false; }
		if (Change.Key.Param == EAbilityParam::EffectAmount)
		{
			const EAbilityEffectType Type = Def->Effects[Change.Key.EffectIndex].Type;
			if (Type != EAbilityEffectType::Damage && Type != EAbilityEffectType::Heal)
			{ Error = TEXT("Amount requires a damage or heal effect."); return false; }
		}
	}
	const FAbilityUpgradeTraits& T = Upgrade.Traits;
	const bool bPush = Def->Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::Push; });
	const bool bDamage = Def->Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::Damage; });
	const bool bDash = Def->Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::MoveSource && E.MoveMode == ESourceMoveMode::Dash; });
	if (T.WoundedDamageBonus < 0 || T.CollisionDamageBonus < 0
		|| ((T.bChoosePushDistance || T.bChoosePushDirection || T.bSafeAllyPull || T.CollisionDamageBonus > 0) && !bPush)
		|| ((T.bChooseDamageOrPush || T.bFollowUpOnKill || T.WoundedDamageBonus > 0) && !bDamage)
		|| (T.bChooseDashStop && !bDash) || (T.bChooseAreaSubset && Def->Area.Type == EAreaType::Tile)
		|| (T.bChooseDamageOrPush && (T.bChoosePushDirection || Def->Targeting.Shape != ETargetingShape::Cross || Def->Targeting.MinRange < 1)))
	{ Error = TEXT("Upgrade features are incompatible with the ability's effects, area or targeting."); return false; }
	return true;
}

bool FAbilityParams::ResolveLearned(const UHeroProgressionConfig& Catalog, const FLearnedAbilityRecord& Learned,
	FResolvedAbility& Out, FString& Error)
{
	Error.Reset();
	TArray<FString> Errors;
	if (!Catalog.ValidateConfiguration(Errors)) { Error = FString::Join(Errors, TEXT(" ")); return false; }
	const FHeroAbilityCatalogEntry* Entry = Catalog.FindAbility(Learned.AbilityId);
	if (!Entry) { Error = TEXT("Learned ability is absent from the class catalog."); return false; }
	TSet<FName> Seen;
	TArray<FAbilityUpgrade> Upgrades;
	for (FName Id : Learned.UpgradeIds)
	{
		const FHeroAcquisition* A = Catalog.FindAcquisition(Id);
		if (Id.IsNone() || Seen.Contains(Id) || !A || A->AbilityId != Learned.AbilityId
			|| (A->Kind != EHeroAcquisitionKind::AbilityUpgrade && A->Kind != EHeroAcquisitionKind::Specialization))
		{ Error = TEXT("Unknown, duplicate or incompatible learned upgrade ID."); return false; }
		Seen.Add(Id);
		FAbilityUpgrade& Upgrade = Upgrades.Add_GetRef(A->Upgrade); Upgrade.UpgradeId = Id;
	}
	Out = Resolve(Entry->Ability.Ability, Entry->Ability.Overrides, Entry->Ability.Level, Upgrades);
	return true;
}

int32* FAbilityParams::FindParam(FResolvedAbility& Ability, const FAbilityParamKey& Key)
{
	switch (Key.Param)
	{
	case EAbilityParam::Cooldown:
		return &Ability.Cooldown;
	case EAbilityParam::MinRange:
		return &Ability.Targeting.MinRange;
	case EAbilityParam::MaxRange:
		return &Ability.Targeting.MaxRange;
	case EAbilityParam::AreaSize:
		return &Ability.Area.Size;
	case EAbilityParam::EffectAmount:
		return Ability.Effects.IsValidIndex(Key.EffectIndex) ? &Ability.Effects[Key.EffectIndex].Amount : nullptr;
	case EAbilityParam::PushDistance:
		return Ability.Effects.IsValidIndex(Key.EffectIndex) ? &Ability.Effects[Key.EffectIndex].PushDistance : nullptr;
	case EAbilityParam::StatusDuration:
		return Ability.Effects.IsValidIndex(Key.EffectIndex) ? &Ability.Effects[Key.EffectIndex].Duration : nullptr;
	}
	return nullptr;
}

FResolvedAbility FAbilityParams::Resolve(const UAbilityDefinition* Def, const TArray<FAbilityParamValue>& Overrides, int32 Level,
	const TArray<FAbilityUpgrade>& Upgrades)
{
	FResolvedAbility Result;
	if (Def == nullptr)
	{
		UE_LOG(LogDungeonAbilities, Warning, TEXT("Resolve: ability definition is null."));
		return Result;
	}

	// 1) значения способности
	Result.Definition = const_cast<UAbilityDefinition*>(Def);
	Result.Targeting = Def->Targeting;
	Result.Area = Def->Area;
	Result.Effects = Def->Effects;
	Result.Cooldown = Def->Cooldown;

	// Ключ, которого нет у способности, пропускается
	auto FindKnownParam = [&](const FAbilityParamKey& Key, const TCHAR* Source) -> int32*
	{
		int32* Param = Def->HasParam(Key) ? FindParam(Result, Key) : nullptr;
		if (Param == nullptr)
		{
			UE_LOG(LogDungeonAbilities, Warning, TEXT("Resolve: %s of %s has unknown parameter %s (EffectIndex %d), skipped."),
				Source, *Def->GetName(), *UEnum::GetValueAsString(Key.Param), Key.EffectIndex);
		}
		return Param;
	};

	// 2) переопределения юнита заменяют значения
	for (const FAbilityParamValue& Override : Overrides)
	{
		if (int32* Param = FindKnownParam(Override.Key, TEXT("override")))
		{
			*Param = Override.Value;
		}
	}

	// 3) изменения уровней 2..Level прибавляются по порядку
	const int32 ClampedLevel = FMath::Clamp(Level, 1, Def->GetMaxLevel());
	for (int32 LevelNumber = 2; LevelNumber <= ClampedLevel; ++LevelNumber)
	{
		for (const FAbilityParamValue& Change : Def->Levels[LevelNumber - 2].Changes)
		{
			if (int32* Param = FindKnownParam(Change.Key, TEXT("level change")))
			{
				*Param += Change.Value;
			}
		}
	}

	TArray<FAbilityUpgrade> Ordered = Upgrades;
	Ordered.Sort([](const FAbilityUpgrade& A, const FAbilityUpgrade& B) { return A.UpgradeId.LexicalLess(B.UpgradeId); });
	TSet<FName> Applied;
	for (const FAbilityUpgrade& Upgrade : Ordered)
	{
		if (Upgrade.UpgradeId.IsNone() || Applied.Contains(Upgrade.UpgradeId)) { continue; }
		Applied.Add(Upgrade.UpgradeId);
		Result.Traits.bChoosePushDistance |= Upgrade.Traits.bChoosePushDistance;
		Result.Traits.bChoosePushDirection |= Upgrade.Traits.bChoosePushDirection;
		Result.Traits.bChooseDamageOrPush |= Upgrade.Traits.bChooseDamageOrPush;
		Result.Traits.bChooseAreaSubset |= Upgrade.Traits.bChooseAreaSubset;
		Result.Traits.bChooseDashStop |= Upgrade.Traits.bChooseDashStop;
		Result.Traits.bSafeAllyPull |= Upgrade.Traits.bSafeAllyPull;
		Result.Traits.bFollowUpOnKill |= Upgrade.Traits.bFollowUpOnKill;
		Result.Traits.WoundedDamageBonus += Upgrade.Traits.WoundedDamageBonus;
		Result.Traits.CollisionDamageBonus += Upgrade.Traits.CollisionDamageBonus;
		for (const FAbilityParamValue& Change : Upgrade.Changes)
		{ if (int32* Param = FindKnownParam(Change.Key, TEXT("acquired upgrade"))) { *Param += Change.Value; } }
	}

	Result.Targeting.MinRange = FMath::Max(Result.Targeting.MinRange, 0);
	Result.Targeting.MaxRange = FMath::Max(Result.Targeting.MaxRange, Result.Targeting.MinRange);
	Result.Cooldown = FMath::Max(Result.Cooldown, 0);
	Result.Area.Size = FMath::Max(Result.Area.Size, 0);
	for (FAbilityEffect& Effect : Result.Effects)
	{
		Effect.Amount = FMath::Max(Effect.Amount, 0);
		Effect.PushDistance = FMath::Max(Effect.PushDistance, 0);
	}
	return Result;
}
