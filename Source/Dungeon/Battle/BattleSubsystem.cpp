#include "Battle/BattleSubsystem.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleAction.h"
#include "Battle/BattlePhases.h"
#include "Data/BattleRulesConfig.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/UnitDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Units/DungeonUnit.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"
#include "Engine/World.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"

DEFINE_LOG_CATEGORY(LogDungeonBattle);

namespace
{
	int32 SumCooldowns(const ADungeonUnit& Unit)
	{
		int32 Sum = 0;
		for (const FUnitAbilityState& State : Unit.GetAbilities())
		{
			Sum += State.RemainingCooldown;
		}
		return Sum;
	}
}

bool UBattleSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBattleSubsystem::StartBattle(UBattlefieldConfig* InConfig, ADungeonGridActor* InGrid)
{
	if (bRestoringSave || bApplyingAction || bIsTransitioning || bCheckingBattleEnd || bNotifyingBattleEnd)
	{
		return;
	}
	if (InConfig == nullptr || InGrid == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("StartBattle: Config and Grid must be set."));
		return;
	}
	if (Expedition != nullptr) { UE_LOG(LogDungeonBattle, Warning, TEXT("StartBattle cannot replace an expedition floor.")); return; }
	ResetBattleState(InConfig, InGrid);
	OnBattleStarted.Broadcast();
	TransitionTo(EBattlePhase::Preparation);
}

void UBattleSubsystem::ResetBattleState(UBattlefieldConfig* InConfig, ADungeonGridActor* InGrid)
{
	// Прошлый бой: фаза сбрасывает свой таймер, юниты уничтожаются, их клетки освобождаются
	if (const TObjectPtr<UBattlePhase>* OldPhase = Phases.Find(CurrentPhase))
	{
		if (*OldPhase != nullptr)
		{
			(*OldPhase)->Exit(*this);
		}
	}
	for (ADungeonUnit* Unit : Units)
	{
		if (Unit != nullptr)
		{
			if (Grid != nullptr)
			{
				Grid->GetMutableModel().RemoveUnit(Unit->GridPosition);
			}
			Unit->Destroy();
		}
	}
	Units.Reset();
	if (Grid != nullptr)
	{
		for (const FObjectiveObjectState& Object : Objects) { Grid->GetMutableModel().RemoveObject(Object.Position); }
	}
	Objects.Reset();
	Scenario = FScenarioState();
	Floor = nullptr;
	Expedition = nullptr;
	Cache = FCacheState();
	Evacuation = FEvacuationState();
	FloorInstanceId.Invalidate();
	FloorResult = FFloorResult();
	FloorExperienceSixths = 0;
	FloorPhase = EFloorPhase::Battle;
	FloorTransitionRequest = EFloorTransitionRequest::None;
	PendingSpawns.Reset();
	SpawnReservations.Reset();
	NextWaveIndex = NextSpawnOrder = 0;
	bObjectivesInitialized = false;
	Phases.Reset();
	IntentViews.Reset();

	Config = InConfig;
	Grid = InGrid;
	Rules = InConfig->Rules != nullptr ? InConfig->Rules.Get() : GetMutableDefault<UBattleRulesConfig>();
	CurrentPhase = EBattlePhase::None;
	TurnNumber = 0;
	CurrentWave = 0;
	TotalWaves = InConfig->WaveCount;
	Result = EBattleResult::None;
	bIsTransitioning = false;
	bTransitionPending = false;
	bFinishPending = false;
	NextUnitId = 0;
	Random.Initialize(InConfig->RandomSeed != 0 ? InConfig->RandomSeed : FMath::RandRange(1, MAX_int32 - 1));

	const TSubclassOf<UBattlePhase> PhaseClasses[] = {
		UPreparationPhase::StaticClass(),
		UMonstersMovePhase::StaticClass(),
		UMonstersIntentPhase::StaticClass(),
		UPlayerTurnPhase::StaticClass(),
		UResolveIntentsPhase::StaticClass(),
		UWaveSpawnPhase::StaticClass(),
	};
	for (const TSubclassOf<UBattlePhase>& PhaseClass : PhaseClasses)
	{
		UBattlePhase* Phase = NewObject<UBattlePhase>(this, PhaseClass);
		Phases.Add(Phase->GetPhaseType(), Phase);
	}

}

