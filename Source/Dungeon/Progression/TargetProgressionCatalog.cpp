#include "Progression/HeroProgressionConfig.h"
#include "Data/AbilityDefinition.h"

bool UHeroProgressionConfig::ConfigureTargetCatalog(FName InClassId)
{
	if (InClassId != TEXT("Knight") && InClassId != TEXT("Rogue") && InClassId != TEXT("Mage")) { return false; }
	ClassId = InClassId; Abilities.Reset(); Acquisitions.Reset();
	auto Ability = [&](const TCHAR* Id, const TCHAR* Name, int32 Range, int32 Cooldown, ETargetRequirement Requirement)
	{
		UAbilityDefinition* Def = NewObject<UAbilityDefinition>(this, FName(Id), RF_Public | RF_Transactional);
		Def->DisplayName = FText::FromString(Name);
		Def->Targeting.Shape = ETargetingShape::Cross; Def->Targeting.MinRange = 1; Def->Targeting.MaxRange = Range;
		Def->Targeting.Requirement = Requirement; Def->Cooldown = Cooldown;
		FHeroAbilityCatalogEntry& Entry = Abilities.AddDefaulted_GetRef(); Entry.AbilityId = Id; Entry.Ability.Ability = Def;
		return Def;
	};
	auto Damage = [](int32 Amount, ETargetFilter Filter = ETargetFilter::Enemies, EAreaPart Part = EAreaPart::All)
	{
		FAbilityEffect E; E.Type = EAbilityEffectType::Damage; E.Amount = Amount; E.Filter = Filter; E.AreaPart = Part; return E;
	};
	auto Push = [](EPushDirection Direction)
	{
		FAbilityEffect E; E.Type = EAbilityEffectType::Push; E.PushDistance = 1; E.PushDirection = Direction; return E;
	};
	auto Change = [](EAbilityParam Param, int32 Value, int32 Index = INDEX_NONE)
	{
		FAbilityParamValue C; C.Key.Param = Param; C.Key.EffectIndex = Index; C.Value = Value; return C;
	};
	auto Direction = [&](const TCHAR* DirectionId, const TCHAR* NewAbility, const TCHAR* NewName)
	{
		for (int32 Step = 1; Step <= 4; ++Step)
		{
			FHeroAcquisition& A = Acquisitions.AddDefaulted_GetRef();
			A.DirectionId = DirectionId; A.Step = Step;
			A.AcquisitionId = FName(*FString::Printf(TEXT("%s.%d"), DirectionId, Step));
			A.DisplayName = FText::FromString(FString::Printf(TEXT("%s: %d"), NewName, Step));
			A.Kind = Step == 1 ? EHeroAcquisitionKind::LearnAbility : (Step == 4 ? EHeroAcquisitionKind::Specialization : EHeroAcquisitionKind::AbilityUpgrade);
			A.AbilityId = Step == 2 ? StartingAbilityId : FName(NewAbility);
		}
	};
	auto Step = [&](const TCHAR* DirectionId, int32 Number) -> FHeroAcquisition&
	{ return *Acquisitions.FindByPredicate([&](const FHeroAcquisition& A) { return A.DirectionId == DirectionId && A.Step == Number; }); };
	if (ClassId == TEXT("Knight"))
	{
		StartingAbilityId = TEXT("ShieldBash");
		UAbilityDefinition* Shield = Ability(TEXT("ShieldBash"), TEXT("Удар щитом"), 1, 0, ETargetRequirement::Enemy);
		FAbilityEffect ShieldPush = Push(EPushDirection::AwayFromSource); ShieldPush.Filter = ETargetFilter::Enemies;
		Shield->Effects = {Damage(1), ShieldPush};
		UAbilityDefinition* Sweep = Ability(TEXT("ForceSweep"), TEXT("Силовой взмах"), 1, 1, ETargetRequirement::AnyTile);
		Sweep->Area.Type = EAreaType::CrossLine; Sweep->Area.Size = 1; Sweep->Effects = {Push(EPushDirection::AbilityDirection)};
		UAbilityDefinition* Heavy = Ability(TEXT("HeavyStrike"), TEXT("Тяжёлый удар"), 1, 1, ETargetRequirement::Enemy); Heavy->Effects = {Damage(2)};
		Direction(TEXT("Knight.Warden"), TEXT("ForceSweep"), TEXT("Страж прохода"));
		Direction(TEXT("Knight.Crusher"), TEXT("HeavyStrike"), TEXT("Сокрушитель"));
		Step(TEXT("Knight.Warden"), 2).Upgrade.Traits.bChoosePushDistance = true;
		Step(TEXT("Knight.Warden"), 3).Upgrade.Traits.bChooseAreaSubset = true;
		Step(TEXT("Knight.Warden"), 4).Upgrade.Changes = {Change(EAbilityParam::Cooldown, -1)};
		Step(TEXT("Knight.Crusher"), 2).Upgrade.Changes = {Change(EAbilityParam::EffectAmount, 1, 0)};
		Step(TEXT("Knight.Crusher"), 3).Upgrade.Changes = {Change(EAbilityParam::EffectAmount, 1, 0)};
		Step(TEXT("Knight.Crusher"), 4).AbilityId = StartingAbilityId;
		Step(TEXT("Knight.Crusher"), 4).Upgrade.Traits.CollisionDamageBonus = 1;
	}
	else if (ClassId == TEXT("Rogue"))
	{
		StartingAbilityId = TEXT("Lunge");
		UAbilityDefinition* Lunge = Ability(TEXT("Lunge"), TEXT("Выпад"), 3, 0, ETargetRequirement::Enemy);
		Lunge->Area.Type = EAreaType::Path;
		FAbilityEffect Move; Move.Type = EAbilityEffectType::MoveSource; Move.MoveMode = ESourceMoveMode::Dash;
		Lunge->Effects = {Move, Damage(1)};
		UAbilityDefinition* Hook = Ability(TEXT("Hook"), TEXT("Крюк"), 3, 0, ETargetRequirement::Unit);
		Hook->Targeting.Trajectory = ETrajectory::Projectile; Hook->Effects = {Push(EPushDirection::TowardSource)};
		UAbilityDefinition* Precise = Ability(TEXT("PreciseStrike"), TEXT("Точный удар"), 1, 1, ETargetRequirement::Enemy); Precise->Effects = {Damage(2)};
		Direction(TEXT("Rogue.Trickster"), TEXT("Hook"), TEXT("Ловкач"));
		Direction(TEXT("Rogue.Duelist"), TEXT("PreciseStrike"), TEXT("Дуэлянт"));
		Step(TEXT("Rogue.Trickster"), 2).Upgrade.Changes = {Change(EAbilityParam::MaxRange, 1)};
		Step(TEXT("Rogue.Trickster"), 3).Upgrade.Traits.bChoosePushDistance = true;
		Step(TEXT("Rogue.Trickster"), 3).Upgrade.Traits.bSafeAllyPull = true;
		Step(TEXT("Rogue.Trickster"), 4).AbilityId = StartingAbilityId;
		Step(TEXT("Rogue.Trickster"), 4).Upgrade.Traits.bChooseDashStop = true;
		Step(TEXT("Rogue.Duelist"), 2).Upgrade.Traits.WoundedDamageBonus = 1;
		Step(TEXT("Rogue.Duelist"), 3).Upgrade.Traits.WoundedDamageBonus = 1;
		Step(TEXT("Rogue.Duelist"), 4).Upgrade.Traits.bFollowUpOnKill = true;
	}
	else
	{
		StartingAbilityId = TEXT("MagicProjectile");
		UAbilityDefinition* Projectile = Ability(TEXT("MagicProjectile"), TEXT("Магический снаряд"), 4, 0, ETargetRequirement::AnyTile);
		Projectile->Targeting.Trajectory = ETrajectory::Projectile; Projectile->Effects = {Damage(1, ETargetFilter::AllUnits)};
		UAbilityDefinition* Impulse = Ability(TEXT("Impulse"), TEXT("Импульс"), 3, 1, ETargetRequirement::Unit);
		Impulse->Targeting.Trajectory = ETrajectory::ClearLine; Impulse->Effects = {Push(EPushDirection::AwayFromSource)};
		UAbilityDefinition* Fireball = Ability(TEXT("Fireball"), TEXT("Огненный шар"), 8, 1, ETargetRequirement::AnyTile);
		Fireball->Targeting.Trajectory = ETrajectory::Projectile; Fireball->Area.Type = EAreaType::Diamond; Fireball->Area.Size = 1;
		Fireball->Effects = {Damage(2, ETargetFilter::UnitsAndDestructibleObjects, EAreaPart::Center), Damage(1, ETargetFilter::UnitsAndDestructibleObjects, EAreaPart::Edge)};
		Direction(TEXT("Mage.Kinetic"), TEXT("Impulse"), TEXT("Кинетик"));
		Direction(TEXT("Mage.Pyromancer"), TEXT("Fireball"), TEXT("Пиромант"));
		Step(TEXT("Mage.Kinetic"), 2).Upgrade.Traits.bChooseDamageOrPush = true;
		Step(TEXT("Mage.Kinetic"), 3).Upgrade.Traits.bChoosePushDirection = true;
		Step(TEXT("Mage.Kinetic"), 4).Upgrade.Traits.bChoosePushDistance = true;
		Step(TEXT("Mage.Pyromancer"), 2).Upgrade.Changes = {Change(EAbilityParam::EffectAmount, 1, 0)};
		Step(TEXT("Mage.Pyromancer"), 3).Upgrade.Changes = {Change(EAbilityParam::EffectAmount, 1, 0)};
		Step(TEXT("Mage.Pyromancer"), 4).Upgrade.Changes = {Change(EAbilityParam::EffectAmount, 1, 1)};
	}
	FHeroAcquisition& Health = Acquisitions.AddDefaulted_GetRef();
	Health.AcquisitionId = TEXT("Stat.Health"); Health.DisplayName = FText::FromString(TEXT("Здоровье +1")); Health.Kind = EHeroAcquisitionKind::Health;
	FHeroAcquisition& Movement = Acquisitions.AddDefaulted_GetRef();
	Movement.AcquisitionId = TEXT("Stat.Movement"); Movement.DisplayName = FText::FromString(TEXT("Перемещение +1")); Movement.Kind = EHeroAcquisitionKind::Movement;
	return true;
}
