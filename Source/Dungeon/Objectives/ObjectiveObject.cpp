#include "Objectives/ObjectiveObject.h"
#include "Battle/BattleSubsystem.h"
#include "Abilities/AbilityRules.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/DungeonCollision.h"
#include "Engine/StaticMesh.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Materials/MaterialInterface.h"
#include "UI/BattleWorldLabelWidget.h"
#include "UObject/ConstructorHelpers.h"

AObjectiveObject::AObjectiveObject()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
	Mesh->SetStaticMesh(Cube.Object);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone"));
	Shapes.Add(EObjectiveObjectType::Seal, Cylinder.Object); Shapes.Add(EObjectiveObjectType::Mechanism, Cylinder.Object);
	Shapes.Add(EObjectiveObjectType::Source, Cone.Object); Shapes.Add(EObjectiveObjectType::Cache, Cube.Object);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SealMat(TEXT("/Game/Grid/Scenario/M_Object_Seal"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MechanismMat(TEXT("/Game/Grid/Scenario/M_Object_Mechanism"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SourceMat(TEXT("/Game/Grid/Scenario/M_Object_Source"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> CacheMat(TEXT("/Game/Grid/Scenario/M_Object_Cache"));
	Materials.Add(EObjectiveObjectType::Seal, SealMat.Object); Materials.Add(EObjectiveObjectType::Mechanism, MechanismMat.Object);
	Materials.Add(EObjectiveObjectType::Source, SourceMat.Object); Materials.Add(EObjectiveObjectType::Cache, CacheMat.Object);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Objective, ECR_Block);
	Mesh->SetGenerateOverlapEvents(false);
	HealthLabel = CreateDefaultSubobject<UWidgetComponent>(TEXT("HealthLabel"));
	HealthLabel->SetupAttachment(Mesh);
	HealthLabel->SetWidgetSpace(EWidgetSpace::Screen);
	HealthLabel->SetDrawAtDesiredSize(true);
	HealthLabel->SetWidgetClass(UBattleWorldLabelWidget::StaticClass());
	HealthLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AObjectiveObject::Refresh(const FObjectiveObjectState& State, const ADungeonGridActor& Grid, const UBattleSubsystem& Battle)
{
	ObjectId = State.ObjectId;
	SetActorHiddenInGame(State.bDestroyed);
	SetActorEnableCollision(!State.bDestroyed);
	const bool bSeal = State.Type == EObjectiveObjectType::Seal;
	const bool bCache = State.Type == EObjectiveObjectType::Cache;
	Mesh->SetStaticMesh(Shapes.FindRef(State.Type));
	Mesh->SetMaterial(0, Materials.FindRef(State.Type));
	const FVector Scale = bSeal ? FVector(.5f, .5f, .12f) : bCache ? FVector(.55f, .4f, .35f) : FVector(.45f, .45f, .65f);
	Mesh->SetWorldScale3D(Scale * Grid.GetTileSize() / 100.f);
	SetActorLocation(Grid.GridToWorld(State.Position) + FVector(0, 0, Scale.Z * Grid.GetTileSize() * .5f));
	HealthLabel->SetWorldLocation(Grid.GridToWorld(State.Position) + FVector(0, 0, Scale.Z * Grid.GetTileSize() + 16.f));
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
	if (State.IsDestructible())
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
		Text += State.bDamageable ? TEXT("\nРазрушение: задача провалена") : TEXT("\nНеуязвим");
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
