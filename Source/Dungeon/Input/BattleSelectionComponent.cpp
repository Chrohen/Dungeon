#include "Input/BattleSelectionComponent.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Battle/InteractAction.h"
#include "Battle/EvacuateAction.h"
#include "Engine/World.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "Grid/GridPathfinder.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

struct UBattleSelectionComponent::FNotifyScope
{
	explicit FNotifyScope(UBattleSelectionComponent& InOwner)
		: Owner(InOwner)
	{
		++Owner.NotifyDepth;
	}

	~FNotifyScope()
	{
		if (--Owner.NotifyDepth == 0)
		{
			Owner.NotifyIfChanged();
		}
	}

	UBattleSelectionComponent& Owner;
};

UBattleSelectionComponent::UBattleSelectionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

AHeroUnit* UBattleSelectionComponent::GetSelectedHero() const
{
	return SelectedHero.Get();
}

void UBattleSelectionComponent::BeginPlay()
{
	Super::BeginPlay();

	UBattleSubsystem* Battle = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (Battle == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("UBattleSelectionComponent::BeginPlay: UBattleSubsystem is not available."));
		return;
	}

	BoundBattle = Battle;
	Battle->OnPhaseChanged.AddDynamic(this, &UBattleSelectionComponent::OnPhaseChanged);
	Battle->OnUnitMoved.AddDynamic(this, &UBattleSelectionComponent::OnUnitMoved);
	Battle->OnUnitDied.AddDynamic(this, &UBattleSelectionComponent::OnUnitDied);
	Battle->OnHeroEvacuated.AddDynamic(this, &UBattleSelectionComponent::OnHeroEvacuated);
	Battle->OnIntentsChanged.AddDynamic(this, &UBattleSelectionComponent::OnIntentsChanged);
	Battle->OnBattleStarted.AddDynamic(this, &UBattleSelectionComponent::OnBattleStarted);

	// Бой мог начаться раньше, чем создан компонент
	if (Battle->IsPlayerTurn())
	{
		FNotifyScope Scope(*this);
		State = ESelectionState::Idle;
	}
}

void UBattleSelectionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UBattleSubsystem* Battle = GetBattle())
	{
		Battle->OnPhaseChanged.RemoveDynamic(this, &UBattleSelectionComponent::OnPhaseChanged);
		Battle->OnUnitMoved.RemoveDynamic(this, &UBattleSelectionComponent::OnUnitMoved);
		Battle->OnUnitDied.RemoveDynamic(this, &UBattleSelectionComponent::OnUnitDied);
		Battle->OnHeroEvacuated.RemoveDynamic(this, &UBattleSelectionComponent::OnHeroEvacuated);
		Battle->OnIntentsChanged.RemoveDynamic(this, &UBattleSelectionComponent::OnIntentsChanged);
		Battle->OnBattleStarted.RemoveDynamic(this, &UBattleSelectionComponent::OnBattleStarted);
	}
	BoundBattle.Reset();

	Super::EndPlay(EndPlayReason);
}

void UBattleSelectionComponent::HandleSelect(const FCursorTarget& Target)
{
	FNotifyScope Scope(*this);
	if (State == ESelectionState::Locked || State == ESelectionState::ConfirmEvacuation)
	{
		return;
	}
	// Если выбранный герой исчез, состояние становится Idle, и ввод обрабатывается как в Idle
	ValidateSelection();

	ADungeonUnit* Unit = Target.Unit.Get();
	if (AHeroUnit* Hero = Cast<AHeroUnit>(Unit))
	{
		SelectHeroByInput(Hero);
	}
	else if (Unit != nullptr && State == ESelectionState::HeroSelected)
	{
		// Монстр: выбор другого объекта снимает выбор героя. В Aiming это промах, прицеливание остаётся
		ClearSelection();
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	}
	// Клетка без юнита или вне поля ничего не меняет
}

