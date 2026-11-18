#include "Battle/EvacuateAction.h"
#include "Battle/BattleSubsystem.h"

EBattleActionResult UEvacuateAction::CanExecute(const UBattleSubsystem& Battle) const
{
	return Battle.CanEvacuate(Unit, Direction, bConfirmDirection, Confirmation);
}

void UEvacuateAction::Execute(UBattleSubsystem& Battle)
{
	Battle.EvacuateInternal(Unit, Direction);
}
