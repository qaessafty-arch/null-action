#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "NAAssetSettings.generated.h"

class USkeletalMesh;
class UStaticMesh;
class UMaterialInterface;
class UAnimInstance;
class USoundBase;
class UNiagaraSystem;
class UNiagaraComponent;
class USceneComponent;

/** A real model for one kind of character/creature: mesh + animation Blueprint + how to fit it. */
USTRUCT(BlueprintType)
struct FNAModelSlot
{
	GENERATED_BODY()

	/** Rigged skeletal mesh (e.g. from Fab / Quixel / Epic samples / your own Blender export). */
	UPROPERTY(EditAnywhere, Config, Category = "Model") TSoftObjectPtr<USkeletalMesh> Mesh;
	/** Animation Blueprint for that skeleton (it should read speed/falling from the pawn, like most packs do). */
	UPROPERTY(EditAnywhere, Config, Category = "Model") TSoftClassPtr<UAnimInstance> AnimClass;
	/** Fit the model to the collision capsule. Most Fab creatures need Z offset = -capsule half height and Yaw -90. */
	UPROPERTY(EditAnywhere, Config, Category = "Model") FVector Offset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Config, Category = "Model") FRotator Rotation = FRotator(0.f, -90.f, 0.f);
	UPROPERTY(EditAnywhere, Config, Category = "Model") float Scale = 1.f;
	/** If > 0: scale the model so it stands this tall (cm), whatever units it was made in (overrides Scale). */
	UPROPERTY(EditAnywhere, Config, Category = "Model") float FitHeight = 0.f;
	/** Turn the model so its head faces forward and centre it on the capsule (models from the asset pack are
	 *  prepared with the tail at the origin and the body pointing along one axis). Overrides Rotation's yaw. */
	UPROPERTY(EditAnywhere, Config, Category = "Model") bool bAutoFace = false;

	bool IsSet() const { return !Mesh.IsNull(); }
};

/** Animation clips found next to an imported model (by name: idle, walk, run, jump, attack, death). */
struct FNALocomotionAnims
{
	TWeakObjectPtr<class UAnimSequence> Idle;
	TWeakObjectPtr<class UAnimSequence> Walk;
	TWeakObjectPtr<class UAnimSequence> Run;
	TWeakObjectPtr<class UAnimSequence> Jump;   // Only used by people (PlayHumanLocomotion).
	TWeakObjectPtr<class UAnimSequence> Attack;
	TWeakObjectPtr<class UAnimSequence> Death;
	/** Hard references so the clips stay loaded while the animal lives. */
	TArray<TStrongObjectPtr<UObject>> Keep;
	/** The clip currently playing (so it's only restarted when the state changes). */
	TWeakObjectPtr<class UAnimSequence> Playing;
	/** False when Idle is only a stand-in because the folder has no real idle clip. */
	bool bRealIdle = false;
	/** What PlayHumanLocomotion is showing now (-1 = nothing yet). */
	int32 HumanState = -1;
	bool IsValid() const { return Idle.IsValid() || Walk.IsValid() || Run.IsValid(); }
};

/** A real static mesh for a prop (weapon, building piece, crate) and how to fit it. */
USTRUCT(BlueprintType)
struct FNAPropSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Prop") TSoftObjectPtr<UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, Config, Category = "Prop") FVector Offset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Config, Category = "Prop") FRotator Rotation = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, Config, Category = "Prop") float Scale = 1.f;

	bool IsSet() const { return !Mesh.IsNull(); }
};

/** One weapon type: model in the hand plus its sounds. */
USTRUCT(BlueprintType)
struct FNAWeaponAssets
{
	GENERATED_BODY()

	/** Static mesh of the gun/bow. Pivot near the grip; the barrel should point along +X (use Rotation if not). */
	UPROPERTY(EditAnywhere, Config, Category = "Weapon") FNAPropSlot Model;
	UPROPERTY(EditAnywhere, Config, Category = "Weapon") TSoftObjectPtr<USoundBase> FireSound;
	UPROPERTY(EditAnywhere, Config, Category = "Weapon") TSoftObjectPtr<USoundBase> ReloadSound;
};

/** What grows and lies around in one land of the map. Meshes are placed at the size they were made. */
USTRUCT(BlueprintType)
struct FNABiomeAssets
{
	GENERATED_BODY()

