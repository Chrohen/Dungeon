#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Data/BattlefieldConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "HighResScreenshot.h"
#include "ShaderCompiler.h"
#include "UI/ExpeditionFlowWidget.h"

namespace Art07
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase& InTest) : Test(InTest) {}

	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 150) { Test.AddError(TEXT("Scenario capture timed out")); return true; }
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) { return false; }
		Next = Now + 1.5;
		if (!Pending.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}

		UWorld* World = GEngine->GameViewport->GetWorld();
		auto& Battle = *World->GetSubsystem<UBattleSubsystem>();
		auto& Expedition = *World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
		if (!Initial.IsSet()) { Initial = Expedition.CaptureState(); }
		if (!Battle.IsPlayerTurn())
		{
			TArray<UUserWidget*> Flows;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
			if (!Flows.IsEmpty()) { CastChecked<UExpeditionFlowWidget>(Flows[0])->HandleAction(EExpeditionUIAction::Depart); }
			return false;
		}
		if (Stage == 3) { return true; }
		auto* Route = LoadObject<UExpeditionDefinition>(nullptr,
			TEXT("/Game/Data/TargetProgression/DA_Expedition_TargetProgression.DA_Expedition_TargetProgression"));
		if (!Route || Route->Floors.Num() != 3) { Test.AddError(TEXT("Expected three route floors")); return true; }
		auto* Floor = Route->Floors[Stage].LoadSynchronous();
		if (!Test.TestNotNull(TEXT("route floor"), Floor)) { return true; }
		TArray<FString> Errors;
		if (!Floor->ValidateConfiguration(Errors)) { Test.AddError(FString::Join(Errors, TEXT("; "))); return true; }
		if (Stage > 0 && !bFloorStarted)
		{
			FString Error;
			if (!Expedition.RestoreState(Initial.GetValue(), Error)
				|| !Expedition.StartExpedition(Initial->SelectedHeroIds, *Route, Error)
				|| !Expedition.StartFloor(Battle, Floor, Battle.GetGrid(), Error))
			{
				Test.AddError(Error);
				return true;
			}
			// Let the preparation widget enter and confirm through the normal UI on the next tick.
			bFloorStarted = true;
			return false;
		}
		bFloorStarted = false;
		Test.TestTrue(TEXT("first turn"), Battle.IsPlayerTurn());
		Test.TestEqual(TEXT("route field"), Battle.GetConfig()->GetName(), FString::Printf(TEXT("DA_Field_%d_Target"), Stage+1));
		Test.TestEqual(TEXT("two seals"), Battle.GetScenario().SealIds.Num(), 2);
		TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Battle.GetGrid());
		int32 Batches = 0;
		for (auto* Mesh : Meshes)
		{
			if (!Mesh->GetStaticMesh() || Mesh->GetStaticMesh()->GetName() != TEXT("Cube") || !Mesh->GetInstanceCount()) { continue; }
			Test.TestEqual(TEXT("single stone LOD"), Mesh->GetStaticMesh()->GetNumLODs(), 1);
			Test.TestNotNull(TEXT("material"), Mesh->GetMaterial(0));
			Test.TestFalse(TEXT("no collision"), Mesh->IsCollisionEnabled());
			++Batches;
		}
		Test.TestTrue(TEXT("stone batches including accents"), Batches >= (Stage ? 8 : 7));
		++Stage;
		Capture(*FString::Printf(TEXT("floor-%d"), Stage));
		return false;
	}

private:
	void Capture(const TCHAR* Name)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		Pending = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-07")
			/ FString::Printf(TEXT("%d-%s.png"), FMath::RoundToInt(Size.Y), Name);
	}

	FAutomationTestBase& Test;
	TOptional<FExpeditionSaveState> Initial;
	bool bFloorStarted = false;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;

	FString Pending;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt07, "Dungeon.Art.FloorSets", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt07::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Run in L_Battle -game -DungeonNoSave with rendering."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art07::FCapture(*this));
	return true;
}
#endif