EBattleActionResult UBattleSubsystem::TryExecute(UBattleAction* Action)
{
	if (bRestoringSave || bApplyingAction || bCheckingBattleEnd || bNotifyingBattleEnd)
	{
		return EBattleActionResult::InvalidPhase;
	}
	if (Action == nullptr)
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("TryExecute: Action is null."));
		return EBattleActionResult::InvalidUnit;
	}

	const EBattleActionResult CheckResult = Action->CanExecute(*this);
	if (CheckResult == EBattleActionResult::Success)
	{
		const bool bPlayerAction = IsPlayerTurn();
		{
			TGuardValue<bool> ActionGuard(bApplyingAction, true);
			Action->Execute(*this);
			TGuardValue<bool> EffectsCompleteGuard(bActionEffectsComplete, true);
			CheckBattleEnd();
		}
		if (bPlayerAction || IsBattleOver())
		{
			AutoSaveCheckpoint();
		}
	}
	return CheckResult;
}

void UBattleSubsystem::EndPlayerTurn()
{
	if (!bRestoringSave && !bApplyingAction && !bCheckingBattleEnd && IsPlayerTurn())
	{
		AdvancePhase();
	}
}

void UBattleSubsystem::AdvancePhase()
{
	if (bRestoringSave || bApplyingAction || bCheckingBattleEnd)
	{
		return;
	}
	if (Result != EBattleResult::None)
	{
		return; // бой завершён или завершается
	}
	if (bIsTransitioning)
	{
		bTransitionPending = true; // вызов из Enter(): флаг подхватит цикл в TransitionTo
		return;
	}

	const TObjectPtr<UBattlePhase>* Current = Phases.Find(CurrentPhase);
	if (Current == nullptr || *Current == nullptr)
	{
		return; // у фаз None и Finished нет объекта
	}
	TransitionTo((*Current)->GetNextPhase());
}

void UBattleSubsystem::TransitionTo(EBattlePhase Next)
{
	bIsTransitioning = true;
	SetPhase(Next);
	if (Next == EBattlePhase::Finished)
	{
		PublishBattleEnd();
	}
	while (bTransitionPending || bFinishPending)
	{
		if (bFinishPending)
		{
			bFinishPending = false;
			bTransitionPending = false;
			SetPhase(EBattlePhase::Finished);
			PublishBattleEnd();
			break;
		}
		bTransitionPending = false;
		const TObjectPtr<UBattlePhase>* Current = Phases.Find(CurrentPhase);
		if (Current == nullptr || *Current == nullptr)
		{
			break;
		}
		SetPhase((*Current)->GetNextPhase());
	}
	bIsTransitioning = false;
	if (CurrentPhase == EBattlePhase::PlayerTurn || CurrentPhase == EBattlePhase::Finished
		|| (CurrentPhase == EBattlePhase::Preparation && Floor && Floor->bRequirePreparationConfirmation))
	{
		AutoSaveCheckpoint();
	}
}

void UBattleSubsystem::SetPhase(EBattlePhase Next)
{
	const EBattlePhase OldPhase = CurrentPhase;

	if (const TObjectPtr<UBattlePhase>* Old = Phases.Find(OldPhase))
	{
		if (*Old != nullptr)
		{
			(*Old)->Exit(*this);
		}
	}

	CurrentPhase = Next;
	if (Expedition && Next != EBattlePhase::Preparation && Expedition->State.Expedition.Phase == EExpeditionPhase::Preparing)
	{
		Expedition->State.Expedition.Phase = EExpeditionPhase::Battle;
	}

	if (const TObjectPtr<UBattlePhase>* New = Phases.Find(Next))
	{
		if (*New != nullptr)
		{
			(*New)->Enter(*this);
		}
	}

	OnPhaseChanged.Broadcast(OldPhase, Next);
}