void UBattleSelectionComponent::HandleConfirm(const FCursorTarget& Target)
{
	FNotifyScope Scope(*this);
	if ((State != ESelectionState::HeroSelected && !IsActionMode()) || !Target.bOnGrid || !ValidateSelection())
	{
		return;
	}

	UBattleSubsystem* Battle = GetBattle();
	if (Battle == nullptr)
	{
		return;
	}

	if (State == ESelectionState::HeroSelected)
	{
		UMoveAction* Action = NewObject<UMoveAction>(GetTransientPackage());
		Action->Unit = SelectedHero.Get();
		Action->Target = Target.Tile;

		// При Success подсветку снимает OnUnitMoved. При ошибке ничего не меняется
		const EBattleActionResult CommandResult = Battle->TryExecute(Action);
		OnGridCommandResult.Broadcast(CommandResult);
		const bool bAccepted = CommandResult == EBattleActionResult::Success;
		UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		return;
	}

	if (State == ESelectionState::ConfirmEvacuation) { return; }
	if (State == ESelectionState::Evacuating)
	{
		if (Target.Tile != SelectedHero->GridPosition)
		{
			OnGridCommandResult.Broadcast(EBattleActionResult::InvalidEvacuationZone);
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
			return;
		}
		const EEvacuationDirection Direction = Battle->GetEvacuationDirectionAt(Target.Tile);
		if (Battle->GetEvacuationState().Direction == EEvacuationDirection::None)
		{
			const EBattleActionResult CommandResult = Battle->BuildEvacuationConfirmation(SelectedHero.Get(), Direction, PendingEvacuation);
			OnGridCommandResult.Broadcast(CommandResult);
			if (CommandResult == EBattleActionResult::Success)
			{
				State = ESelectionState::ConfirmEvacuation;
				UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
			}
			else { UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject); }
			return;
		}
		UEvacuateAction* Evacuate = NewObject<UEvacuateAction>();
		Evacuate->Unit = SelectedHero.Get(); Evacuate->Direction = Direction;
		const EBattleActionResult CommandResult = Battle->TryExecute(Evacuate);
		OnGridCommandResult.Broadcast(CommandResult);
		const bool bAccepted = CommandResult == EBattleActionResult::Success;
		UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		return;
	}
	if (State == ESelectionState::Interacting)
	{
		const FGridObjectOccupant* Object = Battle->GetGrid()->GetModel().GetObjectOccupant(Target.Tile);
		if (Object == nullptr)
		{
			OnGridCommandResult.Broadcast(EBattleActionResult::InvalidObject);
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
			return;
		}
		UInteractAction* Interact = NewObject<UInteractAction>();
		Interact->Unit = SelectedHero.Get(); Interact->ObjectId = Object->ObjectId;
		const EBattleActionResult CommandResult = Battle->TryExecute(Interact);
		OnGridCommandResult.Broadcast(CommandResult);
		const bool bAccepted = CommandResult == EBattleActionResult::Success;
		UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		if (bAccepted && State == ESelectionState::Interacting)
		{
			LeaveActionMode(); RefreshReachable(); RefreshHover();
		}
		return;
	}
	// Aiming: только клетка из CachedTargetable, остальные клики - промах
	if (!CachedTargetable.Contains(Target.Tile))
	{
		OnGridCommandResult.Broadcast(EBattleActionResult::InvalidTarget);
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	if (!IsAbilityAvailable(SelectedAbility))
	{
		OnGridCommandResult.Broadcast(!SelectedHero->CanAct() ? EBattleActionResult::AlreadyActed
			: SelectedHero->GetAbilities().IsValidIndex(SelectedAbility) && !SelectedHero->GetAbilities()[SelectedAbility].IsReady()
				? EBattleActionResult::OnCooldown : EBattleActionResult::InvalidAbility);
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	const auto& Traits = SelectedHero->GetAbilities()[SelectedAbility].Ability.Traits;
	if (!bAbilityTargetLocked && (Traits.bChooseAreaSubset || Traits.bFollowUpOnKill || Traits.bChooseDashStop
		|| Traits.bChooseDamageOrPush || Traits.bChoosePushDirection || Traits.bChoosePushDistance))
	{
		AbilityTarget = Target.Tile; bAbilityTargetLocked = true;
		OnGridCommandResult.Broadcast(EBattleActionResult::Success);
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
		RefreshHover(); OnSelectionChanged.Broadcast(State, SelectedHero.Get(), SelectedAbility); return;
	}
	if (bAbilityTargetLocked && Target.Tile != AbilityTarget)
	{
		OnGridCommandResult.Broadcast(EBattleActionResult::InvalidTarget);
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	UUseAbilityAction* Action = NewObject<UUseAbilityAction>(GetTransientPackage());
	Action->Unit = SelectedHero.Get();
	Action->AbilityIndex = SelectedAbility;
	Action->SelectedTile = Target.Tile;
	Action->Options = SelectedUseOptions;

	const EBattleActionResult Result = Battle->TryExecute(Action);
	OnGridCommandResult.Broadcast(Result);
	UDungeonAudioSubsystem::Play(this, Result == EBattleActionResult::Success ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);

	// Способность могла завершить бой (OnPhaseChanged -> Locked) или убить героя (OnUnitDied -> Idle):
	// тогда прежних переходов уже нет
	if (State != ESelectionState::Aiming || Result != EBattleActionResult::Success)
	{
		return;
	}
	// GDD: если герой не ходил, снова видны клетки перемещения (ExitAiming вызывает RefreshReachable)
	ExitAiming();
}

void UBattleSelectionComponent::HandleCancel()
{
	if (const auto* Battle = GetBattle())
	{
		for (auto Unit : Battle->GetUnits())
		{
			if (auto* Hero = Cast<AHeroUnit>(Unit)) Hero->SkipAbilityContact();
		}
	}
	FNotifyScope Scope(*this);
	if (!ValidateSelection())
	{
		return;
	}
	if (IsActionMode())
	{
		LeaveActionMode(); RefreshReachable(); RefreshHover();
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	}
	else if (State == ESelectionState::HeroSelected)
	{
		ClearSelection();
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	}
}

void UBattleSelectionComponent::HandleHover(const FCursorTarget& Target)
{
	FNotifyScope Scope(*this);
	ValidateSelection();

	// 1. Слой Hover - во всех состояниях
	UGridHighlightComponent* Highlight = GetHighlight();
	if (Highlight != nullptr)
	{
		if (Target.bOnGrid)
		{
			Highlight->SetHoveredTile(Target.Tile);
		}
		else
		{
			Highlight->SetHoveredTile(TOptional<FIntPoint>());
		}
	}

	// 2. Сменился юнит под курсором
	const bool bUnitChanged = LastHover.Unit != Target.Unit || LastHover.ObjectId != Target.ObjectId;
	LastHover = Target;
	if (bUnitChanged)
	{
		OnHoveredUnitChanged.Broadcast(Target.Unit.Get());
	}

	UBattleSubsystem* Battle = GetBattle();
	UBattleOverlayComponent* Overlay = GetOverlay();
	if (Overlay == nullptr || Battle == nullptr)
	{
		return;
	}

	// 3. Прицеливание: предпросмотр на допустимой клетке. Фокус намерений не меняется (TD 13, п. 8)
	if (State == ESelectionState::Aiming)
	{
		AHeroUnit* Hero = SelectedHero.Get();
		FAbilityOutcome Outcome;
		if (Hero != nullptr && (bAbilityTargetLocked || Target.bOnGrid) && CachedTargetable.Contains(bAbilityTargetLocked ? AbilityTarget : Target.Tile)
			&& Battle->PreviewAbility(Hero, SelectedAbility, bAbilityTargetLocked ? AbilityTarget : Target.Tile, Outcome, SelectedUseOptions))
		{
			const bool bProjectile = Hero->GetAbilities().IsValidIndex(SelectedAbility)
				&& Hero->GetAbilities()[SelectedAbility].Ability.Targeting.Trajectory == ETrajectory::Projectile;
			Overlay->ShowAbilityPreview(Outcome, bProjectile);
		}
		else
		{
			Overlay->ClearAbilityPreview();
		}
		return;
	}

	// 4. Idle и HeroSelected в PlayerTurn: фокус намерения. 5. Locked: только пункты 1-2
	if ((State == ESelectionState::Idle || State == ESelectionState::HeroSelected) && Battle->IsPlayerTurn())
	{
		AMonsterUnit* Monster = Cast<AMonsterUnit>(Target.Unit.Get());
		if (Monster != nullptr && Monster->IsAlive() && Monster->HasIntent())
		{
			Overlay->SetFocus(Monster, {});
			return;
		}
		if (Target.bOnGrid)
		{
			const bool bUnderThreat = Battle->GetIntentViews().ContainsByPredicate([&Target](const FIntentView& View)
			{
				return View.Cast.Area.Contains(Target.Tile, EAreaPart::All);
			});
			if (bUnderThreat)
			{
				Overlay->SetFocus(nullptr, Target.Tile);
				return;
			}
		}
		Overlay->SetFocus(nullptr, {});
	}
}

void UBattleSelectionComponent::SelectAbility(int32 Index)
{
	FNotifyScope Scope(*this);
	if ((State != ESelectionState::HeroSelected && State != ESelectionState::Aiming) || !ValidateSelection())
	{
		return;
	}

	// Кнопка выбранной способности отменяет прицеливание
	if (State == ESelectionState::Aiming && Index == SelectedAbility)
	{
		ExitAiming();
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
		return;
	}
	if (!IsAbilityAvailable(Index))
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}

	if (State == ESelectionState::Aiming)
	{
		LeaveActionMode();
	}
	EnterAiming(Index);
	UDungeonAudioSubsystem::Play(this, State == ESelectionState::Aiming ? EDungeonSound::UISelect : EDungeonSound::UIReject);
}

void UBattleSelectionComponent::SelectHeroFromCard(AHeroUnit* Hero)
{
	FNotifyScope Scope(*this);
	if (State == ESelectionState::Locked || State == ESelectionState::ConfirmEvacuation || !IsValid(Hero) || !Hero->IsOnField())
	{
		return;
	}
	ValidateSelection();
	SelectHeroByInput(Hero);
}

void UBattleSelectionComponent::SelectHero(AHeroUnit* Hero)
{
	FNotifyScope Scope(*this);
	const UBattleSubsystem* Battle = GetBattle();
	if (State == ESelectionState::Locked || Battle == nullptr || !Battle->IsUnitOnField(Hero))
	{
		return;
	}
	if (SelectedHero.IsValid() || IsActionMode())
	{
		ClearSelection();
	}

	SelectedHero = Hero;
	State = ESelectionState::HeroSelected;
	Hero->SetSelected(true);
	RefreshReachable();
}

void UBattleSelectionComponent::ClearSelection()
{
	FNotifyScope Scope(*this);
	if (IsActionMode())
	{
		LeaveActionMode();
	}
	if (AHeroUnit* Hero = SelectedHero.Get())
	{
		Hero->SetSelected(false);
	}
	SelectedHero.Reset();
	CachedReachable = FReachableArea();

	if (UGridHighlightComponent* Highlight = GetHighlight())
	{
		Highlight->ClearReachable();
	}

	if (State == ESelectionState::HeroSelected)
	{
		State = ESelectionState::Idle;
	}
}

void UBattleSelectionComponent::EnterAiming(int32 Index)
{
	FNotifyScope Scope(*this);
	UBattleSubsystem* Battle = GetBattle();
	AHeroUnit* Hero = SelectedHero.Get();
	if (State != ESelectionState::HeroSelected || Battle == nullptr || Hero == nullptr)
	{
		return;
	}
	TArray<FIntPoint> Targetable;
	if (!Battle->GetSelectableTiles(Hero, Index, Targetable))
	{
		return;
	}

	State = ESelectionState::Aiming;
	SelectedAbility = Index;
	SelectedUseOptions = {};
	bAbilityTargetLocked = false;
	CachedReachable = FReachableArea();
	CachedTargetable = MoveTemp(Targetable);

	// GDD: подсветка клеток для перемещения скрывается
	if (UGridHighlightComponent* Highlight = GetHighlight())
	{
		Highlight->ClearReachable();
		Highlight->SetLayerTiles(EGridHighlightLayer::Targetable, CachedTargetable);
	}
	RefreshHover();
}

void UBattleSelectionComponent::ExitAiming()
{
	FNotifyScope Scope(*this);
	if (State != ESelectionState::Aiming)
	{
		return;
	}
	LeaveActionMode();
	RefreshReachable();
	RefreshHover();
}

bool UBattleSelectionComponent::SetAbilityUseOptions(const FAbilityUseOptions& Options)
{
	UBattleSubsystem* Battle = GetBattle();
	if (State != ESelectionState::Aiming || !Battle || !IsAbilityAvailable(SelectedAbility)) { return false; }
	TArray<FIntPoint> Targetable;
	if (!Battle->GetSelectableTiles(SelectedHero.Get(), SelectedAbility, Targetable, Options) || Targetable.IsEmpty()) { return false; }
	if (bAbilityTargetLocked && !Targetable.Contains(AbilityTarget)) { return false; }
	SelectedUseOptions = Options;
	CachedTargetable = MoveTemp(Targetable);
	if (UGridHighlightComponent* Highlight = GetHighlight()) { Highlight->SetLayerTiles(EGridHighlightLayer::Targetable, CachedTargetable); }
	RefreshHover();
	OnSelectionChanged.Broadcast(State, SelectedHero.Get(), SelectedAbility);
	return true;
}

bool UBattleSelectionComponent::CanSetAbilityUseOptions(const FAbilityUseOptions& Options) const
{
	const auto* Battle = GetBattle();
	if (State != ESelectionState::Aiming || !Battle || !IsAbilityAvailable(SelectedAbility)) { return false; }
	TArray<FIntPoint> Tiles;
	return Battle->GetSelectableTiles(SelectedHero.Get(), SelectedAbility, Tiles, Options) && !Tiles.IsEmpty()
		&& (!bAbilityTargetLocked || Tiles.Contains(AbilityTarget));
}

bool UBattleSelectionComponent::CanConfirmAbilityTarget() const
{
	return bAbilityTargetLocked && CanSetAbilityUseOptions(SelectedUseOptions);
}

void UBattleSelectionComponent::LeaveActionMode()
{
	FNotifyScope Scope(*this);
	if (!IsActionMode())
	{
		return;
	}
	if (UGridHighlightComponent* Highlight = GetHighlight())
	{
		Highlight->ClearLayer(EGridHighlightLayer::Targetable);
	}
	if (UBattleOverlayComponent* Overlay = GetOverlay())
	{
		Overlay->ClearAbilityPreview();
	}
	CachedTargetable.Reset();
	PendingEvacuation = FEvacuationConfirmation();
	SelectedAbility = INDEX_NONE;
	SelectedUseOptions = {};
	bAbilityTargetLocked = false;
	State = ESelectionState::HeroSelected;
}

void UBattleSelectionComponent::RefreshReachable()
{
	if (State != ESelectionState::HeroSelected || !ValidateSelection())
	{
		return;
	}

	AHeroUnit* Hero = SelectedHero.Get();
	UBattleSubsystem* Battle = GetBattle();
	const ADungeonGridActor* Grid = Battle != nullptr ? Battle->GetGrid() : nullptr;
	UGridHighlightComponent* Highlight = GetHighlight();

	if (Hero->IsAlive() && Hero->CanMove() && Grid != nullptr)
	{
		FPathQuery Query;
		Query.Origin = Hero->GridPosition;
		Query.MovePoints = Hero->GetMovePoints();
		Query.Team = Hero->Team;
		CachedReachable = FGridPathfinder::ComputeReachable(Grid->GetModel(), Query);
		if (Highlight != nullptr)
		{
			Highlight->ShowReachable(CachedReachable.GetDestinations());
		}
	}
	else
	{
		CachedReachable = FReachableArea();
		if (Highlight != nullptr)
		{
			Highlight->ClearReachable();
		}
	}
}

void UBattleSelectionComponent::RefreshHover()
{
	HandleHover(LastHover);
}

void UBattleSelectionComponent::OnPhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase)
{
	FNotifyScope Scope(*this);
	if (NewPhase == EBattlePhase::PlayerTurn)
	{
		if (State == ESelectionState::Locked)
		{
			State = ESelectionState::Idle;
		}
		return;
	}

	// Прицеливание и выбор сбрасываются (GDD)
	LeaveActionMode();
	ClearSelection();
	State = ESelectionState::Locked;
}

