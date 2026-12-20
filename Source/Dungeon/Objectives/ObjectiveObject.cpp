#include "Objectives/ObjectiveObject.h"
#include "Battle/BattleSubsystem.h"
#include "Abilities/AbilityRules.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/DungeonCollision.h"
#include "Engine/StaticMesh.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/BattleWorldLabelWidget.h"
#include "UObject/ConstructorHelpers.h"

AObjectiveObject::AObjectiveObject()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PickBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("PickBounds"));
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CellOrigin")));
	PickBounds->SetupAttachment(GetRootComponent());
	PickBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickBounds->SetCollisionResponseToChannel(ECC_Objective, ECR_Block);
	PickBounds->SetGenerateOverlapEvents(false);
	PickBounds->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Stone(TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	CubeShape = Cube.Object;
	CylinderShape = Cylinder.Object;
	BaseMaterial = Stone.Object;
	for (const TCHAR* Name : {TEXT("Mesh"), TEXT("Body"), TEXT("Inset"), TEXT("Cap"),
		TEXT("FittingA"), TEXT("FittingB"), TEXT("FittingC"), TEXT("FittingD")})
	{
		auto* Part = CreateDefaultSubobject<UStaticMeshComponent>(FName(Name));
		Part->SetupAttachment(GetRootComponent());
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Parts.Add(Part);
	}
	Mesh = Parts[0];
	HealthLabel = CreateDefaultSubobject<UWidgetComponent>(TEXT("HealthLabel"));
	HealthLabel->SetupAttachment(GetRootComponent());
	HealthLabel->SetWidgetSpace(EWidgetSpace::Screen);
	HealthLabel->SetPivot(FVector2D(.5, 1.));
	HealthLabel->SetDrawAtDesiredSize(true);
	HealthLabel->SetWidgetClass(UBattleWorldLabelWidget::StaticClass());
	HealthLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AObjectiveObject::Refresh(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle)
{
	ObjectId = State.ObjectId;
	const FScenarioState& Scenario = Battle.GetScenario();
	const bool bCompleted = State.IsDestructible() && Scenario.ProtectedObjectId == ObjectId
		&& Scenario.State == EObjectiveState::Completed;
	EForm Form = EForm::Closed;
	if (State.bDestroyed) { Form = EForm::Destroyed; }
	else if (State.bOpened || bCompleted) { Form = EForm::Open; }
	else if (State.bActivated) { Form = EForm::Active; }
	else if (State.IsDestructible() && State.Health < State.MaxHealth) { Form = EForm::Damaged; }

	SetActorLocation(Grid.GridToWorld(State.Position));
	SetActorScale3D(FVector(Grid.GetTileSize() / 100.f));
	SetActorEnableCollision(!State.bDestroyed);
	// A lethal hit announces zero HP before the destruction event in the same frame.
	const bool bHit = State.Health > 0 && State.Health < PreviousHealth;
	PreviousHealth = State.Health;
	if (ShownType != State.Type || !ShownForm.IsSet())
	{
		ResetPose();
		UpdateModel(State.Type, Form);
	}
	else if (Form != ShownForm.GetValue() || bHit)
	{
		Motion.Reset();
		for (const auto& Part : Parts) { Motion.Add(FMotion{Part->GetRelativeTransform(), FTransform::Identity}); }
		UpdateModel(State.Type, Form);
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			Motion[I].To = Parts[I]->GetRelativeTransform();
			Parts[I]->SetRelativeTransform(Motion[I].From);
		}
		Elapsed = 0;
		++TransitionCount;
		SetActorTickEnabled(true);
	}
	RefreshLabel(State, Grid, Battle);
}

