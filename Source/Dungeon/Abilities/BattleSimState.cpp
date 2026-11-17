#include "Abilities/BattleSimState.h"

FSimUnit* FBattleSimState::FindUnit(int32 UnitId)
{
	return Units.FindByPredicate([UnitId](const FSimUnit& Unit) { return Unit.UnitId == UnitId; });
}

const FSimUnit* FBattleSimState::FindUnit(int32 UnitId) const
{
	return Units.FindByPredicate([UnitId](const FSimUnit& Unit) { return Unit.UnitId == UnitId; });
}

FSimUnit* FBattleSimState::FindUnitAt(FIntPoint Tile)
{
	const FGridOccupant* Occupant = Grid.GetOccupant(Tile);
	if (Occupant == nullptr)
	{
		return nullptr;
	}
	FSimUnit* Unit = FindUnit(Occupant->UnitId);
	return Unit != nullptr && Unit->IsOnField() ? Unit : nullptr;
}

const FSimUnit* FBattleSimState::FindUnitAt(FIntPoint Tile) const
{
	return const_cast<FBattleSimState*>(this)->FindUnitAt(Tile);
}

bool FBattleSimState::MoveUnit(int32 UnitId, FIntPoint To)
{
	FSimUnit* Unit = FindUnit(UnitId);
	if (Unit == nullptr || !Unit->IsOnField() || !Grid.MoveUnit(Unit->Position, To))
	{
		return false;
	}
	Unit->Position = To;
	return true;
}

void FBattleSimState::KillUnit(int32 UnitId)
{
	FSimUnit* Unit = FindUnit(UnitId);
	if (Unit == nullptr)
	{
		return;
	}
	if (Unit->bAlive)
	{
		Grid.RemoveUnit(Unit->Position);
	}
	Unit->bAlive = false;
	Unit->Intent.bActive = false;
}

void FBattleSimState::ApplyDamage(int32 UnitId, int32 Amount, int32& OutLost)
{
	OutLost = 0;
	FSimUnit* Unit = FindUnit(UnitId);
	if (Unit == nullptr || !Unit->IsOnField())
	{
		return;
	}
	OutLost = FMath::Clamp(Amount, 0, Unit->Health);
	Unit->Health -= OutLost;
}

void FBattleSimState::ApplyHeal(int32 UnitId, int32 Amount, int32& OutGained)
{
	OutGained = 0;
	FSimUnit* Unit = FindUnit(UnitId);
	if (Unit == nullptr || !Unit->IsOnField())
	{
		return;
	}
	OutGained = FMath::Clamp(Amount, 0, FMath::Max(Unit->MaxHealth - Unit->Health, 0));
	Unit->Health += OutGained;
}

FObjectiveObjectState* FBattleSimState::FindObject(int32 ObjectId)
{
	return Objects.FindByPredicate([ObjectId](const FObjectiveObjectState& Object) { return Object.ObjectId == ObjectId; });
}

const FObjectiveObjectState* FBattleSimState::FindObject(int32 ObjectId) const
{
	return const_cast<FBattleSimState*>(this)->FindObject(ObjectId);
}

FObjectiveObjectState* FBattleSimState::FindObjectAt(FIntPoint Tile)
{
	const FGridObjectOccupant* Occupant = Grid.GetObjectOccupant(Tile);
	FObjectiveObjectState* Object = Occupant != nullptr ? FindObject(Occupant->ObjectId) : nullptr;
	return Object != nullptr && !Object->bDestroyed ? Object : nullptr;
}

const FObjectiveObjectState* FBattleSimState::FindObjectAt(FIntPoint Tile) const
{
	return const_cast<FBattleSimState*>(this)->FindObjectAt(Tile);
}

void FBattleSimState::DestroyObject(int32 ObjectId)
{
	FObjectiveObjectState* Object = FindObject(ObjectId);
	if (Object == nullptr || Object->bDestroyed || !Object->IsDestructible()) { return; }
	Object->Health = 0;
	Object->bDestroyed = true;
	Object->bDamageable = false;
	Grid.RemoveObject(Object->Position);
}

void FBattleSimState::ApplyDamage(FBattleTargetRef Target, int32 Amount, int32& OutLost)
{
	if (Target.Kind == EBattleTargetKind::Unit)
	{
		ApplyDamage(Target.Id, Amount, OutLost);
		return;
	}
	OutLost = 0;
	FObjectiveObjectState* Object = FindObject(Target.Id);
	if (Object == nullptr || Object->bDestroyed || !Object->IsDestructible() || !Object->bDamageable) { return; }
	OutLost = FMath::Clamp(Amount, 0, FMath::Max(Object->Health, 0));
	Object->Health -= OutLost;
}