void UBattleSelectionComponent::OnUnitMoved(ADungeonUnit* Unit, FIntPoint From, FIntPoint To)
{
	if (State == ESelectionState::HeroSelected)
	{
		RefreshReachable();
	}
}

void UBattleSelectionComponent::OnUnitDied(ADungeonUnit* Unit, ADungeonUnit* Killer)
{
	FNotifyScope Scope(*this);
	if (Unit != nullptr && Unit == SelectedHero.Get())
	{
		LeaveActionMode();
		ClearSelection();
	}
}

void UBattleSelectionComponent::OnIntentsChanged()
{
	RefreshActionTargets();
	RefreshHover();
}

void UBattleSelectionComponent::OnBattleStarted()
{
	FNotifyScope Scope(*this);
	LeaveActionMode();
	ClearSelection();
	State = ESelectionState::Locked;
}

UBattleSubsystem* UBattleSelectionComponent::GetBattle() const
{
	return BoundBattle.Get();
}

UGridHighlightComponent* UBattleSelectionComponent::GetHighlight() const
{
	const UBattleSubsystem* Battle = GetBattle();
	const ADungeonGridActor* Grid = Battle != nullptr ? Battle->GetGrid() : nullptr;
	return Grid != nullptr ? Grid->GetHighlight() : nullptr;
}

