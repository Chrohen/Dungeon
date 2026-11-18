#include "Battle/BattleSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "Units/HeroUnit.h"

bool UBattleSubsystem::IsUnitOnField(const ADungeonUnit* Unit) const
{
	if (!IsValid(Unit) || !Unit->IsOnField() || FindUnitById(Unit->UnitId) != Unit || Grid == nullptr) { return false; }
	const FGridOccupant* Occupant = Grid->GetModel().GetOccupant(Unit->GridPosition);
	return Occupant != nullptr && Occupant->UnitId == Unit->UnitId;
}

EBattleActionResult UBattleSubsystem::ValidateHeroAction(const ADungeonUnit* Unit) const
{
	if (!IsPlayerTurn() || IsBattleOver() || Grid == nullptr) { return EBattleActionResult::InvalidPhase; }
	if (!IsValid(Unit) || !Unit->IsAlive() || FindUnitById(Unit->UnitId) != Unit) { return EBattleActionResult::InvalidUnit; }
	if (Unit->Team != EUnitTeam::Hero) { return EBattleActionResult::NotPlayerUnit; }
	if (!IsUnitOnField(Unit)) { return EBattleActionResult::InvalidPresence; }
	return Unit->CanAct() ? EBattleActionResult::Success : EBattleActionResult::AlreadyActed;
}

EEvacuationDirection UBattleSubsystem::GetEvacuationDirectionAt(FIntPoint Tile) const
{
	if (Evacuation.EntranceTiles.Contains(Tile)) { return EEvacuationDirection::Entrance; }
	if (Evacuation.ExitTiles.Contains(Tile)) { return EEvacuationDirection::Forward; }
	return EEvacuationDirection::None;
}

EBattleActionResult UBattleSubsystem::BuildEvacuationConfirmation(const ADungeonUnit* Unit, EEvacuationDirection Direction, FEvacuationConfirmation& Out) const
{
	Out = FEvacuationConfirmation();
	const EBattleActionResult Check = ValidateHeroAction(Unit);
	if (Check != EBattleActionResult::Success) { return Check; }
	if (!bObjectivesInitialized) { return EBattleActionResult::InvalidPhase; }
	if ((Direction != EEvacuationDirection::Entrance && Direction != EEvacuationDirection::Forward)
		|| (Evacuation.Direction != EEvacuationDirection::None && Evacuation.Direction != Direction))
	{
		return EBattleActionResult::InvalidEvacuationDirection;
	}
	if (GetEvacuationDirectionAt(Unit->GridPosition) != Direction
		|| (Direction == EEvacuationDirection::Forward && (!Scenario.bForwardExitOpen || Scenario.State != EObjectiveState::Completed)))
	{
		return EBattleActionResult::InvalidEvacuationZone;
	}
	const AHeroUnit* Hero = Cast<AHeroUnit>(Unit);
	if (Hero == nullptr || !Hero->HeroId.IsValid()) { return EBattleActionResult::InvalidUnit; }
	Out.FloorInstanceId = FloorInstanceId;
	Out.HeroId = Hero->HeroId;
	Out.Direction = Direction;
	Out.Round = TurnNumber;
	Out.Tile = Hero->GridPosition;
	Out.bRetainsMainReward = Direction == EEvacuationDirection::Forward;
	for (const AHeroUnit* Other : GetHeroes())
	{
		if (Other != Hero && IsUnitOnField(Other)) { Out.RemainingHeroIds.Add(Other->HeroId); }
	}
	return EBattleActionResult::Success;
}

EBattleActionResult UBattleSubsystem::CanEvacuate(const ADungeonUnit* Unit, EEvacuationDirection Direction, bool bConfirmed, const FEvacuationConfirmation& Confirmation) const
{
	FEvacuationConfirmation Current;
	const EBattleActionResult Check = BuildEvacuationConfirmation(Unit, Direction, Current);
	if (Check != EBattleActionResult::Success) { return Check; }
	if (Evacuation.Direction != EEvacuationDirection::None) { return EBattleActionResult::Success; }
	if (!bConfirmed) { return EBattleActionResult::ConfirmationRequired; }
	if (Current.FloorInstanceId != Confirmation.FloorInstanceId || Current.HeroId != Confirmation.HeroId
		|| Current.Direction != Confirmation.Direction || Current.Round != Confirmation.Round || Current.Tile != Confirmation.Tile
		|| Current.RemainingHeroIds != Confirmation.RemainingHeroIds || Current.bRetainsMainReward != Confirmation.bRetainsMainReward)
	{
		return EBattleActionResult::InvalidConfirmation;
	}
	return EBattleActionResult::Success;
}

void UBattleSubsystem::EvacuateInternal(ADungeonUnit* Unit, EEvacuationDirection Direction)
{
	AHeroUnit* Hero = CastChecked<AHeroUnit>(Unit);
	Hero->MarkActed();
	Evacuation.Direction = Direction;
	Evacuation.EvacuatedHeroIds.AddUnique(Hero->HeroId);
	Grid->GetMutableModel().RemoveUnit(Hero->GridPosition);
	Hero->MarkEvacuated();
	OnHeroEvacuated.Broadcast(Hero);
	OnUnitChanged.Broadcast(Hero);
	RebuildIntentViews();
}
