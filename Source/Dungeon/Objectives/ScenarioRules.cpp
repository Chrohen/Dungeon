#include "Objectives/ScenarioRules.h"
#include "Abilities/AbilityTypes.h"
#include "Abilities/BattleSimState.h"
#include "Grid/GridModel.h"

namespace
{
	FObjectiveObjectState* ScenarioObject(TArray<FObjectiveObjectState>& Objects, int32 Id)
	{
		return Objects.FindByPredicate([Id](const FObjectiveObjectState& Object) { return Object.ObjectId == Id; });
	}
	bool TerminalScenario(const FScenarioState& State)
	{
		return State.State == EObjectiveState::Completed || State.State == EObjectiveState::Failed;
	}
	void CompleteScenario(FScenarioState& State, TArray<FObjectiveObjectState>& Objects)
	{
		State.State = EObjectiveState::Completed;
		State.bForwardExitOpen = true;
		if (State.Type == EScenarioType::OpenPassage || State.Type == EScenarioType::ProtectSource)
		{
			if (FObjectiveObjectState* Object = ScenarioObject(Objects, State.ProtectedObjectId)) { Object->bDamageable = false; }
		}
	}
}

void FScenarioRules::Initialize(FScenarioState& State, TArray<FObjectiveObjectState>& Objects)
{
	if (State.State == EObjectiveState::Pending && State.Type != EScenarioType::OpenPassage) { State.State = EObjectiveState::Active; }
	if (State.State == EObjectiveState::Completed) { CompleteScenario(State, Objects); }
}

bool FScenarioRules::ActivateSeal(FScenarioState& State, TArray<FObjectiveObjectState>& Objects, int32 ObjectId, int32 Round)
{
	if (State.Type != EScenarioType::OpenPassage || TerminalScenario(State) || Round <= 0
		|| State.SealIds.Num() != 2 || !State.SealIds.Contains(ObjectId)) { return false; }
	FObjectiveObjectState* Seal = ScenarioObject(Objects, ObjectId);
	FObjectiveObjectState* Mechanism = ScenarioObject(Objects, State.ProtectedObjectId);
	if (Seal == nullptr || Seal->Type != EObjectiveObjectType::Seal || Seal->bActivated || Seal->bDestroyed
		|| Mechanism == nullptr || Mechanism->bDestroyed || Mechanism->Health <= 0) { return false; }
	Seal->bActivated = true;
	const bool bBothActive = State.SealIds.ContainsByPredicate([&](int32 Id)
	{
		const FObjectiveObjectState* Object = ScenarioObject(Objects, Id);
		return Object == nullptr || !Object->bActivated;
	}) == false;
	if (bBothActive)
	{
		State.State = EObjectiveState::Active;
		State.SecondActivationRound = Round;
		State.TimerProgress = 0;
	}
	return true;
}

bool FScenarioRules::Refresh(FScenarioState& State, TArray<FObjectiveObjectState>& Objects,
	bool bGuardianDefeated, bool bNoMonsters, bool bNoFutureSpawns)
{
	if (TerminalScenario(State)) { return false; }
	if (State.Type == EScenarioType::OpenPassage || State.Type == EScenarioType::ProtectSource)
	{
		const FObjectiveObjectState* Object = ScenarioObject(Objects, State.ProtectedObjectId);
		if (Object != nullptr && (Object->bDestroyed || Object->Health <= 0))
		{
			State.State = EObjectiveState::Failed;
			State.bForwardExitOpen = false;
			return true;
		}
	}
	if ((State.Type == EScenarioType::KillGuardian && bGuardianDefeated)
		|| (State.Type == EScenarioType::Clearance && bNoMonsters && bNoFutureSpawns))
	{
		CompleteScenario(State, Objects);
		return true;
	}
	return false;
}

bool FScenarioRules::CompleteIntentPhase(FScenarioState& State, TArray<FObjectiveObjectState>& Objects, int32 Round)
{
	if (Round <= State.LastResolvedRound || TerminalScenario(State)) { return false; }
	State.LastResolvedRound = Round;
	if (Refresh(State, Objects, false, false, false)) { return true; }
	const FObjectiveObjectState* Protected = ScenarioObject(Objects, State.ProtectedObjectId);
	const bool bProtectedAlive = Protected != nullptr && !Protected->bDestroyed && Protected->Health > 0;
	if (bProtectedAlive && State.Type == EScenarioType::OpenPassage && State.SecondActivationRound > 0 && Round >= State.SecondActivationRound)
	{
		++State.TimerProgress;
		if (State.TimerProgress >= State.PassageIntentPhases) { CompleteScenario(State, Objects); }
	}
	else if (bProtectedAlive && State.Type == EScenarioType::ProtectSource && State.State == EObjectiveState::Active)
	{
		++State.TimerProgress;
		if (State.TimerProgress >= State.ProtectionIntentPhases) { CompleteScenario(State, Objects); }
	}
	return true;
}

