#include "World/NATerrainManager.h"

#include "NullAction.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Core/NAAssetSettings.h"
#include "World/NAWorldEnvironment.h"
#include "Misc/PackageName.h"

// ----- World shape --------------------------------------------------------------------------------

namespace NATerrainDetail
{
	/** The player's graphics level for a setting (0 Low, 1 Medium, 2 High, 3 Ultra; 4 Cinematic counts as Ultra). */
	int32 QualityLevel(bool bFoliage)
	{
		const UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
		if (!Settings)
		{
			return 2;
		}
		return FMath::Clamp(bFoliage ? Settings->GetFoliageQuality() : Settings->GetViewDistanceQuality(), 0, 3);
	}

	float SmoothStep(float Edge0, float Edge1, float X)
	{
		const float T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	float Noise(float X, float Y, float Scale, const FVector2D& Offset)
	{
		return FMath::PerlinNoise2D(FVector2D(X / Scale, Y / Scale) + Offset);
	}

	enum ESurface : int32 { Grass, ForestFloor, Rock, Snow, Sand, RedRock, SurfaceCount };

	const FLinearColor SurfaceColors[SurfaceCount] =
	{
		FLinearColor(0.16f, 0.30f, 0.08f), // Grass
		FLinearColor(0.08f, 0.14f, 0.05f), // Forest floor
		FLinearColor(0.22f, 0.21f, 0.20f), // Rock
		FLinearColor(0.85f, 0.87f, 0.92f), // Snow
		FLinearColor(0.42f, 0.36f, 0.24f), // Sand / lake mud / desert
		FLinearColor(0.45f, 0.22f, 0.12f), // Red desert rock (mesa cliffs)
	};

	ESurface SurfaceAt(float X, float Y, float Height, const FVector& Normal)
	{
		if (Height < NATerrain::WaterLevel() + 60.f) { return Sand; }
		if (FVector2D::Distance(FVector2D(X, Y), NATerrain::CraterCenter()) < 3000.f) { return Rock; } // Ash floor.
		const NATerrain::FBiomeWeights Biome = NATerrain::BiomeWeightsAt(X, Y);
		if (Height > NATerrain::SnowLine() + Noise(X, Y, 3000.f, FVector2D(5.3f, 1.7f)) * 2500.f && Biome.Mountains > 0.25f) { return Snow; }
		if (Biome.Desert > 0.5f) { return Normal.Z < 0.8f ? RedRock : Sand; }
		if (Normal.Z < 0.78f) { return Rock; }
		return NATerrain::ForestDensityAt(X, Y) > 0.5f ? ForestFloor : Grass;
	}
}

// ----- Biomes -------------------------------------------------------------------------------------

NATerrain::EBiome NATerrain::FBiomeWeights::Dominant() const
{
	EBiome Best = EBiome::Grassland;
	float BestWeight = Grassland;
	if (Forest > BestWeight)    { Best = EBiome::Forest;    BestWeight = Forest; }
	if (Mountains > BestWeight) { Best = EBiome::Mountains; BestWeight = Mountains; }
	if (Desert > BestWeight)    { Best = EBiome::Desert; }
	return Best;
}

NATerrain::FBiomeWeights NATerrain::BiomeWeightsAt(float X, float Y)
{
	using namespace NATerrainDetail;

	// Wobble the coordinates so the borders between lands wander instead of running in straight lines.
	const float WX = X + Noise(X, Y, 220000.f, FVector2D(3.3f, 7.1f)) * 130000.f;
	const float WY = Y + Noise(X, Y, 220000.f, FVector2D(-5.9f, 2.2f)) * 130000.f;

	// One score per direction (west, south, north, east); a soft maximum blends neighbours.
	const float Scores[4] = { -WY, -WX, WX, WY };
	float Best = Scores[0];
	for (int32 Index = 1; Index < 4; ++Index) { Best = FMath::Max(Best, Scores[Index]); }
	float Weights[4];
	float Sum = 0.f;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Weights[Index] = FMath::Exp((Scores[Index] - Best) / 22000.f);
		Sum += Weights[Index];
	}

	// The start area (arena, cabin, crater, lake) is grassland, fading out 400-800 m from the middle.
	const float Hub = 1.f - SmoothStep(40000.f, 80000.f, FVector2D(X, Y).Size());
	FBiomeWeights Out;
	Out.Grassland = Weights[0] / Sum * (1.f - Hub) + Hub;
	Out.Forest    = Weights[1] / Sum * (1.f - Hub);
	Out.Mountains = Weights[2] / Sum * (1.f - Hub);
	Out.Desert    = Weights[3] / Sum * (1.f - Hub);
	return Out;
}

NATerrain::EBiome NATerrain::BiomeAt(float X, float Y)
{
	return BiomeWeightsAt(X, Y).Dominant();
}

FString NATerrain::BiomeName(EBiome Biome)
{
	switch (Biome)
	{
	case EBiome::Forest:    return TEXT("Whispering Pines");
	case EBiome::Mountains: return TEXT("Frostfang Peaks");
	case EBiome::Desert:    return TEXT("Ember Desert");
	default:                return TEXT("Ashen Grassland");
	}
}

