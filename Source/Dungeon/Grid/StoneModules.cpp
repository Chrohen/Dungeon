#include "Grid/DungeonGridActor.h"
#include "Battle/BattleSubsystem.h"
#include "Data/BattlefieldConfig.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// Dimensions are percentages of a tile. Engine Cube has a centred pivot and 100 cm sides.
	void AddBlock(UInstancedStaticMeshComponent* Batch, FVector Center, float Unit, FVector Offset,
		FVector Size, FRotator Rotation = FRotator::ZeroRotator)
	{
		Batch->AddInstance(FTransform(Rotation, Center + Offset * Unit, Size * (Unit / 100.f)));
	}

	uint32 Pattern(FIntPoint Tile)
	{
		return HashCombineFast(uint32(Tile.X) * 73856093u, uint32(Tile.Y) * 19349663u);
	}
}

void ADungeonGridActor::BuildStoneModules(const TArray<FIntPoint>& Floor, const TArray<FIntPoint>& Blocks)
{
	if (Floor.IsEmpty() && Blocks.IsEmpty()) { return; }
	auto Batch = [this](FLinearColor Tint)
	{
		auto* Mesh = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Mesh->SetStaticMesh(StoneCube);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetupAttachment(GetRootComponent());
		Mesh->CreateDynamicMaterialInstance(0, StoneMaterial)->SetVectorParameterValue(TEXT("Color"), Tint);
		Mesh->RegisterComponent();
		TileMeshes.Add(Mesh);
		return Mesh;
	};
	auto* Mortar = Batch({.002f,.0015f,.002f});
	auto* Basalt = Batch({.009f,.007f,.008f});
	// Only the authored route fields opt in. Test fields and custom layouts keep the original stone.
	const FName Field = Config->GetOutermost()->GetFName();
	const bool bSlate = Field == TEXT("/Game/Data/TargetProgression/DA_Field_2_Target");
	const bool bVault = Field == TEXT("/Game/Data/TargetProgression/DA_Field_3_Target");
	const FLinearColor Wash = bSlate ? FLinearColor(.65f,.96f,1.42f)
		: bVault ? FLinearColor(.94f,.65f,.88f) : FLinearColor::White;
	auto* Lip = Batch(bVault ? FLinearColor(.055f,.029f,.014f) : Wash * FLinearColor(.038f,.027f,.020f));
	UInstancedStaticMeshComponent* Slabs[] = {
		Batch(Wash * FLinearColor(.026f,.019f,.016f)), Batch(Wash * FLinearColor(.034f,.024f,.019f)),
		Batch(Wash * FLinearColor(.021f,.017f,.018f))};
	auto* Trim = bSlate ? Batch({.074f,.085f,.095f}) : bVault ? Batch({.145f,.069f,.021f}) : nullptr;
	Accents = Batch({.25f,.126f,.038f});
	Accents->SetCastShadow(false);
	const float Unit = TileSize / 100.f;
	auto Foundation = [&](FIntPoint Tile)
	{
		const FVector C = GridToLocal(Tile);
		AddBlock(Mortar, C, Unit, {0,0,-17}, {100,100,28});
		AddBlock(Basalt, C, Unit, {0,0,-10}, {96,96,17});
		// The back wall is outside the picking rectangle. Near cornices stay below the play surface.
		for (int32 Axis = 0; Axis < 2; ++Axis)
		{
			const bool bPier = (Tile[1-Axis] % 3) == 0;
			auto Course = [&](double Side, double Z, double Depth, double Length, double Height,
				UInstancedStaticMeshComponent* Material)
			{
				FVector Offset(0,0,Z), Size(0,0,Height);
				Offset[Axis] = Side;
				Size[Axis] = Depth;
				Size[1-Axis] = Length;
				AddBlock(Material, C, Unit, Offset, Size);
			};
			if (Tile[Axis] == 0)
			{
				const bool bCorner = Tile[1-Axis] == 0;
				Course(-62,bCorner ? -15 : -8,24,99,bCorner ? 32 : 46,Basalt);
				Course(-62,bCorner ? 4 : 18,24,97,6,Slabs[2]);
				if (bPier && !bCorner)
				{
					Course(-64,24,27,32,16,Basalt);
					Course(-64,34,30,36,4,Lip);
					if (bVault)
					{
						Course(-64,38,25,30,4,Trim);
						Course(-64,43,18,22,6,Basalt);
					}
				}
				if (!bCorner && bSlate)
				{
					Course(-62,bPier ? 37 : 22,24,12,2,Trim);
					Course(bPier ? -48 : -49,bPier ? 26 : 12,2,12,bPier ? 20 : 18,Trim);
				}
				if (!bCorner && bVault)
				{
					Course(-49,12,2,96,4,Trim);
					if (!bPier) { Course(-62,22,8,96,2,Trim); }
				}
			}
			if (Tile[Axis] == (Axis ? Model.Height : Model.Width) - 1)
			{
				Course(52,-9,6,96,7,Lip);
				Course(52,-24,6,97,13,Basalt);
				if (bPier) { Course(55,-19,6,14,26,Slabs[1]); }
				if (bSlate) { Course(bPier ? 59 : 56,-17,2,12,21,Trim); }
				if (bVault)
				{
					Course(56,-10,2,96,3,Trim);
					Course(56,-23,2,96,3,Trim);
				}
			}
		}
	};
	for (FIntPoint Tile : Floor)
	{
		Foundation(Tile);
		const FVector C = GridToLocal(Tile);
		const uint32 Code = Pattern(Tile);
		auto* Stone = Slabs[Code % 3];
		AddBlock(Lip, C, Unit, {0,0,-1}, {95,95,1});
		AddBlock(Stone, C, Unit, {0,0,-.5}, {92,92,1});
		// Short hairline fractures terminate inside the slab, clear of all tactical overlays.
		if ((Code >> 5) % 3 == 0)
		{
			const double Sign = Code & 8 ? 1 : -1;
			AddBlock(Basalt, C, Unit, {Sign*36,18,.08}, {21,1.4,.16}, FRotator(0,Sign*24,0));
			AddBlock(Basalt, C, Unit, {Sign*23,16,.08}, {9,1.2,.16}, FRotator(0,-Sign*39,0));
		}
		else if ((Code >> 5) % 3 == 1)
		{
			// A repaired corner with two short, recessed-looking seams.
			AddBlock(Basalt, C, Unit, {-36,36,.08}, {27,1.5,.16}, FRotator(0,45,0));
			AddBlock(Lip, C, Unit, {-38,38,.08}, {20,1,.16}, FRotator(0,45,0));
		}
		if ((Code >> 8) % 9 == 0) { AccentCandidates.Add(Tile); }
	}
	for (FIntPoint Tile : Blocks)
	{
		Foundation(Tile);
		const FVector C = GridToLocal(Tile);
		AddBlock(Basalt, C, Unit, {0,0,3}, {92,92,10});
		const double Sign = (Tile.X + Tile.Y) % 2 ? 1 : -1;
		AddBlock(Slabs[2], C, Unit, {-18*Sign,-9,23}, {39,60,37}, FRotator(12,16*Sign,9));
		AddBlock(Basalt, C, Unit, {21*Sign,9,19}, {34,52,29}, FRotator(-20,-18*Sign,8));
		AddBlock(Slabs[0], C, Unit, {-13*Sign,31,12}, {30,19,16}, FRotator(0,12,13));
		AddBlock(Lip, C, Unit, {11*Sign,-30,14}, {24,19,20}, FRotator(15,18,0));
		if (Sign > 0) { AddBlock(Slabs[1], C, Unit, {-5,-4,42}, {46,26,15}, FRotator(-15,-32,8)); }
	}
}