	/** Trees: visual only; a hidden trunk collider is added (wood gathering works on it). */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") TArray<TSoftObjectPtr<UStaticMesh>> Trees;
	/** Boulders and rock faces: solid, gatherable for stone. */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") TArray<TSoftObjectPtr<UStaticMesh>> Rocks;
	/** Stumps, fallen logs, roots, stone piles: solid. */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") TArray<TSoftObjectPtr<UStaticMesh>> Details;
	/** Ground cover: grass, flowers, ferns, moss, succulents (no collision, fades out at a distance). */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") TArray<TSoftObjectPtr<UStaticMesh>> Plants;
	/** Bushes and shrubs (no collision). */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") TArray<TSoftObjectPtr<UStaticMesh>> Bushes;
	/** Extra size multipliers on top of each mesh's own size. */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") float TreeScale = 1.f;
	UPROPERTY(EditAnywhere, Config, Category = "Biome") float RockScale = 1.f;
	UPROPERTY(EditAnywhere, Config, Category = "Biome") float PlantScale = 1.f;
	/** How thickly plants cover the ground: 1 = normal, 2 = twice as many. */
	UPROPERTY(EditAnywhere, Config, Category = "Biome") float PlantDensity = 1.f;
};

/**
 * Project Settings -> Game -> NULL-ACTION Assets.
 * Plug real 3D assets into the game without changing code. Every slot is optional: an empty slot keeps the
 * built-in stand-in (engine shapes). Saved to Config/DefaultGame.ini so it's shared through the repository.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "NULL-ACTION Assets"))
class NULLACTION_API UNAAssetSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UNAAssetSettings* Get() { return GetDefault<UNAAssetSettings>(); }
	virtual FName GetCategoryName() const override { return FName(TEXT("Game")); }

	// ----- Characters -----
	UPROPERTY(EditAnywhere, Config, Category = "Characters") FNAModelSlot Player;
	UPROPERTY(EditAnywhere, Config, Category = "Characters") FNAModelSlot Soldier;

	// ----- Creatures & animals -----
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot AshStalker;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot Wolf;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot Horse;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot Deer;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot AshGlider;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot Boss;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot FrostBear;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot MountainGoat;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot WildBoar;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot DuneHyena;
	UPROPERTY(EditAnywhere, Config, Category = "Creatures") FNAModelSlot Oryx;

	// ----- Environment (streamed terrain) -----
	/** Ground material for the procedural terrain (e.g. a Quixel/Fab landscape-style material). Vertex colour = surface type. */
	UPROPERTY(EditAnywhere, Config, Category = "Environment") TSoftObjectPtr<UMaterialInterface> TerrainMaterial;
	/** What grows and lies around in each land of the map (Scripts/ImportRealAssets.py fills these). */
	UPROPERTY(EditAnywhere, Config, Category = "Biomes") FNABiomeAssets Grassland;
	UPROPERTY(EditAnywhere, Config, Category = "Biomes") FNABiomeAssets Forest;
	UPROPERTY(EditAnywhere, Config, Category = "Biomes") FNABiomeAssets Mountains;
	UPROPERTY(EditAnywhere, Config, Category = "Biomes") FNABiomeAssets Desert;

	// ----- Weapons -----
	UPROPERTY(EditAnywhere, Config, Category = "Weapons") FNAWeaponAssets Pistol;
	UPROPERTY(EditAnywhere, Config, Category = "Weapons") FNAWeaponAssets AssaultRifle;
	UPROPERTY(EditAnywhere, Config, Category = "Weapons") FNAWeaponAssets Shotgun;
	UPROPERTY(EditAnywhere, Config, Category = "Weapons") FNAWeaponAssets SniperRifle;
	UPROPERTY(EditAnywhere, Config, Category = "Weapons") FNAWeaponAssets HuntingBow;

	// ----- Building and props (fit each mesh to the grid size noted) -----
	/** 3 x 3 m floor, 40 cm thick; pivot at the top centre. */
	UPROPERTY(EditAnywhere, Config, Category = "Building") FNAPropSlot Foundation;
	/** 3 m wide, 2.8 m high, along the Y axis; pivot at the bottom centre. */
	UPROPERTY(EditAnywhere, Config, Category = "Building") FNAPropSlot Wall;
	/** Like the wall with a 1.1 x 2.2 m opening in the middle (a working door is added automatically). */
	UPROPERTY(EditAnywhere, Config, Category = "Building") FNAPropSlot Doorway;
	/** ~1 m campfire; pivot at the bottom centre. */
	UPROPERTY(EditAnywhere, Config, Category = "Building") FNAPropSlot Campfire;
	/** Loot crate (~90 x 60 x 55 cm); pivot at the bottom centre. */
	UPROPERTY(EditAnywhere, Config, Category = "Building") FNAPropSlot LootCrate;

	// ----- Sound -----
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> Footstep;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> BulletImpact;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> CreatureGrowl;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> CreatureBite;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> CreatureDeath;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> BossRoar;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> HorseNeigh;
	/** Looping ambience (birds, wind) by day and (insects, owls) by night; crossfades with the clock. */
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> AmbientDay;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> AmbientNight;
	/** Looping rain/storm bed; volume follows the weather. */
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> RainLoop;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> MenuMusic;
	UPROPERTY(EditAnywhere, Config, Category = "Sound") TSoftObjectPtr<USoundBase> UIClick;

	// ----- Visual effects (Niagara systems) -----
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> MuzzleFlash;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> BulletImpact_FX;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> Blood;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> CampfireFire;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> LightningStrike;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UNiagaraSystem> AshRebirth;
	/** Wildfire flames (glowing, unlit) and smoke (soft, translucent); the import script makes both. */
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UMaterialInterface> FireMaterial;
	UPROPERTY(EditAnywhere, Config, Category = "Effects") TSoftObjectPtr<UMaterialInterface> SmokeMaterial;
};