float NATerrain::HeightAt(float X, float Y)
{
	using namespace NATerrainDetail;

	const FBiomeWeights Biome = BiomeWeightsAt(X, Y);

	// Rolling hills at three scales: gentle on the grassland, rougher in the forest, flat in the desert.
	const float Hills = Noise(X, Y, 18000.f, FVector2D(17.3f, 41.9f)) * 900.f
		+ Noise(X, Y, 6000.f, FVector2D(-8.1f, 3.3f)) * 260.f
		+ Noise(X, Y, 1500.f, FVector2D(2.7f, -19.4f)) * 35.f + 150.f;
	float Height = Hills * (Biome.Grassland * 0.7f + Biome.Forest * 1.3f + Biome.Mountains + Biome.Desert * 0.35f);
	// Broad valleys and highlands across the big map.
	Height += Noise(X, Y, 90000.f, FVector2D(9.1f, -4.4f)) * 2500.f * (Biome.Grassland * 0.5f + Biome.Forest + Biome.Mountains);

	// Frostfang Peaks: sharp ridged mountains up to ~550 m, with smaller ridges on their flanks.
	const float Ridge = 1.f - FMath::Abs(Noise(X, Y, 26000.f, FVector2D(-31.7f, 12.1f)));
	const float SmallRidge = 1.f - FMath::Abs(Noise(X, Y, 9000.f, FVector2D(14.2f, -6.6f)));
	Height += (Ridge * Ridge * 45000.f + SmallRidge * SmallRidge * 8000.f) * Biome.Mountains * Biome.Mountains;

	// Ember Desert: long wind-shaped dunes and flat-topped red mesas with cliff sides.
	const float DuneWarp = Noise(X, Y, 20000.f, FVector2D(6.6f, 21.4f)) * 4.f;
	const float Dune = 1.f - FMath::Abs(FMath::Sin((X * 0.8f + Y * 0.6f) / 5000.f + DuneWarp));
	Height += (Dune * Dune * 700.f + Noise(X, Y, 40000.f, FVector2D(-2.2f, 9.9f)) * 600.f) * Biome.Desert;
	const float Mesa = SmoothStep(0.35f, 0.42f, Noise(X, Y, 35000.f, FVector2D(-12.3f, 8.8f)));
	Height += Mesa * 3500.f * SmoothStep(0.5f, 0.9f, Biome.Desert);

	// World's Edge: the map ends in cliffs nobody can climb.
	const float EdgeDistance = FMath::Max(FMath::Abs(X), FMath::Abs(Y));
	Height += SmoothStep(MapHalfSize() - 25000.f, MapHalfSize(), EdgeDistance) * 60000.f;

	// Mirror Lake: a basin below the water line.
	const float LakeDistance = FVector2D::Distance(FVector2D(X, Y), LakeCenter());
	Height = FMath::Lerp(Height, -900.f, 1.f - SmoothStep(4500.f, 9500.f, LakeDistance));

	// Flat ground around the test arena (square, matching its walls) and the cabin pad.
	const float ArenaDistance = FMath::Max(FMath::Abs(X), FMath::Abs(Y));
	Height = FMath::Lerp(Height, -5.f, 1.f - SmoothStep(4600.f, 7500.f, ArenaDistance));
	const float CabinDistance = FVector2D::Distance(FVector2D(X, Y), CabinCenter());
	Height = FMath::Lerp(Height, -5.f, 1.f - SmoothStep(1100.f, 2200.f, CabinDistance));

	// Ash Crater: a flat bowl with a ring-shaped rim (boss arena).
	const float CraterDistance = FVector2D::Distance(FVector2D(X, Y), CraterCenter());
	Height = FMath::Lerp(Height, -120.f, 1.f - SmoothStep(2400.f, 3800.f, CraterDistance));
	const float RimOffset = (CraterDistance - 3200.f) / 450.f;
	Height += 380.f * FMath::Exp(-RimOffset * RimOffset);

	return Height;
}

FVector NATerrain::NormalAt(float X, float Y)
{
	constexpr float Step = 100.f;
	const float DX = HeightAt(X + Step, Y) - HeightAt(X - Step, Y);
	const float DY = HeightAt(X, Y + Step) - HeightAt(X, Y - Step);
	return FVector(-DX, -DY, 2.f * Step).GetSafeNormal();
}

float NATerrain::ForestDensityAt(float X, float Y)
{
	using namespace NATerrainDetail;
	float Density = Noise(X, Y, 9000.f, FVector2D(51.1f, -7.7f)) * 0.6f + 0.45f;
	const FBiomeWeights Biome = BiomeWeightsAt(X, Y);
	// Thick forest in the Whispering Pines, scattered trees on the grassland, sparse firs in the peaks,
	// none in the desert (it has its own quiver trees).
	Density = Density * (Biome.Grassland * 0.45f + Biome.Forest + Biome.Mountains * 0.6f) + Biome.Forest * 0.35f;
	const float ArenaDistance = FMath::Max(FMath::Abs(X), FMath::Abs(Y));
	Density *= SmoothStep(5000.f, 7000.f, ArenaDistance);
	Density *= SmoothStep(1800.f, 2600.f, FVector2D::Distance(FVector2D(X, Y), CabinCenter()));
	Density *= SmoothStep(3600.f, 4400.f, FVector2D::Distance(FVector2D(X, Y), CraterCenter())); // Nothing grows in the crater.
	return FMath::Clamp(Density, 0.f, 1.f);
}

FString NATerrain::RegionAt(const FVector& Location)
{
	const float X = Location.X;
	const float Y = Location.Y;
	if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) < 4100.f)                       { return TEXT("Test Arena"); }
	if (FVector2D::Distance(FVector2D(X, Y), CabinCenter()) < 1800.f)            { return TEXT("Old Cabin"); }
	if (FVector2D::Distance(FVector2D(X, Y), CraterCenter()) < 3600.f)           { return TEXT("Ash Crater"); }
	if (FVector2D::Distance(FVector2D(X, Y), LakeCenter()) < 9500.f)             { return TEXT("Mirror Lake"); }
	if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) > MapHalfSize() - 25000.f)     { return TEXT("World's Edge"); }
	return BiomeName(BiomeAt(X, Y));
}

// ----- Streaming ----------------------------------------------------------------------------------

ANATerrainManager::ANATerrainManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	bReplicates = true;   // Exists on every machine; each builds its own chunks locally.
	bAlwaysRelevant = true;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	SphereShape = Sphere.Object;
	BaseMaterial = ShapeMaterial.Object;
	CylinderShape = Cylinder.Object;
	ConeShape = Cone.Object;
	CubeShape = Cube.Object;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ANATerrainManager::BeginPlay()
{
	Super::BeginPlay();

	auto MakeMaterial = [this](const FLinearColor& Color)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
		}
		return MID;
	};
	for (int32 Index = 0; Index < NATerrainDetail::SurfaceCount; ++Index)
	{
		SurfaceMaterials.Add(MakeMaterial(NATerrainDetail::SurfaceColors[Index]));
	}
	BarkMaterial = MakeMaterial(FLinearColor(0.12f, 0.07f, 0.04f));
	NeedleMaterial = MakeMaterial(FLinearColor(0.03f, 0.10f, 0.04f));
	StoneMaterial = MakeMaterial(FLinearColor(0.25f, 0.24f, 0.23f));
	GrassMaterial = MakeMaterial(FLinearColor(0.09f, 0.16f, 0.05f));
	BushMaterial = MakeMaterial(FLinearColor(0.05f, 0.11f, 0.04f));
}

void ANATerrainManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (TPair<FIntPoint, FNATerrainChunk>& Pair : Chunks)
	{
		DestroyChunk(Pair.Value);
	}
	Chunks.Empty();
	for (TPair<FIntPoint, TObjectPtr<UProceduralMeshComponent>>& Pair : FarTiles)
	{
		if (Pair.Value) { Pair.Value->DestroyComponent(); }
	}
	FarTiles.Empty();
	Super::EndPlay(EndPlayReason);
}

void ANATerrainManager::GatherViewpoints(TArray<TPair<FVector, int32>>& OutViewpoints) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Server: every pawn (players and AI) needs ground and tree collision under it.
	if (HasAuthority())
	{
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			OutViewpoints.Add(TPair<FVector, int32>(It->GetActorLocation(), ServerRadiusChunks));
		}
	}

	// Anyone with a screen: the full view distance around the local camera.
	if (GetNetMode() != NM_DedicatedServer)
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		if (PC && PC->PlayerCameraManager)
		{
			// Low / Medium / High / Ultra view distance: about 250 / 320 / 380 / 450 m of terrain.
			const int32 Radius = FMath::Clamp(ViewRadiusChunks - 2 + NATerrainDetail::QualityLevel(false), 3, ViewRadiusChunks + 1);
			OutViewpoints.Add(TPair<FVector, int32>(PC->PlayerCameraManager->GetCameraLocation(), Radius));
		}
	}
}

void ANATerrainManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	TArray<TPair<FVector, int32>> Viewpoints;
	GatherViewpoints(Viewpoints);
	if (Viewpoints.Num() == 0)
	{
		return;
	}

	// Which chunks should exist, and how close is each to its nearest viewer?
	TMap<FIntPoint, float> Wanted;
	for (const TPair<FVector, int32>& View : Viewpoints)
	{
		const FIntPoint Center(FMath::FloorToInt(View.Key.X / ChunkSize), FMath::FloorToInt(View.Key.Y / ChunkSize));
		const int32 Radius = View.Value;
		for (int32 DX = -Radius; DX <= Radius; ++DX)
		{
			for (int32 DY = -Radius; DY <= Radius; ++DY)
			{
				if (DX * DX + DY * DY > Radius * Radius + 1)
				{
					continue;
				}
				const FIntPoint Key(Center.X + DX, Center.Y + DY);
				const float Distance = FMath::Sqrt(static_cast<float>(DX * DX + DY * DY));
				float& Best = Wanted.FindOrAdd(Key, TNumericLimits<float>::Max());
				Best = FMath::Min(Best, Distance);
			}
		}
	}

	// Build the closest missing chunks first, a few per frame to avoid hitches.
	TArray<TPair<float, FIntPoint>> Missing;
	for (const TPair<FIntPoint, float>& Pair : Wanted)
	{
		if (!Chunks.Contains(Pair.Key))
		{
			Missing.Add(TPair<float, FIntPoint>(Pair.Value, Pair.Key));
		}
	}
	Missing.Sort([](const TPair<float, FIntPoint>& A, const TPair<float, FIntPoint>& B) { return A.Key < B.Key; });
	for (int32 Index = 0; Index < Missing.Num() && Index < MaxChunkBuildsPerFrame; ++Index)
	{
		BuildChunk(Missing[Index].Value);
	}

	if (GetNetMode() != NM_DedicatedServer && GetWorld()->GetTimeSeconds() >= NextClimateUpdate)
	{
		NextClimateUpdate = GetWorld()->GetTimeSeconds() + 1.f;
		UpdateGroundClimate();
	}

	// The far horizon is built only in frames with no nearby chunk to build, so it never causes a hitch.
	if (Missing.Num() == 0 && GetNetMode() != NM_DedicatedServer)
	{
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				UpdateFarTiles(PC->PlayerCameraManager->GetCameraLocation());
			}
		}
	}

	// Drop chunks nobody needs any more (with a margin, so walking back and forth doesn't thrash).
	TArray<FIntPoint> ToRemove;
	for (const TPair<FIntPoint, FNATerrainChunk>& Pair : Chunks)
	{
		if (Wanted.Contains(Pair.Key))
		{
			continue;
		}
		bool bNearAnyone = false;
		for (const TPair<FVector, int32>& View : Viewpoints)
		{
			const FIntPoint Center(FMath::FloorToInt(View.Key.X / ChunkSize), FMath::FloorToInt(View.Key.Y / ChunkSize));
			if (FMath::Abs(Pair.Key.X - Center.X) <= View.Value + 2 && FMath::Abs(Pair.Key.Y - Center.Y) <= View.Value + 2)
			{
				bNearAnyone = true;
				break;
			}
		}
		if (!bNearAnyone)
		{
			ToRemove.Add(Pair.Key);
		}
	}
	for (const FIntPoint& Key : ToRemove)
	{
		DestroyChunk(Chunks[Key]);
		Chunks.Remove(Key);
	}
}

