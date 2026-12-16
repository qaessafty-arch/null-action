#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NATerrainManager.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;

/**
 * Deterministic world shape. Pure functions of position, so the server and every client compute
 * exactly the same ground without sending any terrain over the network.
 */
namespace NATerrain
{
	/** The four lands of the big map. North: Frostfang Peaks, south: Whispering Pines,
	 *  east: Ember Desert, west (and the start area): Ashen Grassland. */
	enum class EBiome : uint8 { Grassland, Forest, Mountains, Desert };

	/** How much of each biome a spot is (sums to 1; borders blend over a few hundred metres). */
	struct FBiomeWeights
	{
		float Grassland = 1.f;
		float Forest = 0.f;
		float Mountains = 0.f;
		float Desert = 0.f;
		EBiome Dominant() const;
	};

	NULLACTION_API FBiomeWeights BiomeWeightsAt(float X, float Y);
	NULLACTION_API EBiome BiomeAt(float X, float Y);
	NULLACTION_API FString BiomeName(EBiome Biome);
	/** Half the map's edge length: the world is 16 x 16 km, ringed by impassable cliffs. */
	inline float MapHalfSize() { return 800000.f; }
	/** Snow starts around 220 m up in the peaks; trees stop a little lower. */
	inline float SnowLine() { return 22000.f; }
	inline float TreeLine() { return 20000.f; }

	NULLACTION_API float HeightAt(float X, float Y);
	NULLACTION_API FVector NormalAt(float X, float Y);
	NULLACTION_API float ForestDensityAt(float X, float Y);
	NULLACTION_API FString RegionAt(const FVector& Location);

	inline float WaterLevel() { return -300.f; }
	inline FVector2D LakeCenter() { return FVector2D(-15000.f, 15000.f); }
	inline FVector2D CabinCenter() { return FVector2D(7000.f, -1500.f); }
	/** Ash Crater: the Ashen Behemoth's lair (flat ash floor with a raised rim). */
	inline FVector2D CraterCenter() { return FVector2D(12500.f, 6500.f); }
}

/** One biome's meshes by kind (0 trees, 1 rocks, 2 details, 3 plants, 4 bushes) and its size/density settings. */
struct FNALoadedBiome
{
	TArray<UStaticMesh*> Meshes[5];
	float TreeScale = 1.f;
	float RockScale = 1.f;
	float PlantScale = 1.f;
	float PlantDensity = 1.f;
};

USTRUCT()
struct FNATerrainChunk
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Ground;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trunks;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Foliage;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rocks;
	/** Cosmetic ground cover (clients only, no collision, culled at a distance). */
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Grass;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Bushes;
	/** Real meshes from Project Settings -> NULL-ACTION Assets: one component per mesh and kind, made when first used. */
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> RealMeshes;
	/** The kind of each entry in RealMeshes (tree, rock, detail, plant, bush). */
	UPROPERTY() TArray<uint8> RealKinds;
};

/**
 * Streams the open world in square chunks around every player (and, on the server, every AI pawn),
 * and removes chunks nobody is near. Each chunk is generated ground (with collision) plus pine
 * trees and rocks placed from a deterministic hash, so everyone sees the same forest.
 *
 * This is the runtime stand-in for an authored World Partition landscape: the same idea
 * (only nearby cells exist in memory), built from code so it works without editor-made assets.
 */
UCLASS(NotPlaceable)
class NULLACTION_API ANATerrainManager : public AActor
{
	GENERATED_BODY()

public:
	ANATerrainManager();

	virtual void Tick(float DeltaSeconds) override;

	int32 GetLoadedChunkCount() const { return Chunks.Num(); }

	/** Any machine: burn away grass and bushes around a spot (wildfire); they grow back when the area reloads. */
	void ScorchArea(const FVector& Center, float Radius);

	/** Server: harvest the tree or boulder at Location. Returns false if it's depleted (regrows later). */
	bool TryHarvest(const FVector& Location);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Chunk edge length in cm (64 m) and vertices per edge minus one (2 m spacing). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") float ChunkSize = 6400.f;
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 Resolution = 32;
	/** Chunks kept around each viewer (radius, in chunks). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 ViewRadiusChunks = 6;
	/** Smaller radius around pawns on the server (collision for players and AI). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 ServerRadiusChunks = 2;
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 MaxChunkBuildsPerFrame = 1;
	/** Far horizon: coarse, collision-free terrain tiles beyond the detailed chunks, so the land never just ends. */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") float FarTileSize = 102400.f;
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 FarTileSegments = 32;
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Terrain") int32 FarRadiusTiles = 5;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> FarTiles;
	void UpdateFarTiles(const FVector& ViewLocation);
	/** Feeds the weather into the ground material: wet after rain, snow settling during snowfall. */
	void UpdateGroundClimate();
	float NextClimateUpdate = 0.f;
	TArray<float> BaseSnowAmount;

	UPROPERTY() TMap<FIntPoint, FNATerrainChunk> Chunks;

	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderShape;
	UPROPERTY() TObjectPtr<UStaticMesh> ConeShape;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereShape;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GrassMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BushMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeShape;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> SurfaceMaterials;
	/** Biome meshes loaded once from the asset settings: [biome][kind] -> meshes. Kept alive here. */
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> LoadedBiomeMeshes;
	FNALoadedBiome LoadedBiomes[4];
	bool bBiomesLoaded = false;
	bool bAnyRealBiomeMesh = false;
	void LoadBiomeAssets();
	/** The component holding instances of Mesh as Kind in Chunk (created on first use). */
	UInstancedStaticMeshComponent* RealComponent(FNATerrainChunk& Chunk, UStaticMesh* Mesh, uint8 Kind);

	/** The real terrain material, one instance per surface type (grass, forest floor, rock, snow, sand). */
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RealGroundMaterials;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BarkMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> NeedleMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> StoneMaterial;

private:
	void BuildChunk(const FIntPoint& Key);
	void BuildGround(FNATerrainChunk& Chunk, const FIntPoint& Key);
	/** Builds terrain triangles for a square of ground (near chunks and far horizon tiles share this). */
	void FillGroundMesh(UProceduralMeshComponent* Ground, float OriginX, float OriginY, float Size, int32 Segments, bool bCollision, bool bLowerEnvelope);
	void EnsureGroundMaterials();
	void BuildScatter(FNATerrainChunk& Chunk, const FIntPoint& Key);
	void BuildGroundCover(FNATerrainChunk& Chunk, const FIntPoint& Key);
	void DestroyChunk(FNATerrainChunk& Chunk);
	UInstancedStaticMeshComponent* MakeInstances(UStaticMesh* Shape, UMaterialInterface* Material, bool bCollision);
	void GatherViewpoints(TArray<TPair<FVector, int32>>& OutViewpoints) const;

	struct FHarvestState
	{
		int32 HitsLeft = 5;
		float RegrowTime = 0.f;
	};
	TMap<FIntPoint, FHarvestState> HarvestStates;
};