void UBattleSubsystem::FinishBattle(EBattleResult InResult)
{
	if (Result != EBattleResult::None || CurrentPhase == EBattlePhase::None)
	{
		return;
	}
	Result = InResult;
	FreezeFloorResult();
	ClearAllIntents();
	if (bIsTransitioning)
	{
		bFinishPending = true; // вызов из Enter(): цикл в TransitionTo завершит бой после текущего SetPhase
		return;
	}
	TransitionTo(EBattlePhase::Finished);
}

bool UBattleSubsystem::CheckBattleEnd()
{
	if (bRestoringSave || bCheckingBattleEnd || (bApplyingAction && !bActionEffectsComplete))
	{
		return IsBattleOver();
	}
	if (CurrentPhase == EBattlePhase::None || CurrentPhase == EBattlePhase::Finished)
	{
		return IsBattleOver();
	}
	if (IsBattleOver())
	{
		return true; // бой уже завершается
	}
	TGuardValue<bool> CheckingGuard(bCheckingBattleEnd, true);
	RefreshScenario();

	if (bObjectivesInitialized)
	{
		bool bHasOnFieldHero = false;
		bool bHasEvacuatedHero = false;
		for (const AHeroUnit* Hero : GetHeroes())
		{
			bHasOnFieldHero |= Hero->IsOnField();
			bHasEvacuatedHero |= Hero->IsAlive() && Hero->Presence == EHeroBattlePresence::Evacuated;
		}
		// TD 6.6: total loss has priority; tasks and monsters never end a scenario floor.
		if (!bHasOnFieldHero && !bHasEvacuatedHero) { FinishBattle(EBattleResult::Defeat); }
		else if (!bHasOnFieldHero)
		{
			FinishBattle(Evacuation.Direction == EEvacuationDirection::Forward ? EBattleResult::Victory : EBattleResult::Retreat);
		}
		return IsBattleOver();
	}
	// LegacyClearance keeps the prototype's wave-clearance victory condition.
	if (!HasLivingHeroes())
	{
		FinishBattle(EBattleResult::Defeat);
		return true;
	}
	if (GetLivingMonsters().IsEmpty() && CurrentWave >= TotalWaves)
	{
		FinishBattle(EBattleResult::Victory);
		return true;
	}
	return false;
}

void UBattleSubsystem::ConfigureAutoSave(const FString& SlotName, bool bEnabled)
{
	AutoSaveSlot = SlotName;
	bAutoSaveEnabled = bEnabled;
}

void UBattleSubsystem::AutoSaveCheckpoint()
{
	if (bAutoSaveEnabled && !bRestoringSave && !bApplyingAction && !bIsTransitioning)
	{
		SaveBattle();
	}
}

bool UBattleSubsystem::SaveBattle()
{
	if (bRestoringSave || bApplyingAction || bIsTransitioning)
	{
		LastSaveError = TEXT("The battle is changing. Wait for the action to finish.");
		return false;
	}
	UDungeonSaveGame* Save = NewObject<UDungeonSaveGame>();
	if (!CaptureSave(*Save, LastSaveError) || !FDungeonSaveStorage::Save(AutoSaveSlot, *Save, LastSaveError))
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("SaveBattle: %s"), *LastSaveError);
		return false;
	}
	return true;
}

bool UBattleSubsystem::LoadBattle(ADungeonGridActor* InGrid)
{
	if (bRestoringSave || bApplyingAction || bIsTransitioning)
	{
		LastSaveError = TEXT("The battle is changing. Wait for the action to finish.");
		return false;
	}
	UDungeonSaveGame* Save = FDungeonSaveStorage::Load(AutoSaveSlot, LastSaveError);
	if (Save == nullptr || !RestoreSave(*Save, InGrid, LastSaveError))
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("LoadBattle: %s"), *LastSaveError);
		return false;
	}
	return true;
}