void ANATerrainManager::UpdateFarTiles(const FVector& ViewLocation)
{
	const FIntPoint Center(FMath::FloorToInt(ViewLocation.X / FarTileSize), FMath::FloorToInt(ViewLocation.Y / FarTileSize));
	const float Edge = NATerrain::MapHalfSize() + FarTileSize;

	// Build the nearest missing tile (one per frame).
	FIntPoint Best(0, 0);
	int32 BestDistance = MAX_int32;
	for (int32 DY = -FarRadiusTiles; DY <= FarRadiusTiles; ++DY)
	{
		for (int32 DX = -FarRadiusTiles; DX <= FarRadiusTiles; ++DX)
		{
			const int32 Distance = DX * DX + DY * DY;
			const FIntPoint Key(Center.X + DX, Center.Y + DY);
			if (Distance > FarRadiusTiles * FarRadiusTiles + 1 || Distance >= BestDistance || FarTiles.Contains(Key) ||
				FMath::Abs(Key.X * FarTileSize) > Edge || FMath::Abs(Key.Y * FarTileSize) > Edge)
			{
				continue;
			}
			Best = Key;
			BestDistance = Distance;
		}
	}
	if (BestDistance != MAX_int32)
	{
		UProceduralMeshComponent* Tile = NewObject<UProceduralMeshComponent>(this);
		Tile->SetupAttachment(RootComponent);
		Tile->SetCastShadow(false); // Too far for shadows to matter; keeps the GPU cost low.
		Tile->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Tile->RegisterComponent();
		Tile->SetWorldLocation(FVector(Best.X * FarTileSize, Best.Y * FarTileSize, 0.f));
		FillGroundMesh(Tile, Best.X * FarTileSize, Best.Y * FarTileSize, FarTileSize, FarTileSegments, /*bCollision*/ false, /*bLowerEnvelope*/ true);
		FarTiles.Add(Best, Tile);
	}

	// Drop tiles well behind the player.
	TArray<FIntPoint> Remove;
	for (const TPair<FIntPoint, TObjectPtr<UProceduralMeshComponent>>& Pair : FarTiles)
	{
		const FIntPoint Delta = Pair.Key - Center;
		if (Delta.X * Delta.X + Delta.Y * Delta.Y > (FarRadiusTiles + 2) * (FarRadiusTiles + 2))
		{
			Remove.Add(Pair.Key);
		}
	}
	for (const FIntPoint& Key : Remove)
	{
		if (UProceduralMeshComponent* Tile = FarTiles[Key]) { Tile->DestroyComponent(); }
		FarTiles.Remove(Key);
	}
}

void ANATerrainManager::UpdateGroundClimate()
{
	const ANAWorldEnvironment* Environment = ANAWorldEnvironment::Get(this);
	if (!Environment || RealGroundMaterials.Num() != BaseSnowAmount.Num())
	{
		return;
	}
	const float Wet = Environment->GetGroundWetness();
	const float Snow = Environment->GetSnowCover();
	// Sand and red rock take less snow (it blows off / melts on warm stone); everything else whitens fully.
	static const float SnowTakes[NATerrainDetail::SurfaceCount] = { 1.f, 0.85f, 0.7f, 1.f, 0.35f, 0.3f };
	for (int32 Surface = 0; Surface < RealGroundMaterials.Num(); ++Surface)
	{
		if (UMaterialInstanceDynamic* Look = RealGroundMaterials[Surface])
		{
			Look->SetScalarParameterValue(TEXT("Wetness"), Wet * (1.f - Snow));
			Look->SetScalarParameterValue(TEXT("SnowAmount"), FMath::Max(BaseSnowAmount[Surface], Snow * SnowTakes[FMath::Min(Surface, NATerrainDetail::SurfaceCount - 1)]));
		}
	}
}

void ANATerrainManager::BuildChunk(const FIntPoint& Key)
{
	FNATerrainChunk& Chunk = Chunks.Add(Key);
	BuildGround(Chunk, Key);
	BuildScatter(Chunk, Key);
	BuildGroundCover(Chunk, Key);
}

void ANATerrainManager::BuildGround(FNATerrainChunk& Chunk, const FIntPoint& Key)
{
	UProceduralMeshComponent* Ground = NewObject<UProceduralMeshComponent>(this);
	Ground->SetupAttachment(RootComponent);
	Ground->bUseAsyncCooking = true; // Cook collision off the game thread.
	Ground->SetCastShadow(true);
	Ground->RegisterComponent();
	Ground->SetWorldLocation(FVector(Key.X * ChunkSize, Key.Y * ChunkSize, 0.f));
	FillGroundMesh(Ground, Key.X * ChunkSize, Key.Y * ChunkSize, ChunkSize, Resolution, /*bCollision*/ true, /*bLowerEnvelope*/ false);
	Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Chunk.Ground = Ground;
}

void ANATerrainManager::EnsureGroundMaterials()
{
	using namespace NATerrainDetail;
	if (RealGroundMaterials.Num() == 0)
	{
		const TSoftObjectPtr<UMaterialInterface>& Configured = UNAAssetSettings::Get()->TerrainMaterial;
		if (!Configured.IsNull() && FPackageName::DoesPackageExist(Configured.ToSoftObjectPath().GetLongPackageName()))
		{
			if (UMaterialInterface* RealGround = Configured.LoadSynchronous())
			{
				struct FSurfaceLook { float RockMix; float SnowMix; float SandMix; float ForestMix; FLinearColor Tint; };
				const FSurfaceLook Looks[SurfaceCount] =
				{
					{ 0.00f, 0.f, 0.f, 0.f, FLinearColor(1.00f, 1.00f, 1.00f) }, // Grass
					{ 0.00f, 0.f, 0.f, 1.f, FLinearColor(1.00f, 1.00f, 1.00f) }, // Forest floor: needles and moss
					{ 1.00f, 0.f, 0.f, 0.f, FLinearColor(1.00f, 1.00f, 1.00f) }, // Rock
					{ 0.20f, 1.f, 0.f, 0.f, FLinearColor(1.00f, 1.00f, 1.00f) }, // Snow
					{ 0.00f, 0.f, 1.f, 0.f, FLinearColor(1.00f, 1.00f, 1.00f) }, // Sand: desert dunes, lake shore
					{ 1.00f, 0.f, 0.f, 0.f, FLinearColor(1.30f, 0.72f, 0.50f) }, // Red mesa rock
				};
				for (int32 Surface = 0; Surface < SurfaceCount; ++Surface)
				{
					UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(RealGround, this);
					Look->SetScalarParameterValue(TEXT("RockAmount"), Looks[Surface].RockMix);
					Look->SetScalarParameterValue(TEXT("SnowAmount"), Looks[Surface].SnowMix);
					BaseSnowAmount.Add(Looks[Surface].SnowMix);
					Look->SetScalarParameterValue(TEXT("SandAmount"), Looks[Surface].SandMix);
					Look->SetScalarParameterValue(TEXT("ForestAmount"), Looks[Surface].ForestMix);
					Look->SetVectorParameterValue(TEXT("Tint"), Looks[Surface].Tint);
					RealGroundMaterials.Add(Look);
				}
			}
		}
	}
}

