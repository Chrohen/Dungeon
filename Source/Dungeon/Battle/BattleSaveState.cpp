#include "Battle/BattleSubsystem.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Save/DungeonSaveGame.h"
#include "Data/AbilityDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/TileTypeDefinition.h"
#include "Data/UnitDefinition.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridModel.h"
#include "Kismet/GameplayStatics.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
#include "Progression/HeroProgressionRules.h"
#include "Save/DungeonSaveStorage.h"

namespace
{
	bool RejectSave(FString& Error, const TCHAR* Message)
	{
		Error = Message;
		return false;
	}

	template <typename EnumType>
	bool IsSaveEnumValid(EnumType Value)
	{
		const UEnum* Enum = StaticEnum<EnumType>();
		const int64 RawValue = static_cast<int64>(Value);
		return Enum->IsValidEnumValue(RawValue) && !Enum->GetNameStringByValue(RawValue).EndsWith(TEXT("_MAX"));
	}

	void ApplySavedUnitState(ADungeonUnit& Unit, const FDungeonUnitSaveState& State)
	{
		Unit.Definition = State.Definition.Get();
		Unit.UnitId = State.UnitId;
		Unit.GridPosition = State.GridPosition;
		Unit.Team = State.Team;
		Unit.Health = State.Health;
		Unit.bAlive = State.bAlive;
		Unit.Presence = State.Presence;
		Unit.Level = State.Level;
		Unit.TurnState = State.TurnState;
		Unit.Abilities = State.Abilities;
		if (AHeroUnit* Hero = Cast<AHeroUnit>(&Unit))
		{
			Hero->HeroName = State.HeroName;
			Hero->HeroId = State.HeroId;
			Hero->Experience = State.Experience;
			Hero->ExperienceSixths = State.ExperienceSixths;
			Hero->OpenAbilitySlots = State.OpenAbilitySlots;
			Hero->UnspentPoints = State.UnspentPoints;
		}
		if (AMonsterUnit* Monster = Cast<AMonsterUnit>(&Unit))
		{
			Monster->Intent = State.Intent;
		}
	}

	bool ValidateSavedAbility(const FUnitAbilityState& State, int32 Turn, FString& Error)
	{
		const FResolvedAbility& Ability = State.Ability;
		if (!IsValid(Ability.Definition) || State.Level < 1 || State.Level > Ability.Definition->GetMaxLevel()
			|| Ability.Cooldown < 0 || State.RemainingCooldown < 0 || State.RemainingCooldown > Ability.Cooldown
			|| State.UsedOnTurn < INDEX_NONE || State.UsedOnTurn > Turn)
		{
			return RejectSave(Error, TEXT("The save contains an invalid ability or cooldown."));
		}
		if (!IsSaveEnumValid(Ability.Targeting.Shape) || !IsSaveEnumValid(Ability.Targeting.Trajectory)
			|| !IsSaveEnumValid(Ability.Targeting.Requirement) || !IsSaveEnumValid(Ability.Area.Type)
			|| Ability.Targeting.MinRange < 0 || Ability.Targeting.MaxRange < Ability.Targeting.MinRange
			|| Ability.Area.Size < 0 || Ability.Targeting.MaxRange == MAX_int32 || Ability.Area.Size == MAX_int32)
		{
			return RejectSave(Error, TEXT("The save contains invalid ability targeting."));
		}
		const bool bHasDirection = Ability.Targeting.Shape == ETargetingShape::Cross && Ability.Targeting.MinRange >= 1;
		if ((Ability.Targeting.Trajectory == ETrajectory::Projectile && Ability.Targeting.Shape != ETargetingShape::Cross)
			|| ((Ability.Area.Type == EAreaType::Line || Ability.Area.Type == EAreaType::CrossLine
				|| Ability.Area.Type == EAreaType::Path) && !bHasDirection)
			|| (Ability.Area.Type == EAreaType::Line && Ability.Area.Size < 1))
		{
			return RejectSave(Error, TEXT("The save contains an invalid ability direction."));
		}
		for (const FAbilityEffect& Effect : Ability.Effects)
		{
			if (!IsSaveEnumValid(Effect.Type) || !IsSaveEnumValid(Effect.AreaPart) || !IsSaveEnumValid(Effect.Filter)
				|| !IsSaveEnumValid(Effect.PushDirection) || !IsSaveEnumValid(Effect.MoveMode)
				|| Effect.Amount < 0 || Effect.PushDistance < 0 || Effect.Duration < 0
				|| (Effect.Status != nullptr && !IsValid(Effect.Status)))
			{
				return RejectSave(Error, TEXT("The save contains an invalid ability effect."));
			}
			if ((Effect.Type == EAbilityEffectType::Push && (Effect.PushDistance < 1
				|| (Effect.PushDirection == EPushDirection::AbilityDirection && !bHasDirection)))
				|| (Effect.Type == EAbilityEffectType::MoveSource && Effect.MoveMode == ESourceMoveMode::Dash && !bHasDirection))
			{
				return RejectSave(Error, TEXT("The save contains an invalid movement effect."));
			}
		}
		return true;
	}
}

