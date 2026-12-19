#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/BattlePlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "HighResScreenshot.h"
#include "Input/BattleSelectionComponent.h"
#include "ShaderCompiler.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"

#include "Abilities/AbilityRules.h"
#include "Core/DungeonCollision.h"
#include "Data/BattlefieldConfig.h"
#include "Data/TileTypeDefinition.h"
#include "Grid/GridPathfinder.h"
#include "Grid/ScenarioPresentationComponent.h"
#include "Misc/FileHelper.h"

namespace Art03
{
void CheckModules(FAutomationTestBase& Test, ADungeonGridActor& Grid)
{
	int32 Foundations = 0;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(&Grid);
	for (const auto* Mesh : Meshes)
	{
		if (!Mesh->GetStaticMesh() || Mesh->GetStaticMesh()->GetName() != TEXT("Cube")) { continue; }
		Test.TestTrue(TEXT("Visual only"), Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		Test.TestFalse(TEXT("No navigation"), Mesh->CanEverAffectNavigation());
		for (int32 I = 0; I < Mesh->GetInstanceCount(); ++I)
		{
			FTransform Local;
			Mesh->GetInstanceTransform(I, Local, false);
			if (Local.GetScale3D().Equals(FVector(1,1,.28), .001)) { ++Foundations; }
		}
	}
	Test.TestEqual(TEXT("Exactly one foundation per tile"), Foundations, 64);
}

FString Snapshot(FAutomationTestBase& Test, ADungeonGridActor& Grid, UBattleSubsystem* Battle)
{
	const FGridModel& Model = Grid.GetModel();
	FString Record;
	for (FIntPoint Start : {FIntPoint(0,4), FIntPoint(3,3)})
	{
		FPathQuery Query;
		Query.Origin = Start;
		Query.MovePoints = 5;
		const auto Area = FGridPathfinder::ComputeReachable(Model, Query);
		Record += FString::Printf(TEXT("From %s destinations %d\n"), *Start.ToString(), Area.GetDestinations().Num());
		for (FIntPoint Tile : Area.GetDestinations())
		{
			TArray<FIntPoint> Path;
			Test.TestTrue(TEXT("Path exists"), FGridPathfinder::BuildPath(Area, Tile, Path));
			Record += FString::Printf(TEXT("  %s cost %d via"), *Tile.ToString(), Area.Nodes[Tile].Cost);
			for (FIntPoint Step : Path) { Record += TEXT(" ") + Step.ToString(); }
			Record += TEXT("\n");
		}
		for (auto Dir : {EGridDirection::Up, EGridDirection::Right, EGridDirection::Down, EGridDirection::Left})
		{
			const FIntPoint Hit = FAbilityRules::TraceProjectile(Model, Start, Dir, 7);
			Record += FString::Printf(TEXT("Ray %d -> %s\n"), int32(Dir), *Hit.ToString());
		}
	}
	if (Battle)
	{
		for (auto* Hero : Battle->GetHeroes())
		{
			TArray<FIntPoint> Targets;
			Test.TestTrue(TEXT("Ability"), Battle->GetSelectableTiles(Hero, 0, Targets));
			for (FIntPoint Tile : Targets)
			{
				FAbilityOutcome Outcome;
				Test.TestTrue(TEXT("Preview"), Battle->PreviewAbility(Hero, 0, Tile, Outcome));
				Record += FString::Printf(TEXT("Cast %s -> %s hit %s"), *Hero->GridPosition.ToString(),
					*Tile.ToString(), *Outcome.Cast.TargetPoint.ToString());
				for (const auto& Event : Outcome.Events)
				{
					Record += FString::Printf(TEXT(" event %d target %u amount %d"), int32(Event.Type), GetTypeHash(Event.GetTarget()), Event.Amount);
				}
				Record += TEXT("\n");
			}
		}
	}
	for (int32 Y = 0; Y < Model.Height; ++Y)
	{
		for (int32 X = 0; X < Model.Width; ++X)
		{
			const FIntPoint Tile(X,Y);
			Record += FString::Printf(TEXT("Pick %d %d"), X,Y);
			for (FVector Offset : {FVector::ZeroVector, FVector(49,0,0), FVector(-49,0,0), FVector(0,49,0),
				FVector(0,-49,0), FVector(-23,-27,0)})
			{
				const FVector P = Grid.GridToWorld(Tile) + Offset;
				for (auto Channel : {ECC_Grid, ECC_Unit, ECC_Objective})
				{
					FHitResult Hit;
					const FVector Delta(500,500,707.107);
					Grid.GetWorld()->LineTraceSingleByChannel(Hit, P+Delta, P-Delta, Channel);
					if (Channel == ECC_Grid)
					{
						FIntPoint Pick;
						Test.TestTrue(TEXT("PickPlane"), Hit.GetActor() == &Grid && Grid.WorldToGrid(Hit.ImpactPoint, Pick) && Pick == Tile);
					}
					else
					{
						Test.TestTrue(TEXT("No terrain interception"), Hit.GetActor() != &Grid);
						Record += TEXT(" ") + GetNameSafe(Hit.GetActor());
					}
				}
			}
			Record += TEXT("\n");
		}
	}
	return Record;
}

// Only the disposable -game world is modified. Keep the real first-turn intents.
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 120)
		{
			Test->AddError(TEXT("ART-03 capture timed out"));
			return true;
		}
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) return false;
		Next = Now + 2;
		if (!Pending.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}
		UWorld* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		auto* PC = Cast<ABattlePlayerController>(World->GetFirstPlayerController());
		if (!PC || !Battle || !Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Flows;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
			if (!Flows.IsEmpty()) CastChecked<UExpeditionFlowWidget>(Flows[0])->HandleAction(EExpeditionUIAction::Depart);
			return false;
		}
		auto* Grid = Battle->GetGrid();
		auto* Selection = PC->GetSelection();
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-03");
		if (Stage == 0)
		{
			if (!Test->TestEqual(TEXT("Control field"), Battle->GetConfig()->GetName(), FString(TEXT("DA_Field_1_Target")))) return true;
			PC->SetActorTickEnabled(false);
			Grid->RebuildTileVisuals(false);
			const FBox Box = Battle->GetConfig()->DefaultTileType->Mesh->GetBoundingBox();
			Test->AddInfo(FString::Printf(TEXT("Original mesh bounds %s / %s"), *Box.Min.ToString(), *Box.Max.ToString()));
			Baseline = Snapshot(*Test, *Grid, Battle);
			Pending = Dir / TEXT("before.png");
		}
		else if (Stage == 1)
		{
			Grid->RebuildTileVisuals();
			Grid->RefreshStoneAccents(*Battle);
			Pending = Dir / TEXT("after.png");
		}
		else if (Stage == 2)
		{
			CheckModules(*Test, *Grid);
			const FString After = Snapshot(*Test, *Grid, Battle);
			Test->TestTrue(TEXT("Identical field commands"), Baseline == After);
			Test->TestTrue(TEXT("Write baseline"), FFileHelper::SaveStringToFile(Baseline, *(Dir / TEXT("before.txt"))));
			Test->TestTrue(TEXT("Write result"), FFileHelper::SaveStringToFile(After, *(Dir / TEXT("after.txt"))));
			Selection->SelectHeroFromCard(Battle->GetHeroes()[0]);
			Pending = Dir / TEXT("move.png");
		}
		else if (Stage == 3)
		{
			Selection->ClearSelection();
			Selection->SelectHeroFromCard(Battle->GetHeroes().Last());
			Selection->SelectAbility(0);
			if (!Test->TestTrue(TEXT("Targets"), !Selection->GetCachedTargetable().IsEmpty())) return true;
			FCursorTarget Target;
			Target.bOnGrid = true;
			Target.Tile = Selection->GetCachedTargetable().Last();
			Selection->HandleHover(Target);
			Pending = Dir / TEXT("aim.png");
		}
		else if (Stage == 4)
		{
			Selection->ClearSelection();
			auto* Block = LoadObject<UTileTypeDefinition>(nullptr, TEXT("/Game/Data/DA_Tile_Stalagmite.DA_Tile_Stalagmite"));
			if (!Test->TestNotNull(TEXT("Stalagmite"), Block)) return true;
			Test->TestFalse(TEXT("Blocked"), Block->bPassable);
			auto* Copy = DuplicateObject<UBattlefieldConfig>(Battle->GetConfig(), GetTransientPackage());
			for (FIntPoint Tile : {FIntPoint(0,5), FIntPoint(2,4), FIntPoint(6,3), FIntPoint(7,2)})
			{
				FTileOverride& Entry = Copy->TileOverrides.AddDefaulted_GetRef();
				Entry.Coord = Tile;
				Entry.Type = Block;
			}
			// A second floor renderer with its own pick plane. Keep the battle model untouched.
			Grid->SetActorHiddenInGame(true);
			Grid->SetActorEnableCollision(false);
			auto* Other = World->SpawnActorDeferred<ADungeonGridActor>(Grid->GetClass(), Grid->GetActorTransform());
			if (!Test->TestNotNull(TEXT("Fixture"), Other)) return true;
			Other->GetScenarioPresentation()->DestroyComponent();
			Other->FinishSpawning(Grid->GetActorTransform());
			Other->BuildFromConfig(Copy);
			Other->RebuildTileVisuals(false);
			Fixture = Other;
		}
		else if (Stage == 5 && Fixture.IsValid())
		{
			Baseline = Snapshot(*Test, *Fixture.Get(), nullptr);
			Fixture->RebuildTileVisuals();
			Pending = Dir / TEXT("blocks.png");
		}
		else
		{
			if (Test->TestTrue(TEXT("Fixture remains valid"), Fixture.IsValid()))
			{
				CheckModules(*Test, *Fixture.Get());
				Test->TestTrue(TEXT("Rubble stops shots"), FAbilityRules::TraceProjectile(
					Fixture->GetModel(), {0,4}, EGridDirection::Right, 7) == FIntPoint(2,4));
				const FString After = Snapshot(*Test, *Fixture.Get(), nullptr);
				Test->TestTrue(TEXT("Same routes under rubble"), Baseline == After);
				Test->TestTrue(TEXT("Write fixture"), FFileHelper::SaveStringToFile(After, *(Dir / TEXT("blocks.txt"))));
				Fixture->Destroy();
			}
			Grid->SetActorHiddenInGame(false);
			Grid->SetActorEnableCollision(true);
			PC->SetActorTickEnabled(true);
			return true;
		}
		++Stage;
		return false;
	}
private:
	FAutomationTestBase* Test;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	FString Pending, Baseline;
	TWeakObjectPtr<ADungeonGridActor> Fixture;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt03, "Dungeon.Art.StoneModules", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt03::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Use L_Battle -game -DungeonNoSave with rendering"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art03::FCapture(this));
	return true;
}
#endif