ADungeonUnit* UBattleSubsystem::SpawnUnit(UUnitDefinition* Def, FIntPoint Coord, const FHeroRecord* Record)
{
	UWorld* World = GetWorld();
	if (World == nullptr || Grid == nullptr || Def == nullptr || Def->UnitClass == nullptr)
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADungeonUnit* Unit = World->SpawnActor<ADungeonUnit>(Def->UnitClass, FTransform(Grid->GridToWorld(Coord)), SpawnParams);
	if (Unit == nullptr)
	{
		return nullptr;
	}

	Unit->InitializeUnit(Def, Coord, NextUnitId);
	if (AHeroUnit* Hero = Cast<AHeroUnit>(Unit))
	{
		if (Record != nullptr) { Hero->ApplyRecord(*Record); }
		else { Hero->HeroId = FGuid::NewGuid(); } // Isolated legacy/debug battle identity.
	}

	FGridOccupant Occupant;
	Occupant.Unit = Unit;
	Occupant.Team = Unit->Team;
	Occupant.UnitId = Unit->UnitId;
	if (!Grid->GetMutableModel().PlaceUnit(Occupant, Coord))
	{
		Unit->Destroy();
		return nullptr;
	}

	// Номер расходуется только на юнита, который появился
	++NextUnitId;
	Unit->SetGridPosition(Coord, Grid->GridToWorld(Coord));
	Units.Add(Unit);
	OnUnitSpawned.Broadcast(Unit);
	return Unit;
}

void UBattleSubsystem::SpawnWave()
{
	if (Config == nullptr || Grid == nullptr)
	{
		return;
	}

	const FGridArea& Area = Config->MonsterSpawnArea;
	for (UMonsterDefinition* Def : Config->WaveComposition)
	{
		if (Def == nullptr)
		{
			UE_LOG(LogDungeonBattle, Warning, TEXT("WaveComposition: monster definition is not set."));
			continue;
		}

		// Свободные клетки пересчитываются для каждого монстра: предыдущий уже занял свою
		const FGridModel& Model = Grid->GetModel();
		TArray<FIntPoint> FreeTiles;
		for (int32 Y = Area.Top; Y < Area.Top + Area.Height; ++Y)
		{
			for (int32 X = Area.Left; X < Area.Left + Area.Width; ++X)
			{
				const FIntPoint Tile(X, Y);
				if (Model.IsPassable(Tile) && !Model.IsOccupied(Tile))
				{
					FreeTiles.Add(Tile);
				}
			}
		}
		if (FreeTiles.IsEmpty())
		{
			UE_LOG(LogDungeonBattle, Warning, TEXT("SpawnWave: no free passable tile in MonsterSpawnArea for %s, the monster does not appear."), *GetNameSafe(Def));
			continue;
		}

		const FIntPoint Tile = FreeTiles[Random.RandRange(0, FreeTiles.Num() - 1)];
		if (SpawnUnit(Def, Tile) == nullptr)
		{
			UE_LOG(LogDungeonBattle, Warning, TEXT("SpawnWave: could not spawn %s at (%d, %d)."), *GetNameSafe(Def), Tile.X, Tile.Y);
		}
	}
}

bool UBattleSubsystem::MoveUnitInternal(ADungeonUnit* Unit, FIntPoint To)
{
	if (!IsUnitOnField(Unit))
	{
		return false;
	}

	if (!Grid->GetMutableModel().MoveUnit(Unit->GridPosition, To))
	{
		return false;
	}
	Unit->SetGridPosition(To, Grid->GridToWorld(To));
	return true;
}