void ANATerrainManager::FillGroundMesh(UProceduralMeshComponent* Ground, float OriginX, float OriginY, float Size, int32 Segments,
	bool bCollision, bool bLowerEnvelope)
{
	using namespace NATerrainDetail;

	const int32 N = Segments + 1;
	const float Step = Size / Segments;

	// Sample the grid once. Far horizon tiles use the lowest height around each vertex, so their coarse
	// surface always stays under the detailed near ground and never pokes through it.
	TArray<FVector> GridPositions;
	TArray<FVector> GridNormals;
	GridPositions.SetNum(N * N);
	GridNormals.SetNum(N * N);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const float WorldX = OriginX + X * Step;
			const float WorldY = OriginY + Y * Step;
			float Height = NATerrain::HeightAt(WorldX, WorldY);
			if (bLowerEnvelope)
			{
				const float Half = Step * 0.5f;
				Height = FMath::Min(Height, FMath::Min(
					FMath::Min(NATerrain::HeightAt(WorldX - Half, WorldY), NATerrain::HeightAt(WorldX + Half, WorldY)),
					FMath::Min(NATerrain::HeightAt(WorldX, WorldY - Half), NATerrain::HeightAt(WorldX, WorldY + Half)))) - 150.f;
			}
			GridPositions[Y * N + X] = FVector(X * Step, Y * Step, Height);
			GridNormals[Y * N + X] = NATerrain::NormalAt(WorldX, WorldY);
		}
	}

	// One mesh section per surface type, so each gets its own (lit) material.
	struct FSection
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		TMap<int32, int32> Remap;
	};
	FSection Sections[SurfaceCount];

	auto AddVertex = [&](FSection& Section, int32 GridIndex, int32 SurfaceIndex)
	{
		if (const int32* Existing = Section.Remap.Find(GridIndex))
		{
			return *Existing;
		}
		const int32 NewIndex = Section.Vertices.Add(GridPositions[GridIndex]);
		Section.Normals.Add(GridNormals[GridIndex]);
		// UVs in world space (4 m per tile), so textures line up across chunks and far tiles.
		Section.UVs.Add(FVector2D(OriginX + GridPositions[GridIndex].X, OriginY + GridPositions[GridIndex].Y) / 400.f);
		Section.Colors.Add(SurfaceColors[SurfaceIndex]); // Lets a real terrain material tint by surface type.
		Section.Remap.Add(GridIndex, NewIndex);
		return NewIndex;
	};

	for (int32 Y = 0; Y < Segments; ++Y)
	{
		for (int32 X = 0; X < Segments; ++X)
		{
			const int32 I00 = Y * N + X;
			const int32 I10 = I00 + 1;
			const int32 I01 = I00 + N;
			const int32 I11 = I01 + 1;
			const FVector Middle = (GridPositions[I00] + GridPositions[I11]) * 0.5f;
			const FVector MiddleNormal = (GridNormals[I00] + GridNormals[I11]).GetSafeNormal();
			const int32 SurfaceIndex = static_cast<int32>(SurfaceAt(OriginX + Middle.X, OriginY + Middle.Y, Middle.Z, MiddleNormal));
			FSection& Section = Sections[SurfaceIndex];

			const int32 A = AddVertex(Section, I00, SurfaceIndex);
			const int32 B = AddVertex(Section, I10, SurfaceIndex);
			const int32 C = AddVertex(Section, I01, SurfaceIndex);
			const int32 D = AddVertex(Section, I11, SurfaceIndex);
			Section.Triangles.Append({ A, C, B, B, C, D });
		}
	}

	const TArray<FProcMeshTangent> NoTangents;
	EnsureGroundMaterials();
	for (int32 Surface = 0; Surface < SurfaceCount; ++Surface)
	{
		FSection& Section = Sections[Surface];
		if (Section.Triangles.Num() == 0)
		{
			continue;
		}
		Ground->CreateMeshSection_LinearColor(Surface, Section.Vertices, Section.Triangles, Section.Normals, Section.UVs, Section.Colors, NoTangents, bCollision);
		if (RealGroundMaterials.IsValidIndex(Surface))
		{
			Ground->SetMaterial(Surface, RealGroundMaterials[Surface]);
		}
		else if (SurfaceMaterials.IsValidIndex(Surface))
		{
			Ground->SetMaterial(Surface, SurfaceMaterials[Surface]);
		}
	}
}