bool UBattleSubsystem::CaptureSave(UDungeonSaveGame& Out, FString& Error) const
{
	Error.Reset();
	const bool bPreparation = CurrentPhase == EBattlePhase::Preparation && Floor && Floor->bRequirePreparationConfirmation;
	if (bIsTransitioning || bApplyingAction || bRestoringSave || (!bPreparation && CurrentPhase != EBattlePhase::PlayerTurn && CurrentPhase != EBattlePhase::Finished)
		|| !IsValid(Config) || !IsValid(Grid) || GetWorld() == nullptr)
	{
		return RejectSave(Error, TEXT("The battle is not at a save point."));
	}
	Out.Version = UDungeonSaveGame::CurrentVersion;
	Out.CheckpointUtcTicks = FDateTime::UtcNow().GetTicks();
	Out.MapPackage = UGameplayStatics::GetCurrentLevelName(GetWorld(), true);
	Out.Battlefield = Config.Get();
	Out.Phase = CurrentPhase;
	Out.Result = Result;
	Out.TurnNumber = TurnNumber;
	Out.CurrentWave = CurrentWave;
	Out.TotalWaves = TotalWaves;
	Out.NextUnitId = NextUnitId;
	Out.Random = Random;
	Out.bHasObjectives = bObjectivesInitialized;
	Out.Floor = Floor.Get();
	Out.FloorInstanceId = FloorInstanceId;
	Out.FloorExperienceSixths = FloorExperienceSixths;
	Out.FloorResult = FloorResult;
	Out.bTownOnly = false;
	Out.bHasExpedition = Expedition != nullptr;
	Out.ExpeditionState = Expedition != nullptr ? Expedition->CaptureState() : FExpeditionSaveState();
	Out.FloorPhase = FloorPhase;
	Out.FloorTransitionRequest = FloorTransitionRequest;
	Out.Objects = Objects;
	Out.Scenario = Scenario;
	Out.Cache = Cache;
	Out.Evacuation = Evacuation;
	Out.NextWaveIndex = NextWaveIndex;
	Out.NextSpawnOrder = NextSpawnOrder;
	Out.PendingSpawns = PendingSpawns;
	Out.SpawnReservations = SpawnReservations;
	Out.Units.Reset(Units.Num());
	for (const ADungeonUnit* Unit : Units)
	{
		if (!IsValid(Unit))
		{
			return RejectSave(Error, TEXT("A battle unit is no longer valid."));
		}
		FDungeonUnitSaveState& State = Out.Units.AddDefaulted_GetRef();
		State.Definition = Unit->Definition.Get();
		State.Team = Unit->Team;
		State.UnitId = Unit->UnitId;
		State.GridPosition = Unit->GridPosition;
		State.Health = Unit->Health;
		State.bAlive = Unit->bAlive;
		State.Presence = Unit->Presence;
		State.Level = Unit->Level;
		State.TurnState = Unit->TurnState;
		State.Abilities = Unit->Abilities;
		if (const AHeroUnit* Hero = Cast<AHeroUnit>(Unit))
		{
			State.HeroName = Hero->HeroName;
			State.HeroId = Hero->HeroId;
			State.Experience = Hero->Experience;
			State.ExperienceSixths = Hero->ExperienceSixths;
			State.OpenAbilitySlots = Hero->OpenAbilitySlots;
			State.UnspentPoints = Hero->UnspentPoints;
		}
		if (const AMonsterUnit* Monster = Cast<AMonsterUnit>(Unit))
		{
			State.Intent = Monster->Intent;
		}
	}
	return ValidateSave(Out, Error);
}