UBattleOverlayComponent* UBattleSelectionComponent::GetOverlay() const
{
	const UBattleSubsystem* Battle = GetBattle();
	const ADungeonGridActor* Grid = Battle != nullptr ? Battle->GetGrid() : nullptr;
	return Grid != nullptr ? Grid->GetOverlay() : nullptr;
}

bool UBattleSelectionComponent::ValidateSelection()
{
	if ((State == ESelectionState::HeroSelected || IsActionMode()) && (!SelectedHero.IsValid() || !SelectedHero->IsOnField()))
	{
		FNotifyScope Scope(*this);
		LeaveActionMode();
		ClearSelection();
		return false;
	}
	return true;
}

void UBattleSelectionComponent::SelectHeroByInput(AHeroUnit* Hero)
{
	if (Hero == nullptr || !Hero->IsOnField())
	{
		return;
	}
	const bool bWasSelected = SelectedHero.Get() == Hero;
	switch (State)
	{
	case ESelectionState::Idle:
		SelectHero(Hero);
		break;
	case ESelectionState::HeroSelected:
	case ESelectionState::Aiming:
	case ESelectionState::Interacting:
	case ESelectionState::Evacuating:
	case ESelectionState::ConfirmEvacuation:
		if (Hero != SelectedHero.Get())
		{
			// В Aiming ClearSelection сначала выходит из прицеливания
			ClearSelection();
			SelectHero(Hero);
		}
		break;
	default:
		break;
	}
	if (!bWasSelected && SelectedHero.Get() == Hero)
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
	}
}