UInstancedStaticMeshComponent* ANATerrainManager::MakeInstances(UStaticMesh* Shape, UMaterialInterface* Material, bool bCollision)
{
	UInstancedStaticMeshComponent* Instances = NewObject<UInstancedStaticMeshComponent>(this);
	Instances->SetupAttachment(RootComponent);
	Instances->SetStaticMesh(Shape);
	Instances->SetMaterial(0, Material);
	Instances->SetMobility(EComponentMobility::Movable);
	if (bCollision)
	{
		Instances->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	}
	else
	{
		Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Instances->RegisterComponent();
	return Instances;
}

// ----- Real biome meshes ----------------------------------------------------------------------------

namespace NATerrainKinds
{
	enum EKind : uint8 { Tree, Rock, Detail, Plant, Bush, KindCount };
}

void ANATerrainManager::LoadBiomeAssets()
{
	if (bBiomesLoaded)
	{
		return;
	}
	bBiomesLoaded = true;
	const UNAAssetSettings* Assets = UNAAssetSettings::Get();
	// Same order as NATerrain::EBiome: grassland, forest, mountains, desert.
	const FNABiomeAssets* Sets[4] = { &Assets->Grassland, &Assets->Forest, &Assets->Mountains, &Assets->Desert };
	for (int32 Biome = 0; Biome < 4; ++Biome)
	{
		const FNABiomeAssets& Set = *Sets[Biome];
		FNALoadedBiome& Loaded = LoadedBiomes[Biome];
		const TArray<TSoftObjectPtr<UStaticMesh>>* Lists[NATerrainKinds::KindCount] = { &Set.Trees, &Set.Rocks, &Set.Details, &Set.Plants, &Set.Bushes };
		for (int32 Kind = 0; Kind < NATerrainKinds::KindCount; ++Kind)
		{
			for (const TSoftObjectPtr<UStaticMesh>& Path : *Lists[Kind])
			{
				if (UStaticMesh* Model = NAAssets::LoadStatic(Path))
				{
					Loaded.Meshes[Kind].Add(Model);
					LoadedBiomeMeshes.AddUnique(Model);
					bAnyRealBiomeMesh = true;
				}
			}
		}
		Loaded.TreeScale = FMath::Max(0.05f, Set.TreeScale);
		Loaded.RockScale = FMath::Max(0.05f, Set.RockScale);
		Loaded.PlantScale = FMath::Max(0.05f, Set.PlantScale);
		Loaded.PlantDensity = FMath::Clamp(Set.PlantDensity, 0.f, 3.f);
	}
}

UInstancedStaticMeshComponent* ANATerrainManager::RealComponent(FNATerrainChunk& Chunk, UStaticMesh* Mesh, uint8 Kind)
{
	using namespace NATerrainKinds;
	for (int32 Index = 0; Index < Chunk.RealMeshes.Num(); ++Index)
	{
		if (Chunk.RealKinds[Index] == Kind && Chunk.RealMeshes[Index] && Chunk.RealMeshes[Index]->GetStaticMesh() == Mesh)
		{
			return Chunk.RealMeshes[Index];
		}
	}
	const bool bSolid = Kind == Rock || Kind == Detail;
	UInstancedStaticMeshComponent* Instances = MakeInstances(Mesh, nullptr, bSolid);
	Instances->SetMaterial(0, nullptr); // The mesh's own materials.
	Instances->ComponentTags.Add(Kind == Rock ? TEXT("NA.Rock") : TEXT("NA.Tree"));
	if (Kind == Plant)
	{
		static const int32 PlantCull[4] = { 3500, 5000, 6500, 8500 };
		Instances->SetCullDistances(0, PlantCull[NATerrainDetail::QualityLevel(true)]);
		Instances->SetCastShadow(false);
	}
	else if (Kind == Bush)
	{
		Instances->SetCullDistances(0, 14000);
	}
	else if (Kind == Detail)
	{
		Instances->SetCullDistances(0, 20000);
	}
	Chunk.RealMeshes.Add(Instances);
	Chunk.RealKinds.Add(Kind);
	return Instances;
}

namespace NATerrainDetail
{
	/** Picks a biome for one spot, weighted by how much of each biome it is, so borders mix naturally. */
	int32 PickBiome(const NATerrain::FBiomeWeights& Weights, float Roll)
	{
		const float Shares[4] = { Weights.Grassland, Weights.Forest, Weights.Mountains, Weights.Desert };
		float Sum = 0.f;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Sum += Shares[Index];
			if (Roll * 0.9999f < Sum)
			{
				return Index;
			}
		}
		return 0;
	}

	UStaticMesh* PickMesh(const TArray<UStaticMesh*>& Meshes, FRandomStream& Random)
	{
		return Meshes.Num() > 0 ? Meshes[Random.RandRange(0, Meshes.Num() - 1)] : nullptr;
	}
}

