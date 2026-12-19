#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/BattlePlayerController.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "HighResScreenshot.h"
#include "ImageUtils.h"
#include "Input/BattleSelectionComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ShaderCompiler.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"

namespace Art01
{
using ELayer = EGridHighlightLayer;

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
			Test->AddError(TEXT("ART-01 capture timed out"));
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
		auto* Layers = Grid->GetHighlight();
		auto* Selection = PC->GetSelection();
		auto* Camera = PC->GetViewTarget()->FindComponentByClass<UCameraComponent>();
		if (!Test->TestNotNull(TEXT("Battle camera"), Camera)) return true;
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-01");
		if (Stage == 0)
		{
			if (!Test->TestEqual(TEXT("Heroes"), Battle->GetHeroes().Num(), 3)) return true;
			Test->TestEqual(TEXT("Skeletons"), Battle->GetLivingMonsters().Num(), 3);
			Test->TestEqual(TEXT("Width"), Grid->GetModel().Width, 8);
			Test->TestEqual(TEXT("Height"), Grid->GetModel().Height, 8);
			Test->TestTrue(TEXT("Intents"), !Battle->GetIntentViews().IsEmpty());
			PC->SetActorTickEnabled(false);
			Grid->RebuildTileVisuals(false);
			Selection->SelectHeroFromCard(Battle->GetHeroes()[0]);
			Layers->SetLayerTiles(ELayer::SpawnWarning, {{6, 2}, {7, 3}});
			Test->TestTrue(TEXT("Movement"), Layers->GetLayerTileCount(ELayer::Reachable) > 0);
			Test->TestTrue(TEXT("Threat"), Layers->GetLayerTileCount(ELayer::Threat) > 0);
			auto& PP = Camera->PostProcessSettings;
			Camera->PostProcessBlendWeight = 1;
			PP.bOverride_AutoExposureMethod = PP.bOverride_AutoExposureBias = true;
			PP.AutoExposureMethod = AEM_Manual;
			PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
			PP.AutoExposureApplyPhysicalCameraExposure = false;
			PP.AutoExposureBias = 1;
			Test->AddInfo(FString::Printf(TEXT("Camera %s %s width %.2f tile %.2f"), *Camera->GetComponentLocation().ToString(),
				*Camera->GetComponentRotation().ToString(), Camera->OrthoWidth, Grid->GetTileSize()));
			Pending = Dir / TEXT("original.png");
		}
		else if (Stage == 1)
		{
			auto* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			if (!Test->TestNotNull(TEXT("Stone proxy material"), Base)) return true;
			TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Grid);
			int32 Tiles = 0;
			for (auto* Mesh : Meshes)
			{
				if (!Mesh->GetStaticMesh() || Mesh->GetStaticMesh()->GetName() != TEXT("tileBrickA_medium")) continue;
				Tiles += Mesh->GetInstanceCount();
				for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
				{
					auto* MID = Mesh->CreateDynamicMaterialInstance(Slot, Base);
					MID->SetVectorParameterValue(TEXT("Color"), Slot ? FLinearColor(.045f,.037f,.035f) : FLinearColor(.11f,.092f,.085f));
				}
			}
			Test->TestEqual(TEXT("Stone tiles"), Tiles, 64);
			auto& PP = Camera->PostProcessSettings;
			PP.AutoExposureBias = 0;
			PP.bOverride_ColorGain = true;
			PP.ColorGain = FVector4(1.08, 1, .91, 1);
			const float S = Grid->GetTileSize();
			auto Point = [Grid, S](double X, double Y)
			{
				return Grid->GridToWorld({0,0}) + FVector(X*S,Y*S,.5);
			};
			for (int32 I = 0; I <= 8; ++I)
			{
				DrawDebugLine(World, Point(I-.5,-.5), Point(I-.5,7.5), FColor::Black, false, 90, 0, 2);
				DrawDebugLine(World, Point(-.5,I-.5), Point(7.5,I-.5), FColor::Black, false, 90, 0, 2);
			}
			// Trace the actual threat instances, including those under units.
			const auto* Threats = Layers->GetLayerInstances(ELayer::Threat);
			if (!Test->TestNotNull(TEXT("Threat instances"), Threats)) return true;
			for (int32 Index = 0; Index < Threats->GetInstanceCount(); ++Index)
			{
				FTransform Transform;
				Threats->GetInstanceTransform(Index, Transform, true);
				for (int32 X : {-1, 1})
				{
					for (int32 Y : {-1, 1})
					{
						const FVector Corner = Transform.GetLocation() + FVector(.39*S*X, .39*S*Y, 2);
						for (FVector Arm : {FVector(.18*S*X,0,0), FVector(0,.18*S*Y,0)})
						{
							DrawDebugLine(World, Corner, Corner-Arm, FColor::White, false, 90, 0, 3);
						}
					}
				}
			}
			// Two inset chevrons distinguish the warning from a threat in monochrome.
			for (FIntPoint Tile : {FIntPoint(6,2), FIntPoint(7,3)})
			{
				for (double D : {-.12, .12})
				{
					FVector Tip = Point(Tile.X+D+.1, Tile.Y+D+.1) + FVector(0,0,3);
					for (FVector Offset : {FVector(.24,0,0), FVector(0,.24,0)})
						DrawDebugLine(World, Tip, Tip-Offset*S, FColor(255,220,140), false, 90, 0, 5);
				}
			}
			const auto* Moves = Layers->GetLayerInstances(ELayer::Reachable);
			if (!Test->TestNotNull(TEXT("Movement instances"), Moves)) return true;
			for (int32 Index = 0; Index < Moves->GetInstanceCount(); ++Index)
			{
				FTransform Transform;
				Moves->GetInstanceTransform(Index, Transform, true);
				const FVector Center = Transform.GetLocation() + FVector(0,0,4);
				// Keep the pip through the movement shot (+2s), clear before aiming (+6s).
				DrawDebugLine(World, Center, Center + FVector(0,0,2), FColor::White, false, 4, 0, 9);
			}
			Pending = Dir / TEXT("move.png");
		}
		else if (Stage == 2)
		{
			Selection->ClearSelection();
			Selection->SelectHeroFromCard(Battle->GetHeroes().Last());
			Selection->SelectAbility(0);
			Test->TestEqual(TEXT("Aim"), Selection->GetState(), ESelectionState::Aiming);
			Test->TestTrue(TEXT("Targets"), Layers->GetLayerTileCount(ELayer::Targetable) > 0);
			Test->TestEqual(TEXT("Warnings"), Layers->GetLayerTileCount(ELayer::SpawnWarning), 2);
			Pending = Dir / TEXT("aim.png");
		}
		else
		{
			for (const TCHAR* Name : {TEXT("move"), TEXT("aim")})
			{
				FImage Frame;
				const FString Path = Dir / Name;
				if (!Test->TestTrue(TEXT("Read capture"), FImageUtils::LoadImage(*(Path + TEXT(".png")), Frame))) continue;
				if (!Test->TestTrue(TEXT("BGRA screenshot"), Frame.Format == ERawImageFormat::BGRA8)) continue;
				for (auto& Pixel : Frame.AsBGRA8())
				{
					const uint8 Y = FMath::RoundToInt(.2126*Pixel.R + .7152*Pixel.G + .0722*Pixel.B);
					Pixel = FColor(Y,Y,Y);
				}
				Test->TestTrue(TEXT("Save luma"), FImageUtils::SaveImageByExtension(*(Path + TEXT("-gray.png")), Frame));
			}
			return true;
		}
		++Stage;
		return false;
	}
private:
	FAutomationTestBase* Test;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	FString Pending;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt01, "Dungeon.Art.ControlScene", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt01::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Use L_Battle -game -DungeonNoSave with rendering"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art01::FCapture(this));
	return true;
}
#endif