bool UBattleSelectionComponent::IsAbilityAvailable(int32 Index) const
{
	const UBattleSubsystem* Battle = GetBattle();
	const AHeroUnit* Hero = SelectedHero.Get();
	if (Battle == nullptr || !Battle->IsPlayerTurn() || Hero == nullptr || !Hero->IsAlive())
	{
		return false;
	}
	const TArray<FUnitAbilityState>& Abilities = Hero->GetAbilities();
	return Abilities.IsValidIndex(Index) && Abilities[Index].Ability.Definition && Hero->CanAct() && Abilities[Index].IsReady();
}

bool UBattleSelectionComponent::IsActionMode() const
{
	return State == ESelectionState::Aiming || State == ESelectionState::Interacting
		|| State == ESelectionState::Evacuating || State == ESelectionState::ConfirmEvacuation;
}

EBattleActionResult UBattleSelectionComponent::CheckInteraction() const
{
	const UBattleSubsystem* Battle = GetBattle();
	if (!Battle || !SelectedHero.IsValid()) return EBattleActionResult::InvalidUnit;
	auto Result = Battle->CanInteract(SelectedHero.Get(), INDEX_NONE);
	for (const auto& Object : Battle->GetObjects())
	{
		const auto Check = Battle->CanInteract(SelectedHero.Get(), Object.ObjectId);
		if (Check == EBattleActionResult::Success) return Check;
		if (Object.Type == EObjectiveObjectType::Seal || Object.Type == EObjectiveObjectType::Cache)
			Result = Check;
	}
	return Result;
}

