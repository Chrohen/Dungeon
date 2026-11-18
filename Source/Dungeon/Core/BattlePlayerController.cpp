#include "Core/BattlePlayerController.h"
#include "Battle/BattleSubsystem.h"
#include "Core/DungeonCollision.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWidget.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/ScenarioPresentationComponent.h"
#include "Objectives/ObjectiveObject.h"
#include "Input/BattleSelectionComponent.h"
#include "UI/BattleHUDWidget.h"
#include "Units/DungeonUnit.h"

namespace
{
	// Длина луча из курсора
	constexpr float CursorTraceDistance = 100000.f;
	bool IsPointerOverUI()
	{
		if (!FSlateApplication::IsInitialized()) { return false; }
		FSlateApplication& Slate = FSlateApplication::Get();
		const FWidgetPath Path = Slate.LocateWindowUnderMouse(Slate.GetCursorPos(), Slate.GetInteractiveTopLevelWindows(), true);
		for (int32 Index = 0; Index < Path.Widgets.Num(); ++Index)
		{
			const FArrangedWidget& Widget = Path.Widgets[Index];
			if (Widget.Widget->GetType() == FName(TEXT("SObjectWidget"))) { return true; }
		}
		return false;
	}
}

ABattlePlayerController::ABattlePlayerController()
{
	Selection = CreateDefaultSubobject<UBattleSelectionComponent>(TEXT("Selection"));
}

void ABattlePlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	if (InputContext != nullptr)
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			InputSubsystem->AddMappingContext(InputContext, 0);
		}
	}
	else
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("ABattlePlayerController::BeginPlay: InputContext is not set."));
	}

	if (HUDWidgetClass != nullptr)
	{
		HUD = CreateWidget<UBattleHUDWidget>(this, HUDWidgetClass);
		if (HUD != nullptr)
		{
			HUD->AddToViewport();
		}
	}
	else
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("ABattlePlayerController::BeginPlay: HUDWidgetClass is not set."));
	}
}

void ABattlePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (EnhancedInput == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ABattlePlayerController::SetupInputComponent: the input component is not UEnhancedInputComponent."));
		return;
	}

	// Триггер Pressed задаётся в ассетах IA_*
	if (SelectAction != nullptr)
	{
		EnhancedInput->BindAction(SelectAction, ETriggerEvent::Triggered, this, &ABattlePlayerController::OnSelectTriggered);
	}
	if (ConfirmAction != nullptr)
	{
		EnhancedInput->BindAction(ConfirmAction, ETriggerEvent::Triggered, this, &ABattlePlayerController::OnConfirmTriggered);
	}
	if (CancelAction != nullptr)
	{
		EnhancedInput->BindAction(CancelAction, ETriggerEvent::Triggered, this, &ABattlePlayerController::OnCancelTriggered);
	}
}

void ABattlePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (!IsLocalController() || Selection == nullptr)
	{
		return;
	}

	const FCursorTarget Target = IsPointerOverUI() ? FCursorTarget() : ResolveCursorTarget();
	// Наведение обрабатывается при смене клетки, bOnGrid или юнита под курсором
	const bool bChanged = Target.bOnGrid != LastHoverTarget.bOnGrid
		|| (Target.bOnGrid && Target.Tile != LastHoverTarget.Tile)
		|| Target.Unit != LastHoverTarget.Unit || Target.ObjectId != LastHoverTarget.ObjectId;
	if (bChanged)
	{
		LastHoverTarget = Target;
		Selection->HandleHover(Target);
	}
}

UBattleSelectionComponent* ABattlePlayerController::GetSelection() const
{
	return Selection;
}

FCursorTarget ABattlePlayerController::GetLastHoverTarget() const
{
	return LastHoverTarget;
}

FCursorTarget ABattlePlayerController::ResolveCursorTarget() const
{
	FCursorTarget Result;

	const UWorld* World = GetWorld();
	const UBattleSubsystem* Battle = World != nullptr ? World->GetSubsystem<UBattleSubsystem>() : nullptr;
	const ADungeonGridActor* Grid = Battle != nullptr ? Battle->GetGrid() : nullptr;
	if (Grid == nullptr)
	{
		return Result;
	}

	FVector Origin;
	FVector Direction;
	if (!DeprojectMousePositionToWorld(Origin, Direction))
	{
		return Result;
	}
	const FVector End = Origin + Direction * CursorTraceDistance;

	FHitResult Hit;

	// Клетка берётся только с плоскости поля, модели юнитов её не закрывают
	if (World->LineTraceSingleByChannel(Hit, Origin, End, ECC_Grid))
	{
		FIntPoint Tile;
		if (Grid->WorldToGrid(Hit.ImpactPoint, Tile))
		{
			Result.bOnGrid = true;
			Result.Tile = Tile;
		}
	}

	// Сначала юнит по модели, затем юнит на клетке под курсором
	if (World->LineTraceSingleByChannel(Hit, Origin, End, ECC_Unit))
	{
		Result.Unit = Cast<ADungeonUnit>(Hit.GetActor());
	}
	else if (Result.bOnGrid)
	{
		if (const FGridOccupant* Occupant = Grid->GetModel().GetOccupant(Result.Tile))
		{
			Result.Unit = Occupant->Unit;
		}
	}

	// Model picking is independent of the grid plane used by right-click commands.
	if (World->LineTraceSingleByChannel(Hit, Origin, End, ECC_Objective))
	{
		Result.Object = Cast<AObjectiveObject>(Hit.GetActor());
		if (Result.Object.IsValid()) { Result.ObjectId = Result.Object->GetObjectId(); }
	}
	else if (Result.bOnGrid)
	{
		if (const FGridObjectOccupant* Object = Grid->GetModel().GetObjectOccupant(Result.Tile))
		{
			Result.ObjectId = Object->ObjectId;
			Result.Object = Grid->GetScenarioPresentation()->FindObject(Result.ObjectId);
		}
	}
	return Result;
}

void ABattlePlayerController::OnSelectTriggered(const FInputActionValue& Value)
{
	if (IsPointerOverUI()) { return; }
	if (Selection != nullptr)
	{
		Selection->HandleSelect(ResolveCursorTarget());
	}
}

void ABattlePlayerController::OnConfirmTriggered(const FInputActionValue& Value)
{
	if (IsPointerOverUI()) { return; }
	if (Selection != nullptr)
	{
		Selection->HandleConfirm(ResolveCursorTarget());
	}
}

void ABattlePlayerController::OnCancelTriggered(const FInputActionValue& Value)
{
	if (Selection != nullptr)
	{
		Selection->HandleCancel();
	}
}