namespace NAAssets
{
	/**
	 * Any machine: if the slot is set and the asset exists, put the model on Mesh (anim + fit) and return true.
	 * The caller then hides its stand-in shapes.
	 */
	NULLACTION_API bool ApplyModel(const FNAModelSlot& Slot, class USkeletalMeshComponent* MeshComponent, float CapsuleHalfHeight);

	/** Finds idle/walk/run/jump/attack/death clips for the mesh's skeleton in the mesh's folder (works in packaged games). */
	NULLACTION_API void FindLocomotionAnims(const class USkeletalMesh* Mesh, FNALocomotionAnims& Out);

	/**
	 * Plays the clip that fits the animal's state on a mesh with no Animation Blueprint: death (once), attack,
	 * run, walk or idle by ground speed (cm/s), with the play rate matched to the speed.
	 */
	NULLACTION_API void PlayLocomotion(class USkeletalMeshComponent* MeshComponent, FNALocomotionAnims& Anims,
		float Speed, float WalkSpeed, float RunSpeed, bool bAttacking, bool bDead);

	/** Value of FNALocomotionAnims::HumanState while the jump clip is showing. */
	inline constexpr int32 HumanJumpState = 4;

	/** Mixamo clips carry the body forward and would snap back every loop: lock the hips so the game does the moving. */
	NULLACTION_API void LockClipsInPlace(FNALocomotionAnims& Anims);

	/**
	 * Stand, walk, run and jump for a person with no Animation Blueprint. ForwardSpeed is ground speed in cm/s,
	 * negative when stepping backwards. Without an idle clip the body holds the most upright frame of the walk.
	 */
	NULLACTION_API void PlayHumanLocomotion(class USkeletalMeshComponent* MeshComponent, FNALocomotionAnims& Anims,
		float ForwardSpeed, bool bInAir);

	/** Loads a soft static mesh if it exists in the project, else null. */
	NULLACTION_API UStaticMesh* LoadStatic(const TSoftObjectPtr<UStaticMesh>& Path);

	/** Put a prop mesh on a static mesh component (mesh's own materials, fitted). Returns false if the slot is empty/missing. */
	NULLACTION_API bool ApplyProp(const FNAPropSlot& Slot, class UStaticMeshComponent* Component);

	NULLACTION_API USoundBase* LoadSound(const TSoftObjectPtr<USoundBase>& Path);
	/** Plays a configured sound at a location (no-op on a dedicated server or if the slot is empty). */
	NULLACTION_API void PlayAt(const UObject* WorldContext, const TSoftObjectPtr<USoundBase>& Path, const FVector& Location, float Volume = 1.f);
	/** Spawns a configured Niagara effect (no-op on a dedicated server or if the slot is empty). */
	NULLACTION_API UNiagaraComponent* SpawnEffect(const UObject* WorldContext, const TSoftObjectPtr<UNiagaraSystem>& Path, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator);
	NULLACTION_API UNiagaraComponent* SpawnEffectAttached(const TSoftObjectPtr<UNiagaraSystem>& Path, USceneComponent* AttachTo, const FVector& RelativeLocation = FVector::ZeroVector);
}