bool UBattleSubsystem::ValidateSave(const UDungeonSaveGame& Save, FString& Error)
{
	Error.Reset();
	if (!UDungeonSaveGame::IsSupportedVersion(Save.Version) || Save.Sequence < 0)
	{
		return RejectSave(Error, TEXT("The save version or sequence is not supported."));
	}
	if (Save.bHasExpedition && Save.Version < 8 && Save.ExpeditionState.Heroes.ContainsByPredicate([](const FHeroRecord& H)
		{ const UUnitDefinition* D = H.Definition.LoadSynchronous(); return D && D->Progression; }))
	{ return RejectSave(Error, TEXT("This legacy expedition lacks progression records. Start a new game with the target progression profile.")); }
	if (Save.bTownOnly)
	{
		if (Save.Version < 7 || !Save.bHasExpedition || Save.ExpeditionState.Expedition.Phase != EExpeditionPhase::Town
			|| Save.bHasObjectives || !Save.Units.IsEmpty() || Save.Phase != EBattlePhase::None || Save.Result != EBattleResult::None)
		{ return RejectSave(Error, TEXT("Invalid standalone town save.")); }
		return UExpeditionSubsystem::ValidateState(Save.ExpeditionState, Error);
	}
	if (Save.MapPackage.IsEmpty() || Save.MapPackage.Contains(TEXT("/")) || Save.MapPackage.Contains(TEXT("\\")))
	{
		return RejectSave(Error, TEXT("The save has no valid map name."));
	}
	const bool bPreparation = Save.Phase == EBattlePhase::Preparation;
	if ((!bPreparation && Save.Phase != EBattlePhase::PlayerTurn && Save.Phase != EBattlePhase::Finished)
		|| !IsSaveEnumValid(Save.Result) || (Save.Phase != EBattlePhase::Finished) != (Save.Result == EBattleResult::None)
		|| (bPreparation && (Save.Version < 7 || !Save.bHasObjectives || Save.TurnNumber != 0 || Save.FloorExperienceSixths != 0))
		|| Save.TurnNumber < 0 || Save.TurnNumber == MAX_int32 || (Save.Phase == EBattlePhase::PlayerTurn && Save.TurnNumber == 0)
		|| Save.CurrentWave < 0 || Save.TotalWaves < 0 || Save.CurrentWave > Save.TotalWaves
		|| Save.NextUnitId < 0 || Save.NextUnitId == MAX_int32)
	{
		return RejectSave(Error, TEXT("The save contains invalid battle counters or phase."));
	}
	if ((Save.Version == 1 && Save.bHasObjectives) || (!Save.bHasObjectives && (!Save.Objects.IsEmpty() || Save.Cache.bGenerationResolved
		|| Save.Cache.bExists || Save.Cache.bOpened || Save.Cache.RewardId.IsValid() || Save.Cache.ObjectId != INDEX_NONE
		|| !Save.Floor.IsNull() || Save.FloorInstanceId.IsValid() || !Save.PendingSpawns.IsEmpty() || !Save.SpawnReservations.IsEmpty()
		|| Save.NextWaveIndex != 0 || Save.NextSpawnOrder != 0 || Save.Scenario.bForwardExitOpen || Save.Scenario.State != EObjectiveState::Pending)))
	{
		return RejectSave(Error, TEXT("The save schema does not match its objective state."));
	}
	UBattlefieldConfig* SavedConfig = Save.Battlefield.LoadSynchronous();
	UFloorDefinition* SavedFloor = Save.Floor.LoadSynchronous();
	if (bPreparation && (!SavedFloor || !SavedFloor->bRequirePreparationConfirmation))
	{ return RejectSave(Error, TEXT("Preparation requires a configured confirmation floor.")); }
	if (!IsValid(SavedConfig) || SavedConfig->Width <= 0 || SavedConfig->Height <= 0
		|| static_cast<int64>(SavedConfig->Width) * SavedConfig->Height > 1048576
		|| !FMath::IsFinite(SavedConfig->TileSize) || SavedConfig->TileSize <= 0.f
		|| !IsValid(SavedConfig->DefaultTileType) || Save.TotalWaves != (SavedFloor != nullptr ? SavedFloor->Waves.Num() : SavedConfig->WaveCount)
		|| (!Save.Floor.IsNull() && (SavedFloor == nullptr || !Save.bHasObjectives || SavedFloor->Battlefield != SavedConfig)))
	{
		return RejectSave(Error, TEXT("The saved battlefield is missing or invalid."));
	}
	FGridModel Model;
	Model.Initialize(SavedConfig->Width, SavedConfig->Height, SavedConfig->DefaultTileType);
	for (const FTileOverride& Override : SavedConfig->TileOverrides)
	{
		if (!Model.IsInside(Override.Coord))
		{
			return RejectSave(Error, TEXT("The battlefield contains an invalid tile override."));
		}
		if (Override.Type != nullptr)
		{
			Model.SetTileType(Override.Coord, Override.Type);
		}
	}
	TSet<int32> Ids;
	TSet<int32> IntentOrders;
	TSet<FGuid> HeroIds;
	TSet<FGuid> EvacuatedIds;
	int32 OnFieldHeroes = 0;
	int32 LivingHeroes = 0;
	int32 LivingMonsters = 0;
	for (const FDungeonUnitSaveState& State : Save.Units)
	{
		UUnitDefinition* Definition = State.Definition.LoadSynchronous();
		const FHeroRecord* Persistent = Save.bHasExpedition && State.Team == EUnitTeam::Hero
			? Save.ExpeditionState.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == State.HeroId; }) : nullptr;
		const int32 MaxHealth = Persistent ? Persistent->MaxHealth : (Definition ? Definition->MaxHealth : 0);
		if (!IsValid(Definition) || Definition->UnitClass == nullptr
			|| Definition->UnitClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
			|| Definition->MaxHealth < 1 || Definition->MovePoints < 0
			|| !IsSaveEnumValid(State.Team) || State.UnitId < 0 || State.UnitId >= Save.NextUnitId || Ids.Contains(State.UnitId)
			|| State.Level < 1 || State.Health < 0 || State.Health > MaxHealth
			|| State.bAlive != (State.Health > 0) || State.Experience < 0 || State.UnspentPoints < 0
			|| !Model.IsInside(State.GridPosition))
		{
			return RejectSave(Error, TEXT("The save contains an invalid unit."));
		}
		if ((State.Team == EUnitTeam::Hero && !Definition->UnitClass->IsChildOf(AHeroUnit::StaticClass()))
			|| (State.Team == EUnitTeam::Monster && !Definition->UnitClass->IsChildOf(AMonsterUnit::StaticClass())))
		{
			return RejectSave(Error, TEXT("A saved unit class does not match its team."));
		}
		Ids.Add(State.UnitId);
		if (bPreparation && (!State.bAlive || State.Presence != EHeroBattlePresence::OnField || State.Intent.bActive
			|| State.TurnState.bHasActed || State.TurnState.bHasMoved))
		{ return RejectSave(Error, TEXT("Preparation cannot contain actions, losses or intents.")); }
		const EHeroBattlePresence Presence = Save.Version >= 3 ? State.Presence
			: (State.bAlive ? EHeroBattlePresence::OnField : EHeroBattlePresence::Dead);
		if (Save.Version >= 3)
		{
			if (!IsSaveEnumValid(Presence) || (Presence == EHeroBattlePresence::Dead) != !State.bAlive
				|| (Presence == EHeroBattlePresence::Evacuated && (State.Team != EUnitTeam::Hero || !State.TurnState.bHasActed))
				|| (State.Team == EUnitTeam::Hero && (!State.HeroId.IsValid() || HeroIds.Contains(State.HeroId))))
			{
				return RejectSave(Error, TEXT("The save contains invalid hero presence or identity."));
			}
			if (State.Team == EUnitTeam::Hero) { HeroIds.Add(State.HeroId); }
			if (Presence == EHeroBattlePresence::Evacuated) { EvacuatedIds.Add(State.HeroId); }
		}
		if (State.bAlive) { State.Team == EUnitTeam::Hero ? ++LivingHeroes : ++LivingMonsters; }
		if (Presence == EHeroBattlePresence::OnField)
		{
			FGridOccupant Occupant;
			Occupant.UnitId = State.UnitId;
			Occupant.Team = State.Team;
			if (!Model.PlaceUnit(Occupant, State.GridPosition))
			{
				return RejectSave(Error, TEXT("Saved units overlap or occupy a blocked tile."));
			}
			if (State.Team == EUnitTeam::Hero) { ++OnFieldHeroes; }
		}
		for (const FUnitAbilityState& Ability : State.Abilities)
		{
			if (Persistent && Definition->Progression && !Ability.Ability.Definition && Ability.RemainingCooldown == 0 && Ability.UsedOnTurn == INDEX_NONE) { continue; }
			if (!ValidateSavedAbility(Ability, Save.TurnNumber, Error))
			{
				return false;
			}
		}
		if (!IsSaveEnumValid(State.Intent.Direction) || State.Intent.Order < 0
			|| State.Intent.AbilityIndex < INDEX_NONE
			|| (State.Intent.AbilityIndex != INDEX_NONE && !State.Abilities.IsValidIndex(State.Intent.AbilityIndex)))
		{
			return RejectSave(Error, TEXT("The save contains an invalid monster intent."));
		}
		if (State.Intent.bActive)
		{
			if (State.Team != EUnitTeam::Monster || !State.bAlive || Save.Phase == EBattlePhase::Finished
				|| !State.Abilities.IsValidIndex(State.Intent.AbilityIndex) || IntentOrders.Contains(State.Intent.Order)
				|| FMath::Abs(static_cast<int64>(State.Intent.SelectedOffset.X)) >= SavedConfig->Width
				|| FMath::Abs(static_cast<int64>(State.Intent.SelectedOffset.Y)) >= SavedConfig->Height)
			{
				return RejectSave(Error, TEXT("The save contains an invalid active intent."));
			}
			IntentOrders.Add(State.Intent.Order);
		}
	}
	TSet<FGuid> ListedEvacuated;
	for (const FGuid& Id : Save.Evacuation.EvacuatedHeroIds)
	{
		if (!EvacuatedIds.Contains(Id) || ListedEvacuated.Contains(Id)) { return RejectSave(Error, TEXT("The evacuation roster is invalid.")); }
		ListedEvacuated.Add(Id);
	}
	if (ListedEvacuated.Num() != EvacuatedIds.Num() || !IsSaveEnumValid(Save.Evacuation.Direction)
		|| (EvacuatedIds.IsEmpty() != (Save.Evacuation.Direction == EEvacuationDirection::None))
		|| (!EvacuatedIds.IsEmpty() && (!Save.bHasObjectives || Save.Version < 3))
		|| (Save.Evacuation.Direction == EEvacuationDirection::Forward && !Save.Scenario.bForwardExitOpen))
	{
		return RejectSave(Error, TEXT("The evacuation direction does not match the saved heroes or exit."));
	}
	if (((bPreparation || Save.Phase == EBattlePhase::PlayerTurn) && (OnFieldHeroes == 0 || (!Save.bHasObjectives && LivingMonsters == 0 && Save.CurrentWave >= Save.TotalWaves)))
		|| (Save.Result == EBattleResult::Defeat && LivingHeroes != 0)
		|| (!Save.bHasObjectives && Save.Result == EBattleResult::Victory && (LivingHeroes == 0 || LivingMonsters != 0 || Save.CurrentWave < Save.TotalWaves))
		|| (Save.Result == EBattleResult::Retreat && (!Save.bHasObjectives || Save.Evacuation.Direction != EEvacuationDirection::Entrance))
		|| (Save.bHasObjectives && (Save.Result == EBattleResult::Victory || Save.Result == EBattleResult::Retreat)
			&& (OnFieldHeroes != 0 || EvacuatedIds.IsEmpty() || (Save.Result == EBattleResult::Victory && Save.Evacuation.Direction != EEvacuationDirection::Forward))))
	{
		return RejectSave(Error, TEXT("The saved result does not match the surviving units."));
	}
	if (Save.bHasObjectives)
	{
		if (Save.Version < 2 || !Save.FloorInstanceId.IsValid() || !Save.Cache.bGenerationResolved
			|| !IsSaveEnumValid(Save.Scenario.Type) || !IsSaveEnumValid(Save.Scenario.State)
			|| Save.Scenario.PassageIntentPhases <= 0 || Save.Scenario.ProtectionIntentPhases <= 0
			|| Save.Scenario.TimerProgress < 0 || Save.Scenario.LastResolvedRound < 0 || Save.Scenario.LastResolvedRound > Save.TurnNumber
			|| Save.Scenario.SecondActivationRound < INDEX_NONE || Save.Scenario.SecondActivationRound > Save.TurnNumber
			|| Save.Scenario.bForwardExitOpen != (Save.Scenario.State == EObjectiveState::Completed))
		{
			return RejectSave(Error, TEXT("The save contains invalid scenario progress or cache generation state."));
		}
		TSet<FIntPoint> ZoneTiles;
		for (const TArray<FIntPoint>* Zone : {&Save.Evacuation.EntranceTiles, &Save.Evacuation.ExitTiles})
		{
			if (SavedFloor != nullptr && Zone->Num() < 2) { return RejectSave(Error, TEXT("An evacuation zone is missing.")); }
			for (FIntPoint Tile : *Zone)
			{
				if (!Model.IsPassable(Tile) || ZoneTiles.Contains(Tile)
					|| Save.Objects.ContainsByPredicate([Tile](const FObjectiveObjectState& Object) { return Object.Position == Tile; }))
				{
					return RejectSave(Error, TEXT("Evacuation zones must be passable, disjoint and free of objects."));
				}
				ZoneTiles.Add(Tile);
			}
		}
		for (const FDungeonUnitSaveState& Unit : Save.Units)
		{
			if (Save.Version >= 3 && Unit.Presence == EHeroBattlePresence::Evacuated)
			{
				const TArray<FIntPoint>& Zone = Save.Evacuation.Direction == EEvacuationDirection::Forward ? Save.Evacuation.ExitTiles : Save.Evacuation.EntranceTiles;
				if (!Zone.Contains(Unit.GridPosition)) { return RejectSave(Error, TEXT("An evacuated hero has no matching evacuation tile.")); }
			}
		}
		TSet<int32> ObjectIds;
		int32 CacheCount = 0;
		for (const FObjectiveObjectState& Object : Save.Objects)
		{
			if (Object.ObjectId < 0 || ObjectIds.Contains(Object.ObjectId) || !IsSaveEnumValid(Object.Type) || !Model.IsInside(Object.Position)
				|| (Object.bActivated && Object.Type != EObjectiveObjectType::Seal) || (Object.bOpened && Object.Type != EObjectiveObjectType::Cache))
			{
				return RejectSave(Error, TEXT("The save contains an invalid objective object."));
			}
			ObjectIds.Add(Object.ObjectId);
			if (Object.IsDestructible())
			{
				if (Object.MaxHealth <= 0 || Object.Health < 0 || Object.Health > Object.MaxHealth || Object.bDestroyed != (Object.Health == 0)
					|| (Object.bDestroyed && Object.bDamageable)) { return RejectSave(Error, TEXT("The save contains invalid object HP.")); }
			}
			else if (Object.MaxHealth != 0 || Object.Health != 0 || Object.bDamageable || Object.bDestroyed)
			{
				return RejectSave(Error, TEXT("An indestructible saved object has HP or destruction state."));
			}
			if (!Object.bDestroyed)
			{
				FGridObjectOccupant Occupant;
				Occupant.ObjectId = Object.ObjectId;
				if (!Model.PlaceObject(Occupant, Object.Position)) { return RejectSave(Error, TEXT("Saved objects overlap a unit, object or blocked tile.")); }
			}
			if (Object.Type == EObjectiveObjectType::Cache) { ++CacheCount; }
		}
		if (Save.Cache.bExists)
		{
			const FObjectiveObjectState* Object = Save.Objects.FindByPredicate([&](const FObjectiveObjectState& Entry) { return Entry.ObjectId == Save.Cache.ObjectId; });
			if (CacheCount != 1 || Object == nullptr || Object->Type != EObjectiveObjectType::Cache || Object->Position != Save.Cache.Position
				|| Object->bOpened != Save.Cache.bOpened || !Save.Cache.RewardId.IsValid()) { return RejectSave(Error, TEXT("The saved cache and reward ID are inconsistent.")); }
		}
		else if (CacheCount != 0 || Save.Cache.ObjectId != INDEX_NONE || Save.Cache.bOpened || Save.Cache.RewardId.IsValid())
		{
			return RejectSave(Error, TEXT("An absent saved cache has an object or reward."));
		}
		const FObjectiveObjectState* Protected = Save.Objects.FindByPredicate([&](const FObjectiveObjectState& Object) { return Object.ObjectId == Save.Scenario.ProtectedObjectId; });
		if (Save.Scenario.Type == EScenarioType::OpenPassage || Save.Scenario.Type == EScenarioType::ProtectSource)
		{
			const EObjectiveObjectType Type = Save.Scenario.Type == EScenarioType::OpenPassage ? EObjectiveObjectType::Mechanism : EObjectiveObjectType::Source;
			const int32 Duration = Save.Scenario.Type == EScenarioType::OpenPassage ? Save.Scenario.PassageIntentPhases : Save.Scenario.ProtectionIntentPhases;
			if (Protected == nullptr || Protected->Type != Type || Save.Scenario.TimerProgress > Duration
				|| (Save.Scenario.State == EObjectiveState::Completed && (Protected->bDestroyed || Protected->bDamageable || Save.Scenario.TimerProgress != Duration))
				|| (Save.Scenario.State == EObjectiveState::Failed && !Protected->bDestroyed))
			{
				return RejectSave(Error, TEXT("The saved protection/passage state does not match its object or timer."));
			}
			TSet<int32> SealIds;
			for (int32 Id : Save.Scenario.SealIds)
			{
				const FObjectiveObjectState* Seal = Save.Objects.FindByPredicate([Id](const FObjectiveObjectState& Object) { return Object.ObjectId == Id; });
				if (Seal == nullptr || Seal->Type != EObjectiveObjectType::Seal || SealIds.Contains(Id)
					|| (Save.Scenario.SecondActivationRound > 0 && !Seal->bActivated)) { return RejectSave(Error, TEXT("The saved seal activations are invalid.")); }
				SealIds.Add(Id);
			}
			if (SavedFloor != nullptr && Save.Scenario.Type == EScenarioType::OpenPassage && Save.Scenario.SealIds.Num() != 2)
			{
				return RejectSave(Error, TEXT("A saved passage floor requires two seals."));
			}
		}
		if (Save.Scenario.Type == EScenarioType::KillGuardian && Save.Scenario.GuardianUnitId != INDEX_NONE)
		{
			const FDungeonUnitSaveState* Guardian = Save.Units.FindByPredicate([&](const FDungeonUnitSaveState& Unit) { return Unit.UnitId == Save.Scenario.GuardianUnitId; });
			if (Guardian == nullptr || Guardian->Team != EUnitTeam::Monster || (Save.Scenario.State == EObjectiveState::Completed && Guardian->bAlive))
			{
				return RejectSave(Error, TEXT("The saved guardian reference is invalid."));
			}
		}
		if (SavedFloor != nullptr)
		{
			if (SavedFloor->Scenario == nullptr || Save.Scenario.Type != SavedFloor->Scenario->Type || Save.NextWaveIndex < 0
				|| Save.NextWaveIndex > SavedFloor->Waves.Num() || Save.CurrentWave > Save.NextWaveIndex || Save.NextSpawnOrder < 0)
			{
				return RejectSave(Error, TEXT("The saved floor schedule is invalid."));
			}
			TSet<int32> PendingIds;
			int32 AnnouncedSpawns = 0;
			int32 ExpectedProcessedWaves = 0;
			int32 ExpectedAnnouncedWaves = 0;
			TMap<int32, int32> ExpectedSpawnOrders;
			for (const FWaveDefinition& Wave : SavedFloor->Waves)
			{
				// Round-zero waves are already spawned while preparation is awaiting confirmation.
				if (Wave.SpawnRound < Save.TurnNumber || (bPreparation && Wave.SpawnRound == 0)) { ++ExpectedProcessedWaves; }
				if (Wave.SpawnRound <= Save.TurnNumber)
				{
					++ExpectedAnnouncedWaves;
					for (const FWaveMonsterDefinition& Entry : Wave.Monsters) { ExpectedSpawnOrders.Add(Entry.SpawnId, AnnouncedSpawns++); }
				}
			}
			if (Save.CurrentWave != ExpectedProcessedWaves || Save.NextWaveIndex != ExpectedAnnouncedWaves || Save.NextSpawnOrder != AnnouncedSpawns)
			{
				return RejectSave(Error, TEXT("The saved wave cursor does not match the completed round."));
			}
			TSet<int32> PendingOrders;
			TMap<FIntPoint, int32> Reservations;
			int32 PreviousPendingOrder = INDEX_NONE;
			for (const FPendingSpawn& Pending : Save.PendingSpawns)
			{
				const FWaveDefinition* Wave = nullptr;
				for (int32 Index = 0; Index < Save.NextWaveIndex; ++Index) { if (SavedFloor->Waves[Index].WaveId == Pending.WaveId) { Wave = &SavedFloor->Waves[Index]; break; } }
				const FWaveMonsterDefinition* Entry = Wave != nullptr ? Wave->Monsters.FindByPredicate([&](const FWaveMonsterDefinition& Monster) { return Monster.SpawnId == Pending.SpawnId; }) : nullptr;
				const int32* ExpectedOrder = ExpectedSpawnOrders.Find(Pending.SpawnId);
				if (Entry == nullptr || Pending.Monster == nullptr || Entry->Monster != Pending.Monster || PendingIds.Contains(Pending.SpawnId)
					|| ExpectedOrder == nullptr || Pending.Order != *ExpectedOrder || Pending.Order <= PreviousPendingOrder
					|| Pending.Order < 0 || Pending.Order >= Save.NextSpawnOrder || PendingOrders.Contains(Pending.Order)
					|| (Pending.bHasLastBlockedTile && !Model.IsInside(Pending.LastBlockedTile))) { return RejectSave(Error, TEXT("The saved pending spawn is invalid.")); }
				PendingIds.Add(Pending.SpawnId);
				PendingOrders.Add(Pending.Order);
				PreviousPendingOrder = Pending.Order;
				if (Pending.bHasAssignedTile)
				{
					if (!Model.IsPassable(Pending.AssignedTile) || !SavedConfig->MonsterSpawnArea.Contains(Pending.AssignedTile)
						|| Save.Evacuation.EntranceTiles.Contains(Pending.AssignedTile) || Save.Evacuation.ExitTiles.Contains(Pending.AssignedTile)
						|| Reservations.Contains(Pending.AssignedTile)) { return RejectSave(Error, TEXT("The saved spawn reservation is invalid.")); }
					Reservations.Add(Pending.AssignedTile, Pending.SpawnId);
				}
			}
			if (Reservations.OrderIndependentCompareEqual(Save.SpawnReservations) == false) { return RejectSave(Error, TEXT("The saved spawn reservations do not match the queue.")); }
			if (Save.Scenario.Type == EScenarioType::Clearance && Save.Scenario.State == EObjectiveState::Completed
				&& (LivingMonsters > 0 || Save.NextWaveIndex < SavedFloor->Waves.Num() || !Save.PendingSpawns.IsEmpty()))
			{
				return RejectSave(Error, TEXT("Clearance is incomplete while monsters or future spawns remain."));
			}
		}
		else if (Save.NextWaveIndex != 0 || !Save.PendingSpawns.IsEmpty() || !Save.SpawnReservations.IsEmpty())
		{
			return RejectSave(Error, TEXT("A legacy schedule cannot contain scenario spawn state."));
		}
	}
	if (Save.Version >= 4)
	{
		if (Save.FloorExperienceSixths < 0 || Save.FloorExperienceSixths % 6 != 0
			|| (!Save.bHasObjectives && ((Save.Version < 5 && Save.FloorExperienceSixths != 0) || Save.FloorPhase != EFloorPhase::Battle || Save.FloorTransitionRequest != EFloorTransitionRequest::None))
			|| !IsSaveEnumValid(Save.FloorPhase) || !IsSaveEnumValid(Save.FloorTransitionRequest)
			|| (Save.bHasObjectives && ((Save.Phase == EBattlePhase::Finished) == (Save.FloorPhase == EFloorPhase::Battle)))
			|| (Save.FloorTransitionRequest != EFloorTransitionRequest::None && Save.FloorPhase != EFloorPhase::Transition)
			|| (Save.FloorTransitionRequest == EFloorTransitionRequest::Continue && (Save.Result != EBattleResult::Victory || Save.Evacuation.Direction != EEvacuationDirection::Forward))
			|| (Save.FloorPhase == EFloorPhase::Transition && Save.FloorTransitionRequest == EFloorTransitionRequest::None && Save.Result != EBattleResult::Victory))
		{
			return RejectSave(Error, TEXT("The saved result phase, transition or XP pool is inconsistent."));
		}
		const FFloorResult Expected = MakeSavedFloorResult(Save);
		if (Save.FloorResult.GetMainRewardGold() < 0 || !FFloorResult::StaticStruct()->CompareScriptStruct(&Save.FloorResult, &Expected, 0))
		{
			return RejectSave(Error, TEXT("The frozen floor result does not match the final battle facts."));
		}
	}
	if (Save.Version == 5 && Save.bHasExpedition) { return RejectSave(Error, TEXT("Expedition save version 5 lacks town visit and goal transactions. Start a new game; the old save is unchanged.")); }
	if (Save.Version < 5 && Save.bHasExpedition) { return RejectSave(Error, TEXT("Legacy saves cannot contain persistent expedition data.")); }
	if (Save.bHasExpedition)
	{
		if (Save.Version < 5 || !Save.bHasObjectives || !UExpeditionSubsystem::ValidateState(Save.ExpeditionState, Error))
		{ return RejectSave(Error, TEXT("The expedition save schema or persistent state is invalid.")); }
		const FExpeditionState& E = Save.ExpeditionState.Expedition;
		if (E.ActiveFloorId != Save.FloorInstanceId || (Save.Phase == EBattlePhase::PlayerTurn && E.Phase != EExpeditionPhase::Battle)
			|| (bPreparation && E.Phase != EExpeditionPhase::Preparing)
			|| (Save.Phase == EBattlePhase::Finished && E.Phase != EExpeditionPhase::Result && E.Phase != EExpeditionPhase::Town)
			|| E.ParticipantIds.Num() != HeroIds.Num())
		{ return RejectSave(Error, TEXT("The battle and expedition floor do not match.")); }
		for (const FDungeonUnitSaveState& Unit : Save.Units)
		{
			if (Unit.Team != EUnitTeam::Hero) { continue; }
			const FHeroRecord* Hero = Save.ExpeditionState.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == Unit.HeroId; });
			if (Hero == nullptr || !E.ParticipantIds.Contains(Unit.HeroId) || Hero->Definition != Unit.Definition
				|| Hero->Level != Unit.Level || Hero->ExperienceSixths != Unit.ExperienceSixths || Hero->UnspentPoints != Unit.UnspentPoints
				|| Hero->OpenAbilitySlots != Unit.OpenAbilitySlots || Unit.Experience != Unit.ExperienceSixths / 6
				|| (E.Phase != EExpeditionPhase::Town && (Hero->Health != Unit.Health || Hero->bPermanentlyDead != !Unit.bAlive)))
			{ return RejectSave(Error, TEXT("The battle hero projection differs from its persistent record.")); }
			if (Unit.Definition.Get()->Progression)
			{
				const TArray<FUnitAbilityState> Expected = FHeroProgressionRules::BuildLoadout(*Hero);
				if (Expected.Num() != Unit.Abilities.Num()) { return RejectSave(Error, TEXT("Saved abilities differ from the equipped slots.")); }
				for (int32 Index = 0; Index < Expected.Num(); ++Index)
				{
					if (Expected[Index].Level != Unit.Abilities[Index].Level || !FResolvedAbility::StaticStruct()->CompareScriptStruct(&Expected[Index].Ability, &Unit.Abilities[Index].Ability, 0))
					{ return RejectSave(Error, TEXT("Saved ability parameters differ from acquired upgrades.")); }
				}
			}
		}
		if (Save.Phase == EBattlePhase::Finished && !FFloorResult::StaticStruct()->CompareScriptStruct(&Save.FloorResult, &E.Results.Last(), 0))
		{ return RejectSave(Error, TEXT("The frozen result and expedition commit differ.")); }
		if (Save.Cache.bOpened != E.CacheRewardIds.Contains(Save.Cache.RewardId))
		{ return RejectSave(Error, TEXT("Cache loot and its transaction marker differ.")); }
	}
	else if (Save.FloorResult.IsCommitted()) { return RejectSave(Error, TEXT("A committed result requires its persistent expedition.")); }
	return true;
}

