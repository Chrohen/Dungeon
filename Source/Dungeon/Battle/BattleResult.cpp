#include "Battle/BattleSubsystem.h"
#include "Data/FloorDefinition.h"
#include "Data/UnitDefinition.h"
#include "Save/DungeonSaveGame.h"
#include "Units/HeroUnit.h"

void UBattleSubsystem::FreezeFloorResult()
{
	if (!bObjectivesInitialized || FloorResult.IsFinalized()) { return; }
	FFloorResult Frozen;
	Frozen.FloorInstanceId = FloorInstanceId;
	Frozen.Outcome = Result;
	Frozen.Scenario = Scenario;
	Frozen.FailureReason = Scenario.State == EObjectiveState::Failed ? EFloorFailureReason::ProtectedObjectDestroyed : EFloorFailureReason::None;
	Frozen.Direction = Evacuation.Direction;
	Frozen.Round = TurnNumber;
	Frozen.ExperienceSixths = FloorExperienceSixths;
	Frozen.MainRewardGold = Floor != nullptr ? Floor->MainRewardGold : 0;
	Frozen.Cache = Cache;
	for (const AHeroUnit* Hero : GetHeroes())
	{
		FFloorHeroResult& Entry = Frozen.Heroes.AddDefaulted_GetRef();
		Entry.HeroId = Hero->HeroId; Entry.Name = Hero->GetDisplayName(); Entry.Presence = Hero->Presence;
		Entry.Health = Hero->GetHealth(); Entry.MaxHealth = Hero->GetMaxHealth();
		if (Entry.Presence == EHeroBattlePresence::Dead) { Frozen.FallenHeroIds.Add(Entry.HeroId); }
		else { Frozen.SurvivorIds.Add(Entry.HeroId); }
		if (Entry.Presence == EHeroBattlePresence::Evacuated) { Frozen.EvacuatedHeroIds.Add(Entry.HeroId); }
	}
	FloorResult = MoveTemp(Frozen);
	FloorPhase = EFloorPhase::Result;
}

void UBattleSubsystem::PublishBattleEnd()
{
	TGuardValue<bool> NotificationGuard(bNotifyingBattleEnd, true);
	OnBattleEnded.Broadcast(Result);
}

bool UBattleSubsystem::BeginFloorTransition()
{
	if (bApplyingAction || bIsTransitioning || bRestoringSave || bNotifyingBattleEnd || CurrentPhase != EBattlePhase::Finished
		|| !FloorResult.IsMainRewardEligible() || FloorPhase != EFloorPhase::Result) { return false; }
	FloorPhase = EFloorPhase::Transition;
	AutoSaveCheckpoint();
	return true;
}

bool UBattleSubsystem::RequestFloorTransition(EFloorTransitionRequest Destination)
{
	if (bApplyingAction || bIsTransitioning || bRestoringSave || bNotifyingBattleEnd || CurrentPhase != EBattlePhase::Finished
		|| !FloorResult.IsFinalized() || FloorTransitionRequest != EFloorTransitionRequest::None
		|| (Destination != EFloorTransitionRequest::Continue && Destination != EFloorTransitionRequest::ReturnToTown)
		|| (Destination == EFloorTransitionRequest::Continue && (FloorPhase != EFloorPhase::Transition || !FloorResult.IsMainRewardEligible())))
	{
		return false;
	}
	FloorPhase = EFloorPhase::Transition;
	FloorTransitionRequest = Destination;
	AutoSaveCheckpoint();
	// The expedition adapter will consume this request in stage 5; no rewards or travel here.
	OnFloorTransitionRequested.Broadcast(Destination);
	return true;
}

FFloorResult UBattleSubsystem::MakeSavedFloorResult(const UDungeonSaveGame& Save)
{
	FFloorResult Frozen;
	if (!Save.bHasObjectives || Save.Phase != EBattlePhase::Finished) { return Frozen; }
	Frozen.FloorInstanceId = Save.FloorInstanceId;
	Frozen.Outcome = Save.Result; Frozen.Scenario = Save.Scenario;
	Frozen.FailureReason = Save.Scenario.State == EObjectiveState::Failed ? EFloorFailureReason::ProtectedObjectDestroyed : EFloorFailureReason::None;
	Frozen.Direction = Save.Evacuation.Direction; Frozen.Round = Save.TurnNumber;
	Frozen.ExperienceSixths = Save.FloorExperienceSixths;
	const UFloorDefinition* SavedFloor = Save.Floor.Get();
	Frozen.MainRewardGold = Save.Version >= 4 && Save.FloorResult.IsFinalized() ? Save.FloorResult.GetMainRewardGold()
		: (SavedFloor != nullptr ? SavedFloor->MainRewardGold : 0);
	Frozen.Cache = Save.Cache;
	for (const FDungeonUnitSaveState& Hero : Save.Units)
	{
		if (Hero.Team != EUnitTeam::Hero) { continue; }
		FFloorHeroResult& Entry = Frozen.Heroes.AddDefaulted_GetRef();
		Entry.HeroId = Hero.HeroId; Entry.Name = Hero.HeroName; Entry.Presence = Hero.Presence;
		Entry.Health = Hero.Health;
		Entry.MaxHealth = Hero.Definition.Get()->MaxHealth;
		if (Entry.Name.IsEmpty()) { Entry.Name = Hero.Definition.Get()->DisplayName; }
		if (Entry.Presence == EHeroBattlePresence::Dead) { Frozen.FallenHeroIds.Add(Entry.HeroId); }
		else { Frozen.SurvivorIds.Add(Entry.HeroId); }
		if (Entry.Presence == EHeroBattlePresence::Evacuated) { Frozen.EvacuatedHeroIds.Add(Entry.HeroId); }
	}
	return Frozen;
}