FBattleSimState UBattleSubsystem::MakeSimState() const
{
	FBattleSimState State;
	if (Grid != nullptr)
	{
		State.Grid = Grid->GetModel();
	}
	for (const ADungeonUnit* Unit : Units)
	{
		const FGridOccupant* Occupant = Unit != nullptr ? State.Grid.GetOccupant(Unit->GridPosition) : nullptr;
		if (Unit == nullptr || !Unit->IsOnField() || Occupant == nullptr || Occupant->UnitId != Unit->UnitId)
		{
			continue;
		}
		FSimUnit SimUnit;
		SimUnit.UnitId = Unit->UnitId;
		SimUnit.Team = Unit->Team;
		SimUnit.Position = Unit->GridPosition;
		SimUnit.Health = Unit->GetHealth();
		SimUnit.MaxHealth = Unit->GetMaxHealth();
		SimUnit.bAlive = true;
		SimUnit.Presence = Unit->Presence;
		SimUnit.Abilities = Unit->GetAbilities();
		if (const AMonsterUnit* Monster = Cast<AMonsterUnit>(Unit)) { SimUnit.Intent = Monster->Intent; }
		State.Units.Add(SimUnit);
	}
	for (const FObjectiveObjectState& Object : Objects)
	{
		if (!Object.bDestroyed) { State.Objects.Add(Object); }
	}
	State.Scenario = Scenario;
	State.bNoFutureSpawns = HasNoFutureSpawns();
	State.CollisionDamage = GetRules().CollisionDamage;
	return State;
}

bool UBattleSubsystem::GetSelectableTiles(const ADungeonUnit* Unit, int32 AbilityIndex, TArray<FIntPoint>& Out, const FAbilityUseOptions& Options) const
{
	Out.Reset();
	if (Unit == nullptr || !Unit->IsAlive() || !Unit->GetAbilities().IsValidIndex(AbilityIndex))
	{
		return false;
	}
	if (!Unit->GetAbilities()[AbilityIndex].Ability.Definition) { return false; }
	FAbilityRules::GetSelectableTiles(MakeSimState(), Unit->UnitId, Unit->GetAbilities()[AbilityIndex].Ability, Out, Options);
	return true;
}

bool UBattleSubsystem::PreviewAbility(const ADungeonUnit* Unit, int32 AbilityIndex, FIntPoint SelectedTile, FAbilityOutcome& Out, const FAbilityUseOptions& Options) const
{
	Out = FAbilityOutcome();
	if (Unit == nullptr || !Unit->IsAlive() || !Unit->GetAbilities().IsValidIndex(AbilityIndex))
	{
		return false;
	}

	const FBattleSimState Sim = MakeSimState();
	const FResolvedAbility& Ability = Unit->GetAbilities()[AbilityIndex].Ability;
	FAbilityCast Cast;
	if (!Ability.Definition || !FAbilityRules::MakeCast(Sim, Unit->UnitId, Ability, SelectedTile, Cast, Options))
	{
		return false;
	}
	return FAbilityRules::Preview(Sim, Ability, Cast, Out);
}

void UBattleSubsystem::ExecuteAbilityInternal(ADungeonUnit* Source, int32 AbilityIndex, const FAbilityCast& Cast)
{
	if (Source == nullptr || !Source->GetAbilities().IsValidIndex(AbilityIndex))
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ExecuteAbilityInternal: no source unit or ability index %d is out of range."), AbilityIndex);
		return;
	}

	// 1. Результат считают только правила способностей
	FBattleSimState Sim = MakeSimState();
	FAbilityOutcome Outcome;
	FAbilityRules::Simulate(Sim, Source->GetAbilities()[AbilityIndex].Ability, Cast, Outcome);

	// 2. Перезарядка и признак "использовал способность" у героя
	Source->StartCooldown(AbilityIndex, TurnNumber);
	if (Source->Team == EUnitTeam::Hero)
	{
		Source->MarkActed();
	}

	// 3. События результата
	OnAbilityStarted.Broadcast(Source, AbilityIndex);
	ApplyOutcome(Outcome);
	if (AHeroUnit* Hero = ::Cast<AHeroUnit>(Source); Hero && Grid)
	{
		Hero->PlayAbilityContact(AbilityIndex, Cast, *Grid);
	}
	else if (AMonsterUnit* Monster = ::Cast<AMonsterUnit>(Source); Monster && Grid)
	{
		Monster->PlayStrike(AbilityIndex, Grid->GridToWorld(Cast.TargetPoint) - Grid->GridToWorld(Cast.SourcePosition));
	}

	// 4.
	OnUnitChanged.Broadcast(Source);
	OnAbilityUsed.Broadcast(Source, AbilityIndex, Cast.TargetPoint);

	// 5. Конец боя проверяет TryExecute после Execute действия
	RebuildIntentViews();
}