bool UBattleSubsystem::RestoreSave(const UDungeonSaveGame& Save, ADungeonGridActor* InGrid, FString& Error)
{
	Error.Reset();
	if (bIsTransitioning || bApplyingAction || bRestoringSave || bCheckingBattleEnd || bNotifyingBattleEnd || !IsValid(InGrid) || InGrid->GetWorld() != GetWorld()
		|| GetWorld() == nullptr || Save.MapPackage != UGameplayStatics::GetCurrentLevelName(GetWorld(), true))
	{
		return RejectSave(Error, TEXT("The save cannot be restored in this world or battle phase."));
	}
	if (!ValidateSave(Save, Error))
	{
		return false;
	}
	UExpeditionSubsystem* SavedExpedition = nullptr;
	if (Save.bHasExpedition)
	{
		UGameInstance* Instance = GetWorld()->GetGameInstance();
		SavedExpedition = Instance != nullptr ? Instance->GetSubsystem<UExpeditionSubsystem>() : Expedition.Get();
		if (SavedExpedition == nullptr) { return RejectSave(Error, TEXT("The saved expedition requires a game instance subsystem.")); }
	}
	if (Save.bTownOnly) { return RejectSave(Error, TEXT("Load standalone town saves through UExpeditionSubsystem::LoadTown.")); }
	TGuardValue<bool> RestoreGuard(bRestoringSave, true);
	TStrongObjectPtr<UBattlefieldConfig> SavedConfig(Save.Battlefield.Get());
	TStrongObjectPtr<UFloorDefinition> SavedFloor(Save.Floor.Get());
	TArray<ADungeonUnit*> StagedUnits;
	StagedUnits.Reserve(Save.Units.Num());
	TArray<FDungeonUnitSaveState> RestoredUnits = Save.Units;
	if (Save.Version < 3)
	{
		for (FDungeonUnitSaveState& State : RestoredUnits)
		{
			State.Presence = State.bAlive ? EHeroBattlePresence::OnField : EHeroBattlePresence::Dead;
			if (State.Team == EUnitTeam::Hero) { State.HeroId = FGuid::NewGuid(); }
		}
	}
	for (const FDungeonUnitSaveState& State : RestoredUnits)
	{
		UUnitDefinition* Definition = State.Definition.LoadSynchronous();
		ADungeonUnit* Unit = GetWorld()->SpawnActorDeferred<ADungeonUnit>(Definition->UnitClass, FTransform::Identity,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Unit != nullptr)
		{
			StagedUnits.Add(Unit);
			Unit->SetActorHiddenInGame(true);
			Unit->SetActorEnableCollision(false);
			ApplySavedUnitState(*Unit, State);
			Unit->FinishSpawning(FTransform::Identity);
		}
		if (!IsValid(Unit))
		{
			for (ADungeonUnit* Staged : StagedUnits)
			{
				if (IsValid(Staged)) Staged->Destroy();
			}
			return RejectSave(Error, TEXT("A saved unit could not be created. The current battle is unchanged."));
		}
		// Construction scripts must not replace the saved values.
		ApplySavedUnitState(*Unit, State);
		if (Save.bHasExpedition && State.Team == EUnitTeam::Hero)
		{
			const FHeroRecord* Record = Save.ExpeditionState.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == State.HeroId; });
			if (Record) { Unit->ProgressionMaxHealth = Record->MaxHealth; Unit->ProgressionMovementBonus = Record->MovementBonus; }
		}
		if (AHeroUnit* Hero = Cast<AHeroUnit>(Unit)) { Hero->bHasProgressionBuild = Unit->Definition && Unit->Definition->Progression; }
		Unit->SetActorHiddenInGame(true);
		Unit->SetActorEnableCollision(false);
	}

	// All records and actors are ready. Replace the current battle now.
	ResetBattleState(SavedConfig.Get(), InGrid);
	InGrid->BuildFromConfig(SavedConfig.Get());
	Expedition = SavedExpedition;
	if (Expedition != nullptr) { Expedition->RestoreState(Save.ExpeditionState, Error); Expedition->ActiveBattle = this; }
	TurnNumber = Save.TurnNumber;
	CurrentWave = Save.CurrentWave;
	TotalWaves = Save.TotalWaves;
	NextUnitId = Save.NextUnitId;
	Random = Save.Random;
	Result = Save.Result;
	CurrentPhase = Save.Phase;
	bObjectivesInitialized = Save.bHasObjectives;
	Floor = SavedFloor.Get();
	FloorInstanceId = Save.FloorInstanceId;
	FloorExperienceSixths = Save.Version >= 4 ? Save.FloorExperienceSixths : 0;
	FloorResult = Save.Version >= 4 ? Save.FloorResult : FFloorResult();
	FloorPhase = Save.Version >= 4 ? Save.FloorPhase : EFloorPhase::Battle;
	FloorTransitionRequest = Save.Version >= 4 ? Save.FloorTransitionRequest : EFloorTransitionRequest::None;
	Objects = Save.Objects;
	Scenario = Save.Scenario;
	Cache = Save.Cache;
	Evacuation = Save.Evacuation;
	NextWaveIndex = Save.NextWaveIndex;
	NextSpawnOrder = Save.NextSpawnOrder;
	PendingSpawns = Save.PendingSpawns;
	SpawnReservations = Save.SpawnReservations;
	for (const FObjectiveObjectState& Object : Objects)
	{
		if (!Object.bDestroyed)
		{
			FGridObjectOccupant Occupant;
			Occupant.ObjectId = Object.ObjectId;
			InGrid->GetMutableModel().PlaceObject(Occupant, Object.Position);
		}
	}
	for (ADungeonUnit* Unit : StagedUnits)
	{
		Units.Add(Unit);
		Unit->SetGridPosition(Unit->GridPosition, InGrid->GridToWorld(Unit->GridPosition));
		if (Unit->IsOnField())
		{
			FGridOccupant Occupant;
			Occupant.Unit = Unit;
			Occupant.UnitId = Unit->UnitId;
			Occupant.Team = Unit->Team;
			InGrid->GetMutableModel().PlaceUnit(Occupant, Unit->GridPosition);
			Unit->SetActorHiddenInGame(false);
			Unit->SetActorEnableCollision(true);
			Unit->RefreshVisuals();
		}
		else if (Unit->Presence == EHeroBattlePresence::Evacuated)
		{
			Unit->MarkEvacuated();
		}
		else
		{
			Unit->MarkDead();
		}
	}

	// Send notifications only. Phase entry would reset actions and cooldowns.
	if (Save.Version < 4 && Save.Phase == EBattlePhase::Finished) { FreezeFloorResult(); }
	OnBattleStarted.Broadcast();
	for (const FObjectiveObjectState& Object : Objects) { OnObjectChanged.Broadcast(Object.ObjectId); }
	if (bObjectivesInitialized) { OnScenarioChanged.Broadcast(); }
	for (ADungeonUnit* Unit : Units)
	{
		OnUnitSpawned.Broadcast(Unit);
	}
	RebuildIntentViews();
	OnWaveChanged.Broadcast(CurrentWave, TotalWaves);
	OnPhaseChanged.Broadcast(EBattlePhase::None, CurrentPhase);
	if (CurrentPhase == EBattlePhase::PlayerTurn)
	{
		OnTurnStarted.Broadcast(TurnNumber);
	}
	else if (CurrentPhase == EBattlePhase::Finished)
	{
		OnBattleEnded.Broadcast(Result);
	}
	return true;
}