EBattleActionResult UBattleSelectionComponent::CheckEvacuation() const
{
	const UBattleSubsystem* Battle = GetBattle();
	if (!Battle || !SelectedHero.IsValid()) return EBattleActionResult::InvalidUnit;
	FEvacuationConfirmation Confirmation;
	return Battle->BuildEvacuationConfirmation(SelectedHero.Get(), Battle->GetEvacuationDirectionAt(SelectedHero->GridPosition), Confirmation);
}

bool UBattleSelectionComponent::CanBeginInteraction() const
{
	return CheckInteraction() == EBattleActionResult::Success;
}

bool UBattleSelectionComponent::CanBeginEvacuation() const
{
	return CheckEvacuation() == EBattleActionResult::Success;
}

void UBattleSelectionComponent::BeginInteraction()
{
	FNotifyScope Scope(*this);
	if (!ValidateSelection() || !CanBeginInteraction())
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	const bool bChanged = State != ESelectionState::Interacting;
	LeaveActionMode();
	State = ESelectionState::Interacting;
	RefreshActionTargets();
	if (bChanged) UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
}

void UBattleSelectionComponent::BeginEvacuation()
{
	FNotifyScope Scope(*this);
	if (!ValidateSelection() || !CanBeginEvacuation())
	{
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	const bool bChanged = State != ESelectionState::Evacuating;
	LeaveActionMode();
	State = ESelectionState::Evacuating;
	RefreshActionTargets();
	if (bChanged) UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
}

void UBattleSelectionComponent::ConfirmEvacuation(bool bAccepted)
{
	FNotifyScope Scope(*this);
	if (State != ESelectionState::ConfirmEvacuation || !ValidateSelection()) { return; }
	if (bAccepted)
	{
		UEvacuateAction* Action = NewObject<UEvacuateAction>();
		Action->Unit = SelectedHero.Get(); Action->Direction = PendingEvacuation.Direction;
		Action->bConfirmDirection = true; Action->Confirmation = PendingEvacuation;
		if (UBattleSubsystem* Battle = GetBattle())
		{
			const bool bExecuted = Battle->TryExecute(Action) == EBattleActionResult::Success;
			UDungeonAudioSubsystem::Play(this, bExecuted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		}
	}
	else { UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel); }
	if (State == ESelectionState::ConfirmEvacuation)
	{
		PendingEvacuation = FEvacuationConfirmation();
		State = ESelectionState::Evacuating;
		RefreshActionTargets();
	}
}

void UBattleSelectionComponent::RefreshActionTargets()
{
	if (State != ESelectionState::Interacting && State != ESelectionState::Evacuating && State != ESelectionState::ConfirmEvacuation) { return; }
	if (!ValidateSelection()) { return; }
	CachedTargetable.Reset();
	UBattleSubsystem* Battle = GetBattle();
	if (State == ESelectionState::Interacting && Battle != nullptr)
	{
		for (const FObjectiveObjectState& Object : Battle->GetObjects())
		{
			if (Battle->CanInteract(SelectedHero.Get(), Object.ObjectId) == EBattleActionResult::Success) { CachedTargetable.Add(Object.Position); }
		}
	}
	else if (CanBeginEvacuation()) { CachedTargetable.Add(SelectedHero->GridPosition); }
	CachedReachable = FReachableArea();
	if (UGridHighlightComponent* Highlight = GetHighlight())
	{
		Highlight->ClearReachable();
		Highlight->SetLayerTiles(EGridHighlightLayer::Targetable, CachedTargetable);
	}
	if (UBattleOverlayComponent* Overlay = GetOverlay()) { Overlay->ClearAbilityPreview(); }
}

void UBattleSelectionComponent::OnHeroEvacuated(AHeroUnit* Hero)
{
	OnUnitDied(Hero, nullptr);
}

void UBattleSelectionComponent::NotifyIfChanged()
{
	if (State == NotifiedState && SelectedHero == NotifiedHero && SelectedAbility == NotifiedAbility)
	{
		return;
	}
	NotifiedState = State;
	NotifiedHero = SelectedHero;
	NotifiedAbility = SelectedAbility;
	OnSelectionChanged.Broadcast(State, SelectedHero.Get(), SelectedAbility);
}

namespace
{
 FIntPoint ChoiceOffset(const FAbilityCast& Cast, FIntPoint Tile)
 {
  const auto Inverse = Cast.Direction == EGridDirection::Up ? EGridDirection::Down :
   Cast.Direction == EGridDirection::Down ? EGridDirection::Up : Cast.Direction;
  return FAbilityRules::RotateOffset(Tile - Cast.TargetPoint, Inverse);
 }
}
TArray<FIntPoint> UBattleSelectionComponent::GetAbilityChoiceTiles(bool bFollowUp) const
{
 TArray<FIntPoint> Tiles;
 const auto* B = GetBattle(); const auto* Hero = SelectedHero.Get();
 if (!bAbilityTargetLocked || State != ESelectionState::Aiming || !B || !Hero || !IsAbilityAvailable(SelectedAbility)) { return Tiles; }
 const auto& A = Hero->GetAbilities()[SelectedAbility].Ability;
 const auto Sim = B->MakeSimState();
 FAbilityCast Cast;
 if (!bFollowUp)
 {
  if (!A.Traits.bChooseAreaSubset) { return Tiles; }
  auto Options = SelectedUseOptions; Options.bSelectAreaSubset = false; Options.SelectedAreaOffsets.Reset();
  Options.bHasFollowUpTile = false; Options.FollowUpTile = FIntPoint::ZeroValue;
  if (FAbilityRules::MakeCast(Sim, Hero->UnitId, A, AbilityTarget, Cast, Options)) { Tiles = Cast.Area.GetAllTiles(); }
 }
 else if (A.Traits.bFollowUpOnKill)
 {
  for (int32 Y = 0; Y < Sim.Grid.Height; ++Y) for (int32 X = 0; X < Sim.Grid.Width; ++X)
  {
   auto Options = SelectedUseOptions; Options.bHasFollowUpTile = true; Options.FollowUpTile = FIntPoint(X,Y);
   if (FAbilityRules::MakeCast(Sim, Hero->UnitId, A, AbilityTarget, Cast, Options)) { Tiles.Add(Options.FollowUpTile); }
  }
 }
 return Tiles;
}
bool UBattleSelectionComponent::ChooseAbilityTile(FIntPoint Tile, bool bFollowUp)
{
 if (!GetAbilityChoiceTiles(bFollowUp).Contains(Tile)) { return false; }
 auto Options = SelectedUseOptions;
 if (bFollowUp) { Options.bHasFollowUpTile = true; Options.FollowUpTile = Tile; }
 else
 {
  const auto* Hero = SelectedHero.Get(); const auto* B = GetBattle();
  const auto& A = Hero->GetAbilities()[SelectedAbility].Ability;
  auto Base = Options; Base.bSelectAreaSubset = false; Base.SelectedAreaOffsets.Reset();
  Base.bHasFollowUpTile = false; Base.FollowUpTile = FIntPoint::ZeroValue;
  FAbilityCast Cast;
  if (!FAbilityRules::MakeCast(B->MakeSimState(), Hero->UnitId, A, AbilityTarget, Cast, Base)) { return false; }
  if (!Options.bSelectAreaSubset)
  {
   Options.bSelectAreaSubset = true;
   for (FIntPoint AreaTile : Cast.Area.GetAllTiles()) { Options.SelectedAreaOffsets.Add(ChoiceOffset(Cast, AreaTile)); }
  }
  const FIntPoint Offset = ChoiceOffset(Cast, Tile);
  if (Options.SelectedAreaOffsets.Contains(Offset)) { Options.SelectedAreaOffsets.Remove(Offset); }
  else { Options.SelectedAreaOffsets.Add(Offset); }
  // Changing affected cells can invalidate the conditional follow-up; choose it again after preview.
  Options.bHasFollowUpTile = false; Options.FollowUpTile = FIntPoint::ZeroValue;
 }
 return SetAbilityUseOptions(Options);
}
void UBattleSelectionComponent::ConfirmAbilityTarget()
{
 if (!bAbilityTargetLocked || State != ESelectionState::Aiming) { return; }
 FCursorTarget Target; Target.bOnGrid = true; Target.Tile = AbilityTarget;
 HandleConfirm(Target);
}