void UBattleSubsystem::ApplyOutcome(const FAbilityOutcome& Outcome)
{
	for (const FAbilityEvent& Event : Outcome.Events)
	{
		const FBattleTargetRef Target = Event.GetTarget();
		if (Target.Kind == EBattleTargetKind::Object)
		{
			FObjectiveObjectState* Object = Objects.FindByPredicate([Target](const FObjectiveObjectState& Entry) { return Entry.ObjectId == Target.Id; });
			if (Object == nullptr || Object->bDestroyed) { continue; }
			if (Event.Type == EAbilityEventType::Damage)
			{
				const int32 PreviousHealth = Object->Health;
				Object->Health = FMath::Max(0, Object->Health - Event.Amount);
				if (Object->Health < PreviousHealth) { OnObjectDamaged.Broadcast(Target.Id, PreviousHealth - Object->Health); }
				OnObjectChanged.Broadcast(Target.Id);
			}
			else if (Event.Type == EAbilityEventType::ObjectDestroyed)
			{
				Object->Health = 0;
				Object->bDestroyed = true;
				Object->bDamageable = false;
				if (Grid != nullptr) { Grid->GetMutableModel().RemoveObject(Object->Position); }
				OnObjectDestroyed.Broadcast(Target.Id);
				OnObjectChanged.Broadcast(Target.Id);
			}
			continue;
		}
		ADungeonUnit* Unit = FindUnitById(Target.Id);
		if (Unit == nullptr)
		{
			UE_LOG(LogDungeonBattle, Error, TEXT("ApplyOutcome: no unit with UnitId %d, the event is skipped."), Event.UnitId);
			continue;
		}

		switch (Event.Type)
		{
		case EAbilityEventType::Damage:
		{
			const int32 PreviousHealth = Unit->GetHealth();
			Unit->SetHealth(Unit->GetHealth() - Event.Amount);
			if (Unit->GetHealth() < PreviousHealth) { OnUnitDamaged.Broadcast(Unit, PreviousHealth - Unit->GetHealth(), Event.bCollision); }
			OnUnitChanged.Broadcast(Unit);
			break;
		}
		case EAbilityEventType::Heal:
			Unit->SetHealth(Unit->GetHealth() + Event.Amount);
			OnUnitChanged.Broadcast(Unit);
			break;
		case EAbilityEventType::Push:
		case EAbilityEventType::SourceMove:
		{
			// Симуляция и бой совпадают, поэтому перемещение не должно проваливаться
			const FIntPoint From = Unit->GridPosition;
			if (!MoveUnitInternal(Unit, Event.To))
			{
				UE_LOG(LogDungeonBattle, Error, TEXT("ApplyOutcome: could not move unit %d from (%d, %d) to (%d, %d), the event is skipped."),
					Event.UnitId, From.X, From.Y, Event.To.X, Event.To.Y);
				break;
			}
			OnUnitMoved.Broadcast(Unit, From, Event.To);
			break;
		}
		case EAbilityEventType::Collision:
			// Изменений нет: событие нужно предпросмотру
			break;
		case EAbilityEventType::Death:
			KillUnit(Unit, Event.GetOtherTarget().Kind == EBattleTargetKind::Unit ? FindUnitById(Event.GetOtherTarget().Id) : nullptr);
			break;
		}
	}
	if (Outcome.bScenarioChanged)
	{
		Scenario = Outcome.ScenarioAfter;
		OnScenarioChanged.Broadcast();
	}
}