void AObjectiveObject::RefreshLabel(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle)
{
	if (!ShownForm.IsSet()) { return; }
	const EForm Form = ShownForm.GetValue();
	const bool bCache = State.Type == EObjectiveObjectType::Cache;
	const FScenarioState& Scenario = Battle.GetScenario();
	const bool bCompleted = State.IsDestructible() && Form == EForm::Open;
	HealthLabel->InitWidget();
	UBattleWorldLabelWidget* Widget = Cast<UBattleWorldLabelWidget>(HealthLabel->GetUserWidgetObject());
	if (Widget == nullptr) { return; }
	FString Name;
	switch (State.Type)
	{
	case EObjectiveObjectType::Seal: Name = TEXT("Печать"); break;
	case EObjectiveObjectType::Mechanism: Name = TEXT("Механизм"); break;
	case EObjectiveObjectType::Source: Name = TEXT("Источник"); break;
	case EObjectiveObjectType::Cache: Name = TEXT("Тайник"); break;
	}
	FString Text = FString::Printf(TEXT("%s #%d"), *Name, ObjectId);
	FLinearColor Color(.9f, .85f, .55f);
	if (State.bDestroyed)
	{
		Text += TEXT("\nРазрушен");
		Color = FLinearColor(1.f, .55f, .36f);
	}
	else if (State.IsDestructible())
	{
		int32 Damage = 0; bool bDestroyed = false;
		Grid.GetOverlay()->GetShownObjectPreview(ObjectId, Damage, bDestroyed);
		if (!Grid.GetOverlay()->HasAbilityPreview() && Battle.IsPlayerTurn())
		{
			// Sequential simulation respects filters, destruction and later projectile paths.
			FBattleSimState Sim = Battle.MakeSimState();
			for (const FIntentView& View : Battle.GetIntentViews())
			{
				const FSimUnit* Unit = Sim.FindUnit(View.Cast.SourceId);
				if (Unit == nullptr || !Unit->Abilities.IsValidIndex(Unit->Intent.AbilityIndex)) { continue; }
				const FResolvedAbility Ability = Unit->Abilities[Unit->Intent.AbilityIndex].Ability;
				FAbilityCast Cast;
				if (!FAbilityRules::MakeIntentCast(Sim, Unit->UnitId, Ability, Unit->Intent, Cast)) { continue; }
				FAbilityOutcome Outcome;
				FAbilityRules::Simulate(Sim, Ability, Cast, Outcome, false);
			}
			if (const FObjectiveObjectState* After = Sim.FindObject(ObjectId))
			{
				Damage = FMath::Max(0, State.Health - After->Health); bDestroyed = After->bDestroyed;
			}
		}
		Text += FString::Printf(TEXT("  %d/%d HP\nОжидаемый урон: %d%s"), State.Health, State.MaxHealth, Damage, bDestroyed ? TEXT(" — разрушение") : TEXT(""));
		if (Form == EForm::Damaged) { Text += TEXT("\nПовреждён"); }
		Text += State.bDamageable ? TEXT("\nРазрушение: задача провалена")
			: !bCompleted ? TEXT("\nНеуязвим")
			: State.Type == EObjectiveObjectType::Mechanism ? TEXT("\nОткрыт • неуязвим") : TEXT("\nЗащищён • неуязвим");
		if (Damage > 0) { Color = FLinearColor(1.f, .45f, .2f); }
		if (Grid.GetOverlay()->WillFailObjective() && Battle.GetScenario().ProtectedObjectId == ObjectId)
		{
			Text += TEXT("\nВНИМАНИЕ: провал задачи!"); Color = FLinearColor::Red;
		}
	}
	else
	{
		Text += State.bActivated ? TEXT("\nАктивирована") : State.bOpened ? TEXT("\nОткрыт")
			: bCache ? TEXT("\n1 действие • +30 золота") : TEXT("\n1 действие • активация");
	}
	Widget->SetLabel(FText::FromString(Text), Color);
}