void ANATerrainManager::BuildScatter(FNATerrainChunk& Chunk, const FIntPoint& Key)
{
	using namespace NATerrainKinds;
	const bool bVisuals = GetNetMode() != NM_DedicatedServer;
	Chunk.Trunks = MakeInstances(CylinderShape, BarkMaterial, true);
	Chunk.Rocks = MakeInstances(CubeShape, StoneMaterial, true);
	Chunk.Trunks->ComponentTags.Add(TEXT("NA.Tree"));  // Gatherable: wood.
	Chunk.Rocks->ComponentTags.Add(TEXT("NA.Rock"));   // Gatherable: stone.
	if (bVisuals)
	{
		Chunk.Foliage = MakeInstances(ConeShape, NeedleMaterial, false);
	}

	// Real meshes from Project Settings -> NULL-ACTION Assets -> Biomes replace the shape trees/rocks.
	LoadBiomeAssets();
	if (bAnyRealBiomeMesh)
	{
		// Real trees are visual only; the (hidden) trunk cylinders keep collision and wood gathering,
		// so you bump into the trunk and not into a box around the whole crown.
		Chunk.Trunks->SetHiddenInGame(true);
	}

	// 10 x 10 cells per chunk (6.4 m); each cell may hold one tree, rock or log, from a hash of its world cell.
	constexpr int32 Cells = 10;
	const float CellSize = ChunkSize / Cells;
	for (int32 CY = 0; CY < Cells; ++CY)
	{
		for (int32 CX = 0; CX < Cells; ++CX)
		{
			const int32 WorldCellX = Key.X * Cells + CX;
			const int32 WorldCellY = Key.Y * Cells + CY;
			FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(WorldCellX), GetTypeHash(WorldCellY * 7919 + 13))));

			const float X = (WorldCellX + Random.FRandRange(0.15f, 0.85f)) * CellSize;
			const float Y = (WorldCellY + Random.FRandRange(0.15f, 0.85f)) * CellSize;
			const float Z = NATerrain::HeightAt(X, Y);
			const FVector Normal = NATerrain::NormalAt(X, Y);
			if (Z < NATerrain::WaterLevel() + 80.f || Normal.Z < 0.8f)
			{
				continue; // Nothing in the lake or on cliffs.
			}

			const NATerrain::FBiomeWeights Weights = NATerrain::BiomeWeightsAt(X, Y);
			const int32 BiomeIndex = NATerrainDetail::PickBiome(Weights, Random.FRand());
			const FNALoadedBiome& Biome = LoadedBiomes[BiomeIndex];
			const bool bDesert = BiomeIndex == static_cast<int32>(NATerrain::EBiome::Desert);
			const bool bMountains = BiomeIndex == static_cast<int32>(NATerrain::EBiome::Mountains);
			const float Density = NATerrain::ForestDensityAt(X, Y);
			const float Roll = Random.FRand();
			const float TreeChance = bDesert ? 0.08f : Density * 0.9f;
			const float RockChance = bDesert || bMountains ? 0.16f : 0.07f;
			const float DetailChance = bDesert || bMountains ? 0.08f : (Density > 0.35f ? 0.12f : 0.03f);
			const FRotator Facing(0.f, Random.FRandRange(0.f, 360.f), 0.f);

			if (Z < NATerrain::TreeLine() && Roll < TreeChance)
			{
				if (bAnyRealBiomeMesh)
				{
					UStaticMesh* Model = NATerrainDetail::PickMesh(Biome.Meshes[Tree], Random);
					if (!Model)
					{
						continue;
					}
					const float Size = Random.FRandRange(0.8f, 1.25f) * Biome.TreeScale;
					if (bVisuals)
					{
						RealComponent(Chunk, Model, Tree)->AddInstance(FTransform(
							FRotator(Random.FRandRange(-2.f, 2.f), Facing.Yaw, Random.FRandRange(-2.f, 2.f)), FVector(X, Y, Z - 10.f), FVector(Size)), true);
					}
					// Hidden trunk collider sized to the tree: thicker and taller for big trees.
					const float Height = FMath::Min(static_cast<float>(Model->GetBoundingBox().GetSize().Z) * Size, 900.f);
					const float Thickness = Height > 600.f ? 0.45f : 0.3f;
					Chunk.Trunks->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + Height * 0.5f - 20.f),
						FVector(Thickness * Size, Thickness * Size, Height / 100.f)), true);
					continue;
				}
				// Pine: trunk plus two stacked cones.
				const float TreeHeight = Random.FRandRange(900.f, 1700.f);
				const float Width = TreeHeight * Random.FRandRange(0.22f, 0.3f);
				Chunk.Trunks->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + TreeHeight * 0.5f - 30.f),
					FVector(0.35f, 0.35f, TreeHeight / 100.f)), true);
				if (Chunk.Foliage)
				{
					Chunk.Foliage->AddInstance(FTransform(Facing, FVector(X, Y, Z + TreeHeight * 0.55f),
						FVector(Width / 100.f, Width / 100.f, TreeHeight * 0.55f / 100.f)), true);
					Chunk.Foliage->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + TreeHeight * 0.85f),
						FVector(Width * 0.7f / 100.f, Width * 0.7f / 100.f, TreeHeight * 0.4f / 100.f)), true);
				}
			}
			else if (Roll > 1.f - RockChance)
			{
				if (UStaticMesh* Model = NATerrainDetail::PickMesh(Biome.Meshes[Rock], Random))
				{
					const float RockSize = Random.FRandRange(0.7f, 1.5f) * Biome.RockScale;
					RealComponent(Chunk, Model, Rock)->AddInstance(FTransform(FRotator(Random.FRandRange(-10.f, 10.f), Facing.Yaw, 0.f),
						FVector(X, Y, Z - 20.f), FVector(RockSize)), true);
					continue;
				}
				if (bAnyRealBiomeMesh)
				{
					continue;
				}
				// Boulder, half buried.
				const FVector Size(Random.FRandRange(80.f, 320.f), Random.FRandRange(80.f, 320.f), Random.FRandRange(60.f, 220.f));
				Chunk.Rocks->AddInstance(FTransform(FRotator(Random.FRandRange(-15.f, 15.f), Facing.Yaw, Random.FRandRange(-15.f, 15.f)),
					FVector(X, Y, Z + Size.Z * 0.25f), Size / 100.f), true);
			}
			else if (Roll > 1.f - RockChance - DetailChance)
			{
				// Stumps, fallen logs, roots, dead quiver trunks, stone piles.
				if (UStaticMesh* Model = NATerrainDetail::PickMesh(Biome.Meshes[Detail], Random))
				{
					RealComponent(Chunk, Model, Detail)->AddInstance(FTransform(Facing, FVector(X, Y, Z - 8.f), FVector(Random.FRandRange(0.85f, 1.15f))), true);
				}
			}
		}
	}
}