void FScenarioRules::AfterAbility(FBattleSimState& State, FAbilityOutcome& Outcome)
{
	const FSimUnit* Guardian = State.FindUnit(State.Scenario.GuardianUnitId);
	const bool bNoMonsters = !State.Units.ContainsByPredicate([](const FSimUnit& Unit) { return Unit.Team == EUnitTeam::Monster && Unit.IsOnField(); });
	Outcome.bScenarioChanged = Refresh(State.Scenario, State.Objects,
		(Guardian != nullptr && !Guardian->bAlive) || Outcome.IsKilled(State.Scenario.GuardianUnitId), bNoMonsters, State.bNoFutureSpawns);
	Outcome.ScenarioAfter = State.Scenario;
}

bool FScenarioRules::CanPlaceCache(const FGridModel& Grid, FIntPoint Tile, const TArray<FIntPoint>& Starts,
	const TArray<FIntPoint>& Entrance, const TArray<FIntPoint>& Exit)
{
	if (!Grid.IsPassable(Tile) || Grid.IsOccupied(Tile) || Starts.Contains(Tile) || Entrance.Contains(Tile) || Exit.Contains(Tile)) { return false; }
	// Block the candidate while traversing: a reachable diagonal is not an interaction approach.
	TSet<FIntPoint> Seen;
	TArray<FIntPoint> Queue, Neighbors;
	for (FIntPoint Start : Starts)
	{
		if (Grid.IsPassable(Start) && Start != Tile && !Seen.Contains(Start)) { Seen.Add(Start); Queue.Add(Start); }
	}
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		Grid.GetNeighbors4(Queue[Head], Neighbors);
		for (FIntPoint Neighbor : Neighbors)
		{
			if (Neighbor != Tile && Grid.IsPassable(Neighbor) && !Seen.Contains(Neighbor)) { Seen.Add(Neighbor); Queue.Add(Neighbor); }
		}
	}
	Grid.GetNeighbors4(Tile, Neighbors);
	return Neighbors.ContainsByPredicate([&](FIntPoint Neighbor) { return Seen.Contains(Neighbor); });
}

bool FScenarioRules::GenerateCache(FGridModel& Grid, TArray<FObjectiveObjectState>& Objects, FCacheState& Cache,
	FRandomStream& Random, const FCacheGenerationConfig& Config, const TArray<FIntPoint>& Starts,
	const TArray<FIntPoint>& Entrance, const TArray<FIntPoint>& Exit)
{
	if (Cache.bGenerationResolved) { return false; }
	Cache = FCacheState();
	Cache.bGenerationResolved = true;
	// Explicit legacy/control layout cache: record it without a second roll or duplicate object.
	const FObjectiveObjectState* Existing = Objects.FindByPredicate([](const FObjectiveObjectState& Object) { return Object.Type == EObjectiveObjectType::Cache; });
	if (Existing != nullptr)
	{
		Cache.bExists = true;
		Cache.ObjectId = Existing->ObjectId;
		Cache.Position = Existing->Position;
		Cache.bOpened = Existing->bOpened;
		Cache.RewardId = FGuid::NewGuid();
		return true;
	}
	if (!Config.bForcePlacement && Random.FRand() >= Config.Chance) { return true; }
	TArray<FIntPoint> Candidates;
	if (Config.bForcePlacement)
	{
		if (CanPlaceCache(Grid, Config.ForcedPosition, Starts, Entrance, Exit)) { Candidates.Add(Config.ForcedPosition); }
	}
	else
	{
		for (int32 Y = 0; Y < Grid.Height; ++Y)
		{
			for (int32 X = 0; X < Grid.Width; ++X)
			{
				const FIntPoint Tile(X, Y);
				if (CanPlaceCache(Grid, Tile, Starts, Entrance, Exit)) { Candidates.Add(Tile); }
			}
		}
	}
	if (Candidates.IsEmpty()) { return true; }
	int32 ObjectId = 0;
	for (const FObjectiveObjectState& Object : Objects)
	{
		if (Object.ObjectId == MAX_int32) { return true; }
		ObjectId = FMath::Max(ObjectId, Object.ObjectId + 1);
	}
	const FIntPoint Position = Candidates[Config.bForcePlacement ? 0 : Random.RandRange(0, Candidates.Num() - 1)];
	FGridObjectOccupant Occupant;
	Occupant.ObjectId = ObjectId;
	if (!Grid.PlaceObject(Occupant, Position)) { return true; }
	FObjectiveObjectState Object;
	Object.Type = EObjectiveObjectType::Cache;
	Object.ObjectId = ObjectId;
	Object.Position = Position;
	Objects.Add(Object);
	Cache.bExists = true;
	Cache.ObjectId = ObjectId;
	Cache.Position = Position;
	Cache.RewardId = FGuid::NewGuid();
	return true;
}

bool FScenarioRules::OpenCache(TArray<FObjectiveObjectState>& Objects, FCacheState& Cache, int32 ObjectId)
{
	if (!Cache.bGenerationResolved || !Cache.bExists || Cache.bOpened || Cache.ObjectId != ObjectId || !Cache.RewardId.IsValid()) { return false; }
	FObjectiveObjectState* Object = ScenarioObject(Objects, ObjectId);
	if (Object == nullptr || Object->Type != EObjectiveObjectType::Cache || Object->bOpened || Object->bDestroyed) { return false; }
	Object->bOpened = true;
	Cache.bOpened = true;
	return true;
}
