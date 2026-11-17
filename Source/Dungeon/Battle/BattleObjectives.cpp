#include "Battle/BattleSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "Objectives/ScenarioRules.h"
#include "Data/BattlefieldConfig.h"
#include "Units/DungeonUnit.h"
#include "Abilities/AbilityRules.h"

const FObjectiveObjectState* UBattleSubsystem::FindObjectById(int32 ObjectId) const
{
	return Objects.FindByPredicate([ObjectId](const FObjectiveObjectState& Object) { return Object.ObjectId == ObjectId; });
}

bool UBattleSubsystem::InitializeObjectives(const TArray<FObjectiveObjectState>& InObjects, const FScenarioState& InScenario)
{
	if (Grid == nullptr || bObjectivesInitialized || bApplyingAction || bRestoringSave || IsBattleOver()) { return false; }
	FGridModel Model = Grid->GetModel();
	TSet<int32> Ids;
	for (const FObjectiveObjectState& Object : InObjects)
	{
		if (Object.ObjectId < 0 || Ids.Contains(Object.ObjectId) || !Model.IsInside(Object.Position)) { return false; }
		Ids.Add(Object.ObjectId);
		if (Object.IsDestructible())
		{
			if (Object.MaxHealth <= 0 || Object.Health < 0 || Object.Health > Object.MaxHealth
				|| Object.bDestroyed != (Object.Health == 0) || (Object.bDestroyed && Object.bDamageable)) { return false; }
		}
		else if (Object.MaxHealth != 0 || Object.Health != 0 || Object.bDamageable || Object.bDestroyed) { return false; }
		if (!Object.bDestroyed)
		{
			FGridObjectOccupant Occupant;
			Occupant.ObjectId = Object.ObjectId;
			if (!Model.PlaceObject(Occupant, Object.Position)) { return false; }
		}
	}
	Grid->GetMutableModel() = MoveTemp(Model);
	Objects = InObjects;
	Scenario = InScenario;
	FScenarioRules::Initialize(Scenario, Objects);
	FloorInstanceId = FGuid::NewGuid();
	FCacheGenerationConfig CacheConfig;
	CacheConfig.Chance = 0.f;
	TArray<FIntPoint> Starts;
	for (const FHeroPlacement& Placement : Config->HeroPlacements) { Starts.Add(Placement.Position); }
	FScenarioRules::GenerateCache(Grid->GetMutableModel(), Objects, Cache, Random, CacheConfig, Starts, {}, {});
	bObjectivesInitialized = true;
	for (const FObjectiveObjectState& Object : Objects) { OnObjectChanged.Broadcast(Object.ObjectId); }
	OnScenarioChanged.Broadcast();
	RebuildIntentViews();
	return true;
}

void UBattleSubsystem::RefreshScenario()
{
	if (!bObjectivesInitialized || IsBattleOver()) { return; }
	const ADungeonUnit* Guardian = FindUnitById(Scenario.GuardianUnitId);
	if (FScenarioRules::Refresh(Scenario, Objects, Guardian != nullptr && !Guardian->IsAlive(), GetLivingMonsters().IsEmpty(), HasNoFutureSpawns()))
	{
		OnScenarioChanged.Broadcast();
		if (Scenario.ProtectedObjectId != INDEX_NONE) { OnObjectChanged.Broadcast(Scenario.ProtectedObjectId); }
	}
}

void UBattleSubsystem::CompleteScenarioIntentPhase()
{
	if (!bObjectivesInitialized || IsBattleOver()) { return; }
	if (FScenarioRules::CompleteIntentPhase(Scenario, Objects, TurnNumber))
	{
		OnScenarioChanged.Broadcast();
		if (Scenario.ProtectedObjectId != INDEX_NONE) { OnObjectChanged.Broadcast(Scenario.ProtectedObjectId); }
	}
	RefreshScenario();
}

EBattleActionResult UBattleSubsystem::CanInteract(const ADungeonUnit* Hero, int32 ObjectId) const
{
	if (!IsPlayerTurn() || IsBattleOver() || !bObjectivesInitialized) { return EBattleActionResult::InvalidPhase; }
	if (!IsValid(Hero) || !Hero->IsAlive() || FindUnitById(Hero->UnitId) != Hero) { return EBattleActionResult::InvalidUnit; }
	if (Hero->Team != EUnitTeam::Hero) { return EBattleActionResult::NotPlayerUnit; }
	const FGridOccupant* Occupant = Grid != nullptr ? Grid->GetModel().GetOccupant(Hero->GridPosition) : nullptr;
	if (Occupant == nullptr || Occupant->UnitId != Hero->UnitId) { return EBattleActionResult::InvalidPresence; }
	if (!Hero->CanAct()) { return EBattleActionResult::AlreadyActed; }
	const FObjectiveObjectState* Object = FindObjectById(ObjectId);
	if (Object == nullptr || Object->bDestroyed) { return EBattleActionResult::InvalidObject; }
	if (FAbilityRules::Distance(Hero->GridPosition, Object->Position) != 1) { return EBattleActionResult::InvalidTarget; }
	FScenarioState ScenarioCopy = Scenario;
	TArray<FObjectiveObjectState> ObjectCopies = Objects;
	FCacheState CacheCopy = Cache;
	const bool bAllowed = Object->Type == EObjectiveObjectType::Seal
		? FScenarioRules::ActivateSeal(ScenarioCopy, ObjectCopies, ObjectId, TurnNumber)
		: FScenarioRules::OpenCache(ObjectCopies, CacheCopy, ObjectId);
	return bAllowed ? EBattleActionResult::Success : EBattleActionResult::InvalidObject;
}

void UBattleSubsystem::InteractInternal(ADungeonUnit* Hero, int32 ObjectId)
{
	const FObjectiveObjectState* Object = FindObjectById(ObjectId);
	if (Object == nullptr) { return; }
	const bool bChanged = Object->Type == EObjectiveObjectType::Seal
		? FScenarioRules::ActivateSeal(Scenario, Objects, ObjectId, TurnNumber)
		: FScenarioRules::OpenCache(Objects, Cache, ObjectId);
	if (!bChanged) { return; }
	Hero->MarkActed();
	OnObjectChanged.Broadcast(ObjectId);
	OnScenarioChanged.Broadcast();
	OnUnitChanged.Broadcast(Hero);
	RebuildIntentViews();
}

bool UBattleSubsystem::SetObjectDamageable(int32 ObjectId, bool bDamageable)
{
	if (bApplyingAction || bRestoringSave) { return false; }
	FObjectiveObjectState* Object = Objects.FindByPredicate([ObjectId](const FObjectiveObjectState& Entry) { return Entry.ObjectId == ObjectId; });
	if (Object == nullptr || Object->bDestroyed || !Object->IsDestructible()) { return false; }
	Object->bDamageable = bDamageable;
	OnObjectChanged.Broadcast(ObjectId);
	RebuildIntentViews();
	return true;
}