void ANATerrainManager::BuildGroundCover(FNATerrainChunk& Chunk, const FIntPoint& Key)
{
	using namespace NATerrainKinds;
	if (GetNetMode() == NM_DedicatedServer || !ConeShape || !SphereShape)
	{
		return; // Purely visual.
	}
	LoadBiomeAssets();

	// Lower foliage quality plants fewer clumps (they also fade out sooner, see RealComponent).
	static const float FoliageDensity[4] = { 0.35f, 0.6f, 0.85f, 1.f };
	const float QualityDensity = FoliageDensity[NATerrainDetail::QualityLevel(true)];
	if (!bAnyRealBiomeMesh)
	{
		Chunk.Grass = MakeInstances(ConeShape.Get(), GrassMaterial.Get(), false);
		Chunk.Bushes = MakeInstances(SphereShape.Get(), BushMaterial.Get(), false);
		Chunk.Grass->SetCullDistances(0, 6500);
		Chunk.Grass->SetCastShadow(false);
		Chunk.Bushes->SetCullDistances(0, 12000);
	}

	// 40 x 40 cells (1.6 m). Plants grow in patches (noise): lush meadows, darker forest floor,
	// sparse alpine tufts, and bare sand with the odd succulent in the desert.
	constexpr int32 Cells = 40;
	const float CellSize = ChunkSize / Cells;
	static const float BiomePlantChance[4] = { 0.8f, 0.6f, 0.4f, 0.14f };
	static const float BiomeBushChance[4] = { 0.025f, 0.05f, 0.03f, 0.05f };
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Key.X * 31 + 7), GetTypeHash(Key.Y * 977 + 3))));
	for (int32 CY = 0; CY < Cells; ++CY)
	{
		for (int32 CX = 0; CX < Cells; ++CX)
		{
			const float X = Key.X * ChunkSize + (CX + Random.FRandRange(0.f, 1.f)) * CellSize;
			const float Y = Key.Y * ChunkSize + (CY + Random.FRandRange(0.f, 1.f)) * CellSize;
			const float Roll = Random.FRand();
			const float BushRoll = Random.FRand();
			const float BiomeRoll = Random.FRand();
			const float Z = NATerrain::HeightAt(X, Y);
			const FVector Normal = NATerrain::NormalAt(X, Y);
			// Keep clear of the arena floor, the cabin pad, the crater ash, water, cliffs and snow.
			if (FMath::Max(FMath::Abs(X), FMath::Abs(Y)) < 4300.f ||
				FVector2D::Distance(FVector2D(X, Y), NATerrain::CabinCenter()) < 1000.f ||
				FVector2D::Distance(FVector2D(X, Y), NATerrain::CraterCenter()) < 3100.f ||
				Z < NATerrain::WaterLevel() + 70.f || Z > NATerrain::SnowLine() - 1500.f || Normal.Z < 0.85f)
			{
				continue;
			}
			const int32 BiomeIndex = NATerrainDetail::PickBiome(NATerrain::BiomeWeightsAt(X, Y), BiomeRoll);
			const FNALoadedBiome& Biome = LoadedBiomes[BiomeIndex];
			const float Patch = NATerrainDetail::Noise(X, Y, 2500.f, FVector2D(3.1f, -9.7f)); // -1..1
			const float PlantChance = BiomePlantChance[BiomeIndex] * (0.75f + Patch * 0.35f) * Biome.PlantDensity * QualityDensity;
			const FRotator Facing(0.f, Random.FRandRange(0.f, 360.f), 0.f);

			if (!bAnyRealBiomeMesh)
			{
				// Stand-in: thin cones for grass, squashed spheres for bushes.
				if (Roll < PlantChance)
				{
					const float Height = Random.FRandRange(25.f, 55.f) * (Patch > 0.f ? 1.f : 0.6f);
					const FRotator Tilt(Random.FRandRange(-12.f, 12.f), Facing.Yaw, Random.FRandRange(-12.f, 12.f));
					Chunk.Grass->AddInstance(FTransform(Tilt, FVector(X, Y, Z + Height * 0.45f), FVector(0.07f, 0.07f, Height / 100.f)), true);
				}
				if (BushRoll < BiomeBushChance[BiomeIndex] * 0.6f)
				{
					const float Size = Random.FRandRange(70.f, 160.f);
					Chunk.Bushes->AddInstance(FTransform(Facing, FVector(X, Y, Z + Size * 0.3f),
						FVector(Size, Size * Random.FRandRange(0.8f, 1.2f), Size * 0.7f) / 100.f), true);
				}
				continue;
			}

			if (Roll < PlantChance)
			{
				if (UStaticMesh* Model = NATerrainDetail::PickMesh(Biome.Meshes[Plant], Random))
				{
					const float Size = Random.FRandRange(0.75f, 1.25f) * Biome.PlantScale;
					RealComponent(Chunk, Model, Plant)->AddInstance(FTransform(Facing, FVector(X, Y, Z - 3.f), FVector(Size)), true);
				}
			}
			if (BushRoll < BiomeBushChance[BiomeIndex] * (0.5f + NATerrain::ForestDensityAt(X, Y)) * QualityDensity)
			{
				if (UStaticMesh* Model = NATerrainDetail::PickMesh(Biome.Meshes[Bush], Random))
				{
					const float Size = Random.FRandRange(0.8f, 1.3f) * Biome.PlantScale;
					RealComponent(Chunk, Model, Bush)->AddInstance(FTransform(Facing, FVector(X, Y, Z - 5.f), FVector(Size)), true);
				}
			}
		}
	}
}

void ANATerrainManager::ScorchArea(const FVector& Center, float Radius)
{
	const FIntPoint Key(FMath::FloorToInt(Center.X / ChunkSize), FMath::FloorToInt(Center.Y / ChunkSize));
	for (int32 DY = -1; DY <= 1; ++DY)
	{
		for (int32 DX = -1; DX <= 1; ++DX)
		{
			FNATerrainChunk* Chunk = Chunks.Find(FIntPoint(Key.X + DX, Key.Y + DY));
			if (!Chunk)
			{
				continue;
			}
			auto Burn = [&Center, Radius](UInstancedStaticMeshComponent* Instances)
			{
				if (Instances)
				{
					TArray<int32> Hit = Instances->GetInstancesOverlappingSphere(Center, Radius, true);
					if (Hit.Num() > 0)
					{
						Instances->RemoveInstances(Hit);
					}
				}
			};
			Burn(Chunk->Grass);
			Burn(Chunk->Bushes);
			for (int32 Index = 0; Index < Chunk->RealMeshes.Num(); ++Index)
			{
				// Plants (3) and bushes (4) burn; trees, rocks and logs stay (blackened trunks would need new art).
				if (Chunk->RealKinds.IsValidIndex(Index) && Chunk->RealKinds[Index] >= 3)
				{
					Burn(Chunk->RealMeshes[Index]);
				}
			}
		}
	}
}

bool ANATerrainManager::TryHarvest(const FVector& Location)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const FIntPoint Cell(FMath::RoundToInt(Location.X / 200.f), FMath::RoundToInt(Location.Y / 200.f));
	FHarvestState& State = HarvestStates.FindOrAdd(Cell);
	if (State.HitsLeft <= 0)
	{
		if (Now < State.RegrowTime)
		{
			return false;
		}
		State.HitsLeft = 5;
	}
	if (--State.HitsLeft <= 0)
	{
		State.RegrowTime = Now + 180.f;
	}
	return true;
}

void ANATerrainManager::DestroyChunk(FNATerrainChunk& Chunk)
{
	if (Chunk.Ground)  { Chunk.Ground->DestroyComponent(); }
	if (Chunk.Trunks)  { Chunk.Trunks->DestroyComponent(); }
	if (Chunk.Foliage) { Chunk.Foliage->DestroyComponent(); }
	if (Chunk.Rocks)   { Chunk.Rocks->DestroyComponent(); }
	if (Chunk.Grass)   { Chunk.Grass->DestroyComponent(); }
	if (Chunk.Bushes)  { Chunk.Bushes->DestroyComponent(); }
	for (UInstancedStaticMeshComponent* Instances : Chunk.RealMeshes) { if (Instances) { Instances->DestroyComponent(); } }
	Chunk = FNATerrainChunk();
}
