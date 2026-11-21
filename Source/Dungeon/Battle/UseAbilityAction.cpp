#include "Battle/UseAbilityAction.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Units/DungeonUnit.h"

EBattleActionResult UUseAbilityAction::CanExecute(const UBattleSubsystem& Battle) const
{
	const EBattleActionResult Check = Battle.ValidateHeroAction(Unit);
	if (Check != EBattleActionResult::Success) { return Check; }
	if (!Unit->GetAbilities().IsValidIndex(AbilityIndex))
	{
		return EBattleActionResult::InvalidAbility;
	}
	const FUnitAbilityState& State = Unit->GetAbilities()[AbilityIndex];
	if (!State.Ability.Definition) { return EBattleActionResult::InvalidAbility; }
	if (!State.IsReady())
	{
		return EBattleActionResult::OnCooldown;
	}

	FAbilityCast Cast;
	EAbilityCastFailure Failure;
	if (!FAbilityRules::MakeCast(Battle.MakeSimState(), Unit->UnitId, State.Ability, SelectedTile, Cast, Options, &Failure))
	{
		return Failure == EAbilityCastFailure::InvalidUseOptions ? EBattleActionResult::InvalidUseOptions : EBattleActionResult::InvalidTarget;
	}
	return EBattleActionResult::Success;
}

void UUseAbilityAction::Execute(UBattleSubsystem& Battle)
{
	FAbilityCast Cast;
	if (!FAbilityRules::MakeCast(Battle.MakeSimState(), Unit->UnitId, Unit->GetAbilities()[AbilityIndex].Ability, SelectedTile, Cast, Options))
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("UUseAbilityAction::Execute: MakeCast failed after a successful CanExecute."));
		return;
	}
	Battle.ExecuteAbilityInternal(Unit, AbilityIndex, Cast);
}