void ADungeonGridActor::RefreshStoneAccents(const UBattleSubsystem& Battle)
{
	if (!Accents) { return; }
	Accents->ClearInstances();
	const float Unit = TileSize / 100.f;
	const auto& Evac = Battle.GetEvacuationState();
	int32 Remaining = Model.Tiles.Num() / 10;
	for (FIntPoint Tile : AccentCandidates)
	{
		if (!Remaining) { break; }
		if (Model.IsObjectOccupied(Tile) || Evac.EntranceTiles.Contains(Tile) || Evac.ExitTiles.Contains(Tile)) { continue; }
		const FVector C = GridToLocal(Tile);
		for (int32 I = 0; I < 3; ++I)
		{
			AddBlock(Accents, C, Unit, {-30.+I*7,-27.,.18}, {4, I == 1 ? 15. : 8., .36}, FRotator(0,25,0));
		}
		--Remaining;
	}
	// Broken brass frame follows the objective lifetime, independent of the underlying terrain.
	for (const auto& Object : Battle.GetObjects())
	{
		if (Object.bDestroyed || !Object.IsDestructible()) { continue; }
		const FVector C = GridToLocal(Object.Position);
		for (double X : {-1.,1.})
		{
			for (double Y : {-1.,1.})
			{
				AddBlock(Accents, C, Unit, {30*X,36*Y,.25}, {16,4,.5});
				AddBlock(Accents, C, Unit, {36*X,28*Y,.25}, {4,12,.5});
			}
		}
	}
}