bool UBattleSubsystem::CommitProgressionState(const FExpeditionSaveState& Next, FString& Error)
{
	if (bApplyingAction || bIsTransitioning || bRestoringSave || bCheckingBattleEnd || bNotifyingBattleEnd
		|| !Expedition || CurrentPhase != EBattlePhase::Finished || !FloorResult.IsMainRewardEligible()
		|| Next.Expedition.Phase != EExpeditionPhase::Result || !UExpeditionSubsystem::ValidateState(Next, Error))
	{ Error = TEXT("Progression requires a committed successful floor."); return false; }
	UDungeonSaveGame* Save = NewObject<UDungeonSaveGame>();
	if (!CaptureSave(*Save, Error)) { return false; }
	Save->ExpeditionState = Next;
	for (FDungeonUnitSaveState& Unit : Save->Units)
	{
		if (Unit.Team != EUnitTeam::Hero) { continue; }
		const FHeroRecord* Hero = Next.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == Unit.HeroId; });
		if (!Hero) { Error = TEXT("Missing progression hero."); return false; }
		Unit.Health = Hero->Health; Unit.UnspentPoints = Hero->UnspentPoints;
		if (Unit.Definition.Get()->Progression) { Unit.Abilities = FHeroProgressionRules::BuildLoadout(*Hero); }
	}
	if (!ValidateSave(*Save, Error) || (bAutoSaveEnabled && !FDungeonSaveStorage::Save(AutoSaveSlot, *Save, Error))) { return false; }
	for (AHeroUnit* Hero : GetHeroes())
	{
		const FHeroRecord* Record = Next.Heroes.FindByPredicate([&](const FHeroRecord& H) { return H.HeroId == Hero->HeroId; });
		if (Record) { Hero->ApplyRecord(*Record); Hero->RefreshVisuals(); }
	}
	return true;
}