void AObjectiveObject::UpdateModel(EObjectiveObjectType Type, EForm Form)
{
	ShownType = Type;
	ShownForm = Form;

	enum EFinish { Basalt, Stone, Bronze, Amber, Jade, Azure, Iron };
	if (Finishes.IsEmpty())
	{
		for (FLinearColor Tint : {FLinearColor(.025f, .019f, .017f), FLinearColor(.085f, .061f, .042f),
			FLinearColor(.17f, .069f, .018f), FLinearColor(.34f, .095f, .012f),
			FLinearColor(.015f, .23f, .075f), FLinearColor(.018f, .11f, .28f), FLinearColor(.045f, .042f, .042f)})
		{
			auto* Finish = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			Finish->SetVectorParameterValue(TEXT("Color"), Tint);
			Finishes.Add(Finish);
		}
	}

	// Dimensions are percentages of a tile. Keep each silhouette within its cell.
	int32 Count = 0;
	auto Part = [&](EFinish Finish, FVector At, FVector Size, FRotator Rotation = FRotator::ZeroRotator,
		bool bRound = false)
	{
		auto* Component = Parts[Count++].Get();
		Component->SetStaticMesh(bRound ? CylinderShape : CubeShape);
		Component->SetMaterial(0, Finishes[Finish]);
		Component->SetRelativeTransform(FTransform(Rotation, At, Size / 100.f));
		Component->SetVisibility(true);
	};

	FVector Extent(26, 26, 26);
	if (Form == EForm::Destroyed)
	{
		Part(Basalt, {0, 0, 3}, {53, 50, 6}, {0, 12, 0});
		Part(Iron, {-13, 7, 9}, {24, 19, 11}, {15, 28, 19});
		Part(Bronze, {13, -8, 8}, {20, 12, 9}, {-17, -29, 9});
		Part(Stone, {14, 13, 6}, {12, 14, 8}, {12, 28, 24});
		Extent.Z = 8;
	}
	else if (Type == EObjectiveObjectType::Seal)
	{
		const bool bActive = Form == EForm::Active;
		Part(Basalt, {0, 0, 3}, {52, 52, 6}, FRotator::ZeroRotator, true);
		Part(Bronze, {0, 0, 7}, {44, 44, 3}, FRotator::ZeroRotator, true);
		Part(Stone, {0, 0, 9}, {37, 37, 3}, FRotator::ZeroRotator, true);
		Part(bActive ? Jade : Amber, {0, 0, bActive ? 14. : 11.}, {18, 18, bActive ? 9. : 3.}, {0, 45, 0});
		Part(Bronze, {0, 0, 11}, {30, 3, 2});
		Extent.Z = bActive ? 9.5 : 6.5;
	}
	else if (Type == EObjectiveObjectType::Cache)
	{
		const bool bOpen = Form == EForm::Open;
		Part(Basalt, {0, 0, 6}, {52, 38, 12});
		Part(Bronze, {0, 0, 13}, {50, 36, 4});
		Part(Iron, {0, 0, 16}, {42, 29, 4});
		const double LidY = bOpen ? -16. : 0.;
		const double LidZ = bOpen ? 29. : 20.;
		const FRotator LidAngle(0, 0, bOpen ? -65. : 0.);
		Part(Stone, {0, LidY, LidZ}, {51, 34, 7}, LidAngle);
		Part(Bronze, {-16, LidY, LidZ + 1}, {4, 35, 8}, LidAngle);
		Part(Bronze, {16, LidY, LidZ + 1}, {4, 35, 8}, LidAngle);
		Part(bOpen ? Iron : Amber, {0, 19, 15}, {11, 4, 9});
		Extent = FVector(26, 22, bOpen ? 24. : 13.);
	}
	else
	{
		const bool bOpen = Form == EForm::Open;
		const bool bDamaged = Form == EForm::Damaged;
		Part(Basalt, {0, 0, 4}, {53, 53, 8}, FRotator::ZeroRotator, true);
		Part(Stone, {0, 0, 11}, {45, 45, 9}, FRotator::ZeroRotator, true);
		Part(Bronze, {0, 0, 16}, {39, 39, 4}, FRotator::ZeroRotator, true);
		if (Type == EObjectiveObjectType::Source)
		{
			Part(bOpen ? Jade : bDamaged ? Amber : Azure, {0, 0, bDamaged ? 25. : 33.},
				{19, 19, bDamaged ? 19. : 32.}, {bDamaged ? 25. : 8., 45, 16});
			Part(Bronze, {-16, 0, 20}, {6, 14, 13}, {-12, 0, 0});
			Part(Bronze, {16, 0, 20}, {6, 14, 13}, {12, 0, 0});
			Extent.Z = bDamaged ? 20 : 27;
		}
		else
		{
			Part(Iron, {0, 0, 25}, {31, 31, 21});
			Part(bOpen ? Jade : Amber, {0, 0, bOpen ? 37. : 48.}, {18, 18, 8}, {0, 45, 0});
			Part(Bronze, {-15, 0, 31}, {7, 36, 30}, {bDamaged ? -22. : 0., 0, 0});
			Part(Bronze, {15, 0, 31}, {7, 36, 30}, {bOpen ? 34. : 0., 0, 0});
			Part(bDamaged ? Iron : Bronze, {0, 0, bOpen ? 46. : 38.}, {9, bOpen ? 46. : 31., 7},
				{0, bOpen ? 45. : bDamaged ? -28. : 0., bDamaged ? 24. : 0.});
		}
	}
	for (; Count < Parts.Num(); ++Count)
	{
		Parts[Count]->SetVisibility(false);
	}
	PickBounds->SetBoxExtent(Extent);
	PickBounds->SetRelativeLocation(FVector(0, 0, Extent.Z));
	HealthLabel->SetRelativeLocation(FVector(0, 0, 2 * Extent.Z + 11));
}

void AObjectiveObject::ResetPose()
{
	SetActorTickEnabled(false);
	Motion.Reset();
	ShownForm.Reset();
}

void AObjectiveObject::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Elapsed += DeltaSeconds;
	const float T = FMath::Min(Elapsed / .46f, 1.f);
	const float Ease = T * T * (3 - 2 * T);
	const double Arc = FMath::Sin(PI * T);
	for (int32 I = 0; I < Motion.Num(); ++I)
	{
		if (!Parts[I]->IsVisible()) { continue; }
		FTransform Pose;
		Pose.Blend(Motion[I].From, Motion[I].To, Ease);
		if (T < 1)
		{
			switch (ShownForm.GetValue())
			{
			case EForm::Active:
				if (I >= 3)
				{
					Pose.AddToTranslation({0, 0, 17 * Arc});
					Pose.ConcatenateRotation(FQuat(FVector::UpVector, Ease * PI));
				}
				break;
			case EForm::Damaged:
				Pose.AddToTranslation({7 * (1 - T) * FMath::Sin(5 * PI * T), 0, 0});
				break;
			case EForm::Destroyed:
				if (I > 0) { Pose.AddToTranslation({0, 0, Arc * (9 + I * 3)}); }
				break;
			case EForm::Open:
				if (I >= 3 && I <= 5) { Pose.AddToTranslation({0, 0, Arc * 7}); }
				break;
			default: break;
			}
		}
		Parts[I]->SetRelativeTransform(T == 1 ? Motion[I].To : Pose);
	}
	if (T == 1) { Motion.Reset(); SetActorTickEnabled(false); }
}