void UBattleSubsystem::KillUnit(ADungeonUnit* Unit, ADungeonUnit* Killer)
{
	if (Unit == nullptr || !Unit->IsAlive())
	{
		return;
	}

	if (Grid != nullptr)
	{
		Grid->GetMutableModel().RemoveUnit(Unit->GridPosition);
	}
	Unit->MarkDead(true);

	if (AMonsterUnit* Monster = Cast<AMonsterUnit>(Unit))
	{
		ClearIntent(Monster);
		// Once per monster death, independent of the source. No last-hit award.
		FloorExperienceSixths += int64(FMath::Max(0, Monster->GetExperienceReward())) * 6;
	}

	OnUnitDied.Broadcast(Unit, Killer);
	OnUnitChanged.Broadcast(Unit);
}

void UBattleSubsystem::SetIntent(AMonsterUnit* Monster, const FMonsterIntent& Intent)
{
	if (Monster == nullptr)
	{
		return;
	}
	FMonsterIntent Active = Intent;
	Active.bActive = true;
	Monster->SetIntent(Active);
}

void UBattleSubsystem::ClearIntent(AMonsterUnit* Monster)
{
	if (Monster != nullptr)
	{
		Monster->ClearIntent();
	}
}

void UBattleSubsystem::ClearAllIntents()
{
	for (ADungeonUnit* Unit : Units)
	{
		if (AMonsterUnit* Monster = Cast<AMonsterUnit>(Unit))
		{
			Monster->ClearIntent();
		}
	}
	// Показанные намерения больше не соответствуют монстрам. Делегат вызывает RebuildIntentViews
	IntentViews.Reset();
}

bool UBattleSubsystem::GetIntentCast(const AMonsterUnit* Monster, FAbilityCast& Out) const
{
	if (Monster == nullptr || !Monster->IsAlive() || !Monster->HasIntent()
		|| !Monster->GetAbilities().IsValidIndex(Monster->Intent.AbilityIndex))
	{
		return false;
	}
	return FAbilityRules::MakeIntentCast(MakeSimState(), Monster->UnitId,
		Monster->GetAbilities()[Monster->Intent.AbilityIndex].Ability, Monster->Intent, Out);
}

