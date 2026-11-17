#include "Battle/InteractAction.h"
#include "Battle/BattleSubsystem.h"

EBattleActionResult UInteractAction::CanExecute(const UBattleSubsystem& Battle) const
{
	return Battle.CanInteract(Unit, ObjectId);
}

void UInteractAction::Execute(UBattleSubsystem& Battle)
{
	Battle.InteractInternal(Unit, ObjectId);
}
