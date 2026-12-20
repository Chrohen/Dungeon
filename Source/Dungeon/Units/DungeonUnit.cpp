#include "Units/DungeonUnit.h"
#include "Abilities/AbilityParams.h"
#include "Core/DungeonCollision.h"
#include "Data/AbilityDefinition.h"
#include "Data/UnitDefinition.h"
#include "Units/UnitHealthBarComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"

namespace
{
	// Значения стенсила для контура юнита (TD §10): 1 - выбранный герой, 2 - выделенный монстр
	constexpr int32 SelectionStencilValue = 1;
	constexpr int32 FocusStencilValue = 2;
}

ADungeonUnit::ADungeonUnit()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Idle(TEXT("/Game/Art/Heroes/AS_Hero_Idle_A"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Walk(TEXT("/Game/Art/Heroes/AS_Hero_Walking_A"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Hit(TEXT("/Game/Art/Heroes/AS_Hero_Hit_A"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Death(TEXT("/Game/Art/Heroes/AS_Hero_Death_A"));
	IdleClip = Idle.Object;
	WalkClip = Walk.Object;
	HitClip = Hit.Object;
	DeathClip = Death.Object;

	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(35.f, 90.f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Unit, ECR_Block);
	Capsule->SetGenerateOverlapEvents(false);
	Capsule->SetCanEverAffectNavigation(false);
	SetRootComponent(Capsule);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Capsule);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	// Ноги модели стоят на дне капсулы
	Mesh->SetRelativeLocation(FVector(0.f, 0.f, -Capsule->GetUnscaledCapsuleHalfHeight()));
	Mesh->SetCustomDepthStencilValue(SelectionStencilValue);
	Mesh->SetRenderCustomDepth(false);

	HealthBar = CreateDefaultSubobject<UUnitHealthBarComponent>(TEXT("HealthBar"));
	HealthBar->SetupAttachment(Capsule);
	// Заглушка: чуть выше макушки модели высотой с капсулу. Точную высоту задаёт BP_*Unit_*
	HealthBar->SetRelativeLocation(FVector(0.f, 0.f, Capsule->GetUnscaledCapsuleHalfHeight() + 15.f));
}

void ADungeonUnit::InitializeUnit(UUnitDefinition* Def, FIntPoint Coord, int32 InUnitId)
{
	Definition = Def;
	GridPosition = Coord;
	UnitId = InUnitId;
	ProgressionMaxHealth = 0; ProgressionMovementBonus = 0;

	Health = GetMaxHealth();
	bAlive = true;
	Presence = EHeroBattlePresence::OnField;
	Level = Def != nullptr ? Def->Level : 1;

	Abilities.Reset();
	if (Def != nullptr)
	{
		for (const FUnitAbilityEntry& Entry : Def->Abilities)
		{
			FUnitAbilityState State;
			State.Ability = FAbilityParams::Resolve(Entry.Ability, Entry.Overrides, Entry.Level);
			State.Level = Entry.Ability != nullptr ? FMath::Clamp(Entry.Level, 1, Entry.Ability->GetMaxLevel()) : Entry.Level;
			State.RemainingCooldown = 0;
			State.UsedOnTurn = INDEX_NONE;
			Abilities.Add(State);
		}
	}
	RefreshVisuals();
}

int32 ADungeonUnit::GetMovePoints() const
{
	return (Definition != nullptr ? Definition->MovePoints : 0) + ProgressionMovementBonus;
}

int32 ADungeonUnit::GetMaxHealth() const
{
	return ProgressionMaxHealth > 0 ? ProgressionMaxHealth : (Definition != nullptr ? Definition->MaxHealth : 1);
}

bool ADungeonUnit::CanMove() const
{
	return IsOnField() && !TurnState.bHasMoved;
}

bool ADungeonUnit::CanAct() const
{
	return IsOnField() && !TurnState.bHasActed;
}

void ADungeonUnit::ResetTurnState()
{
	TurnState = FUnitTurnState();
	RefreshVisuals();
}

void ADungeonUnit::MarkMoved()
{
	TurnState.bHasMoved = true;
	RefreshVisuals();
}

void ADungeonUnit::MarkActed()
{
	TurnState.bHasActed = true;
	RefreshVisuals();
}

void ADungeonUnit::SetGridPosition(FIntPoint Coord, const FVector& World)
{
	FinishPresentation();
	GridPosition = Coord;
	SetActorLocation(World + FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight()));
}

bool ADungeonUnit::StartPresentation(UAnimSequence* Clip, bool bLoop)
{
	FinishPresentation();
	auto* Instance = Mesh->GetSingleNodeInstance();
	if (!Clip || !IdleClip || !Instance || Instance->GetCurrentAsset() != IdleClip) return false;
	SetIdlePose(false);
	RestMesh = Mesh->GetRelativeTransform();
	RestBar = HealthBar->GetRelativeLocation();
	Duration = Clip->GetPlayLength();
	Elapsed = 0;
	Mesh->PlayAnimation(Clip, bLoop);
	Mesh->SetPlayRate(1.f);
	SetActorTickEnabled(true);
	return true;
}

void ADungeonUnit::FinishPresentation()
{
	if (Duration <= 0) return;
	bFacingAction = false;
	OnPresentationFinished();
	Duration = 0;
	Route.Reset();
	SetActorTickEnabled(false);
	Mesh->SetRelativeTransform(RestMesh);
	HealthBar->SetRelativeLocation(RestBar);
	if (!IsOnField()) SetActorHiddenInGame(true);
	else
	{
		Mesh->PlayAnimation(IdleClip, true);
		Mesh->SetPlayRate(1.f);
		SetIdlePose(true);
	}
}

namespace
{
	constexpr float StepSeconds = .32f;
	constexpr float TurnSeconds = .12f;
}

void ADungeonUnit::PlayPath(TArray<FVector> Points)
{
	if (!IsOnField() || Points.Num() < 2 || !StartPresentation(WalkClip, true)) return;
	Route = MoveTemp(Points);
	Duration = (Route.Num() - 1) * StepSeconds + TurnSeconds;
	Mesh->SetPlayRate(WalkClip->GetPlayLength() / (2 * StepSeconds));
	UpdatePath();
}

void ADungeonUnit::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Elapsed += DeltaSeconds;
	if (Elapsed >= Duration)
	{
		FinishPresentation();
		return;
	}
	if (!Route.IsEmpty()) UpdatePath();
	if (bFacingAction && Duration - Elapsed < TurnSeconds)
	{
		Mesh->SetRelativeRotation(FQuat::Slerp(RestMesh.GetRotation(), ActionFacing, (Duration - Elapsed) / TurnSeconds));
	}
}

void ADungeonUnit::FaceAction(const FVector& Direction, float TimeScale)
{
	bFacingAction = true;
	ActionFacing = FRotator(0, GetActorTransform().InverseTransformVector(Direction).Rotation().Yaw - 90, 0).Quaternion();
	Mesh->SetRelativeRotation(ActionFacing);
	Duration *= TimeScale;
	Mesh->SetPlayRate(1.f / TimeScale);
}

void ADungeonUnit::UpdatePath()
{

	const int32 I = FMath::Min(FMath::FloorToInt(Elapsed / StepSeconds), Route.Num() - 2);
	const float Time = Elapsed - I * StepSeconds;
	const FVector Offset = GetActorTransform().InverseTransformVector(
		FMath::Lerp(Route[I], Route[I+1], FMath::Min(Time / StepSeconds, 1.f)) - Route.Last());
	// KayKit toes and hands face local +Y.
	auto Facing = [this](int32 Index)
	{
		const FVector Direction = GetActorTransform().InverseTransformVector(Route[Index+1] - Route[Index]);
		return FRotator(0, Direction.Rotation().Yaw - 90, 0).Quaternion();
	};
	const FQuat From = I ? Facing(I-1) : RestMesh.GetRotation();
	const FQuat Rotation = Time > StepSeconds
		? FQuat::Slerp(Facing(I), RestMesh.GetRotation(), (Time - StepSeconds) / TurnSeconds)
		: FQuat::Slerp(From, Facing(I), FMath::Clamp(Time / TurnSeconds, 0.f, 1.f));
	Mesh->SetRelativeLocationAndRotation(RestMesh.GetLocation() + Offset, Rotation);
	HealthBar->SetRelativeLocation(RestBar + Offset);
}

void ADungeonUnit::SetHealth(int32 NewHealth)
{
	const int32 Previous = Health;
	Health = FMath::Clamp(NewHealth, 0, GetMaxHealth());
	if (Health < Previous && Health > 0 && IsOnField()) StartPresentation(HitClip, false);
	RefreshVisuals();
}

void ADungeonUnit::MarkDead(bool bAnimate)
{
	FinishPresentation();
	bAlive = false;
	Presence = EHeroBattlePresence::Dead;
	SetSelected(false);
	if (!bAnimate || !StartPresentation(DeathClip, false)) SetActorHiddenInGame(true);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RefreshVisuals();
}

void ADungeonUnit::MarkEvacuated()
{
	if (Team != EUnitTeam::Hero || !bAlive) { return; }
	Presence = EHeroBattlePresence::Evacuated;
	FinishPresentation();
	SetSelected(false);
	SetActorHiddenInGame(true);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RefreshVisuals();
}

void ADungeonUnit::StartCooldown(int32 Index, int32 TurnNumber)
{
	if (!Abilities.IsValidIndex(Index))
	{
		return;
	}
	FUnitAbilityState& State = Abilities[Index];
	State.RemainingCooldown = State.Ability.Cooldown;
	State.UsedOnTurn = TurnNumber;
	RefreshVisuals();
}

void ADungeonUnit::TickCooldowns(int32 TurnNumber)
{
	for (FUnitAbilityState& State : Abilities)
	{
		if (State.RemainingCooldown > 0 && State.UsedOnTurn != TurnNumber)
		{
			--State.RemainingCooldown;
		}
	}
	RefreshVisuals();
}

void ADungeonUnit::SetSelected(bool bSelected)
{
	Mesh->SetCustomDepthStencilValue(SelectionStencilValue);
	Mesh->SetRenderCustomDepth(bSelected);
}

void ADungeonUnit::SetFocused(bool bFocused)
{
	Mesh->SetCustomDepthStencilValue(FocusStencilValue);
	Mesh->SetRenderCustomDepth(bFocused);
}

void ADungeonUnit::RefreshVisuals()
{
	if (HealthBar != nullptr)
	{
		HealthBar->Refresh(*this);
	}
}