void UBattleSubsystem::RebuildIntentViews()
{
	IntentViews.Reset();

	// Живые монстры с намерением по номеру порядка; при равенстве - в порядке появления
	TArray<AMonsterUnit*> Monsters = GetLivingMonsters();
	Monsters.RemoveAll([](const AMonsterUnit* Monster) { return !Monster->HasIntent(); });
	Monsters.StableSort([](const AMonsterUnit& A, const AMonsterUnit& B) { return A.Intent.Order < B.Intent.Order; });

	const FBattleSimState Sim = MakeSimState();
	for (AMonsterUnit* Monster : Monsters)
	{
		FIntentView View;
		View.Monster = Monster;
		View.Order = Monster->Intent.Order;
		if (!GetIntentCast(Monster, View.Cast))
		{
			Monster->PrepareStrike(FVector::ZeroVector);
			continue;
		}
		if (Grid)
		{
			Monster->PrepareStrike(Grid->GridToWorld(View.Cast.TargetPoint) - Grid->GridToWorld(View.Cast.SourcePosition));
		}
		const FResolvedAbility& Ability = Monster->GetAbilities()[Monster->Intent.AbilityIndex].Ability;
		const FAbilityCast& IntentCast = View.Cast;

		// Число на клетке - оценка намерения, а не предпросмотр: сумма урона эффектов по частям области
		// без фильтра целей и урона столкновения. Запись есть для каждой клетки области, в том числе с уроном 0
		// (на ней действуют другие эффекты: смещение, лечение)
		for (const FIntPoint& Tile : IntentCast.Area.GetAllTiles())
		{
			const int32 Damage = FAbilityRules::GetAreaDamage(Ability, IntentCast.Area, Tile);
			FIntentTileDamage Entry;
			Entry.Tile = Tile;
			Entry.Damage = Damage;
			View.TileDamage.Add(Entry);
		}

		// Стрелки смещения
		for (const FAbilityEffect& Effect : Ability.Effects)
		{
			if (Effect.Type != EAbilityEffectType::Push || Effect.PushDistance <= 0)
			{
				continue;
			}
			if (Effect.PushDirection == EPushDirection::AbilityDirection)
			{
				if (IntentCast.Direction != EGridDirection::None)
				{
					FIntentPushMark Mark;
					Mark.Tile = IntentCast.TargetPoint;
					Mark.Direction = IntentCast.Direction;
					View.PushMarks.Add(Mark);
				}
				continue;
			}

			TArray<FIntPoint> PartTiles;
			IntentCast.Area.GetTiles(Effect.AreaPart, PartTiles);
			for (const FIntPoint& Tile : PartTiles)
			{
				if (Sim.FindUnitAt(Tile) == nullptr)
				{
					continue;
				}
				const FIntPoint Step = FAbilityRules::GetPushStep(Effect.PushDirection, IntentCast.SourcePosition, IntentCast.TargetPoint, Tile);
				if (Step != FIntPoint::ZeroValue)
				{
					FIntentPushMark Mark;
					Mark.Tile = Tile;
					Mark.Direction = FAbilityRules::GetDirection(Tile, Tile + Step);
					View.PushMarks.Add(Mark);
				}
			}
		}

		// Каждое намерение считается отдельно, без учёта других намерений
		FAbilityRules::Preview(Sim, Ability, IntentCast, View.Preview, false);
		IntentViews.Add(View);
	}

	OnIntentsChanged.Broadcast();
}

void UBattleSubsystem::TickCooldowns()
{
	for (ADungeonUnit* Unit : Units)
	{
		if (Unit == nullptr || !Unit->IsOnField())
		{
			continue;
		}
		const int32 Before = SumCooldowns(*Unit);
		Unit->TickCooldowns(TurnNumber);
		if (SumCooldowns(*Unit) != Before)
		{
			OnUnitChanged.Broadcast(Unit);
		}
	}
}

const UBattleRulesConfig& UBattleSubsystem::GetRules() const
{
	return Rules != nullptr ? *Rules : *GetDefault<UBattleRulesConfig>();
}

TArray<AHeroUnit*> UBattleSubsystem::GetHeroes() const
{
	TArray<AHeroUnit*> Heroes;
	for (ADungeonUnit* Unit : Units)
	{
		if (AHeroUnit* Hero = Cast<AHeroUnit>(Unit))
		{
			Heroes.Add(Hero);
		}
	}
	return Heroes;
}

TArray<AMonsterUnit*> UBattleSubsystem::GetLivingMonsters() const
{
	TArray<AMonsterUnit*> Monsters;
	for (ADungeonUnit* Unit : Units)
	{
		if (AMonsterUnit* Monster = Cast<AMonsterUnit>(Unit))
		{
			if (Monster->IsAlive())
			{
				Monsters.Add(Monster);
			}
		}
	}
	return Monsters;
}

bool UBattleSubsystem::HasLivingHeroes() const
{
	for (const ADungeonUnit* Unit : Units)
	{
		if (Unit != nullptr && Unit->Team == EUnitTeam::Hero && Unit->IsAlive())
		{
			return true;
		}
	}
	return false;
}

ADungeonUnit* UBattleSubsystem::FindUnitById(int32 UnitId) const
{
	for (ADungeonUnit* Unit : Units)
	{
		if (Unit != nullptr && Unit->UnitId == UnitId)
		{
			return Unit;
		}
	}
	return nullptr;
}

bool UBattleSubsystem::ConfirmPreparation()
{
	if (CurrentPhase != EBattlePhase::Preparation || bIsTransitioning || bRestoringSave || bApplyingAction) { return false; }
	AdvancePhase(); return true;
}
