#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/NAAssetSettings.h"
#include "NACharacterBase.generated.h"

class UStaticMeshComponent;
class USkeletalMesh;
class UAnimInstance;
class UNAHealthComponent;
class ANAWeapon;

/** Locomotion gait. Crouching is handled separately by ACharacter's built-in, predicted crouch. */
UENUM(BlueprintType)
enum class ENAGait : uint8
{
	Walk,
	Run,
	Sprint
};

/**
 * Shared humanoid base for every NULL-ACTION character: players, enemy bots, NPCs, training dummies.
 * Owns locomotion, health and death, the weapon inventory, aiming and body appearance.
 * Player-only concerns (camera, input, survival needs, interaction) live in ANAPlayerCharacter.
 */
UCLASS(Abstract)
class NULLACTION_API ANACharacterBase : public ACharacter
{
	GENERATED_BODY()

public:
	ANACharacterBase(const FObjectInitializer& ObjectInitializer);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	virtual void Destroyed() override;
	virtual void Landed(const FHitResult& Hit) override;
	virtual void Tick(float DeltaSeconds) override;

	// ----- Movement -----

	/** Request a gait. Applied locally right away and sent to the server, which owns the replicated value. */
	UFUNCTION(BlueprintCallable, Category = "NullAction|Movement")
	void SetDesiredGait(ENAGait NewGait);

	UFUNCTION(BlueprintPure, Category = "NullAction|Movement")
	ENAGait GetGait() const { return Gait; }

	UFUNCTION(BlueprintPure, Category = "NullAction|Movement")
	bool IsSprinting() const { return Gait == ENAGait::Sprint && !bIsCrouched; }

	UFUNCTION(BlueprintCallable, Category = "NullAction|Movement")
	void ToggleCrouch();

	/** Re-applies speed limits (called when weather changes). */
	void RefreshMovementSpeed() { ApplyGait(); }

	/** Players override this with stamina rules. */
	virtual bool CanSprint() const { return true; }

	/** Prone: lying flat. Slowest, quietest, steadiest aim, hardest to spot. Any machine; replicated by the server. */
	void SetProne(bool bNewProne);

	UFUNCTION(BlueprintPure, Category = "NullAction|Movement")
	bool IsProne() const { return bIsProne; }

	/** Overridden by characters that can swim. */
	virtual bool IsInWater() const { return false; }
	virtual bool IsHeadUnderwater() const { return false; }

	/** Server only: ignore all damage for a moment (dodge roll). */
	void GrantInvulnerability(float Seconds);

	/** Any machine: recolour the stand-in body and show/hide helmet and backpack. */
	void ApplyAppearance(const struct FNAAppearance& Look);

	/** Real-model slot from Project Settings -> NULL-ACTION Assets (null = none for this class). */
	virtual const struct FNAModelSlot* GetModelSlot() const { return nullptr; }

	/** Server: re-apply progression skill effects (players override). */
	virtual void ApplyProgression() {}

	/** Every machine: sitting on a mount (cosmetic pose for the stand-in body). */
	void SetMountedPose(bool bMounted) { bMountedPose = bMounted; }
	bool IsMounted() const { return bMountedPose; }

	/** Server only (owner/admin command): permanent invincibility until turned off. */
	void SetGodMode(bool bNewGodMode);
	bool IsGodMode() const { return bGodMode; }

	// ----- Health -----

	UFUNCTION(BlueprintPure, Category = "NullAction|Health")
	UNAHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "NullAction|Health")
	bool IsDead() const;

	/** Players at 0 health are downed (crawling, bleeding out) until revived. */
	UFUNCTION(BlueprintPure, Category = "NullAction|Health")
	bool IsDowned() const;

	/** Server: about to take damage (e.g. breaks a cloak). */
	virtual void OnTookDamageHook() {}

	/** Server: just fired a weapon. */
	virtual void OnFiredWeaponHook() {}

	// ----- Weapons -----

	/** Server only. Gives a weapon (or ammo, if already owned). Returns nullptr if nothing was gained. */
	ANAWeapon* GiveWeapon(TSubclassOf<ANAWeapon> WeaponClass, bool bEquip);

	/** Any machine: the owning client asks the server. */
	void EquipWeapon(ANAWeapon* Weapon);
	void EquipWeaponInSlot(int32 Slot);
	void CycleWeapon(int32 Direction);

	UFUNCTION(BlueprintPure, Category = "NullAction|Weapons")
	ANAWeapon* GetCurrentWeapon() const { return CurrentWeapon; }

	const TArray<TObjectPtr<ANAWeapon>>& GetWeapons() const { return Weapons; }

	void SetAiming(bool bNewAiming);

	UFUNCTION(BlueprintPure, Category = "NullAction|Weapons")
	bool IsAiming() const { return bIsAiming; }

	/** Where shots originate and which way they go: the camera for players, the eyes for AI. */
	virtual void GetAimViewPoint(FVector& OutLocation, FRotator& OutRotation) const;

	/** Shooter's machine only: kick the view after a shot. */
	virtual void ApplyRecoil(float PitchDegrees, float YawDegrees) {}

	/** Shooter's machine only: the server confirmed one of our shots hit. */
	void NotifyHitConfirmed(float Damage, bool bHeadshot, bool bKilled);
	float GetLastHitConfirmTime() const { return LastHitConfirmTime; }
	float GetLastHitDamage() const { return LastHitDamage; }
	bool WasLastHitHeadshot() const { return bLastHitHeadshot; }
	bool WasLastHitKill() const { return bLastHitKill; }

protected:
	virtual void BeginPlay() override;

	/** Server: called when this character dies. Base informs the game mode. */
	virtual void OnKilled(AController* Killer);

	/** Extra speed multiplier for temporary states (carrying, recovering, ash-touched...). */
	virtual float GetExtraSpeedMultiplier() const { return 1.f; }

	/** Every machine: the character went down / got back up. */
	virtual void OnDownedChanged(bool bNowDowned);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NullAction|Health")
	TObjectPtr<UNAHealthComponent> HealthComponent;

	/** Max ground speed per gait, in cm/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float WalkSpeed = 180.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float RunSpeed = 420.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float SprintSpeed = 680.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float CrouchSpeed = 170.f;

	/** Movement speed multiplier while aiming down sights. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float AimSpeedMultiplier = 0.6f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float ProneSpeed = 70.f;

	/** Below this share of health the character limps (slower). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float InjuredHealthFraction = 0.35f;

	/** Falls faster than this (cm/s) on landing hurt. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "NullAction|Movement")
	float SafeLandingSpeed = 1100.f;

	UPROPERTY(ReplicatedUsing = OnRep_Prone, BlueprintReadOnly, Category = "NullAction|Movement")
	bool bIsProne = false;

	UPROPERTY(Replicated)
	bool bGodMode = false;

	UFUNCTION()
	void OnRep_Prone();

	UFUNCTION(Server, Reliable)
	void ServerSetProne(bool bNewProne);

	UPROPERTY(ReplicatedUsing = OnRep_Gait, BlueprintReadOnly, Category = "NullAction|Movement")
	ENAGait Gait = ENAGait::Run;

	UFUNCTION()
	void OnRep_Gait();

	UFUNCTION(Server, Reliable)
	void ServerSetGait(ENAGait NewGait);

	void ApplyGait();

	/** Weapons given to this character when it spawns (server). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Weapons")
	TArray<TSubclassOf<ANAWeapon>> DefaultWeapons;

	UPROPERTY(ReplicatedUsing = OnRep_Weapons)
	TArray<TObjectPtr<ANAWeapon>> Weapons;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentWeapon)
	TObjectPtr<ANAWeapon> CurrentWeapon;

	UPROPERTY(ReplicatedUsing = OnRep_Aiming)
	bool bIsAiming = false;

	UFUNCTION()
	void OnRep_Weapons();

	UFUNCTION()
	void OnRep_CurrentWeapon();

	UFUNCTION()
	void OnRep_Aiming();

	UFUNCTION(Server, Reliable)
	void ServerEquipWeapon(ANAWeapon* Weapon);

	UFUNCTION(Server, Reliable)
	void ServerSetAiming(bool bNewAiming);

	/** Body mesh and animation Blueprint, loaded only if the asset exists (see Docs/ARCHITECTURE.md). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Appearance")
	TSoftObjectPtr<USkeletalMesh> BodyMesh;

	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Appearance")
	TSoftClassPtr<UAnimInstance> BodyAnimClass;

	/** Simple stand-in body, shown only when no skeletal mesh is available, so the game is playable either way. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NullAction|Appearance")
	TObjectPtr<UStaticMeshComponent> FallbackBody;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NullAction|Appearance")
	TObjectPtr<UStaticMeshComponent> FallbackVisor;

	/**
	 * Stand-in humanoid (NACharacterBase_Body.cpp): a jointed figure built from engine shapes with a
	 * procedural walk/run/crouch/aim cycle. FallbackBody is its torso, FallbackVisor the goggles.
	 * Used only while no skeletal mesh is available.
	 */
	UPROPERTY(VisibleAnywhere, Category = "NullAction|Appearance") TObjectPtr<USceneComponent> FallbackRoot;
	UPROPERTY() TObjectPtr<USceneComponent> FallbackPelvis;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> FallbackHelmet;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> FallbackPack;
	UPROPERTY() TObjectPtr<USceneComponent> FallbackSpine;
	UPROPERTY() TObjectPtr<USceneComponent> FallbackNeck;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> FallbackShoulders; // [0] left, [1] right
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> FallbackElbows;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> FallbackHips;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> FallbackKnees;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FallbackSkinParts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FallbackOutfitParts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FallbackPantsParts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FallbackGearParts;

	/** Stand-in colours; subclasses set these in their constructor. */
	FLinearColor FallbackOutfitColor = FLinearColor(0.16f, 0.2f, 0.12f);  // Olive jacket.
	FLinearColor FallbackPantsColor = FLinearColor(0.09f, 0.09f, 0.1f);
	FLinearColor FallbackSkinColor = FLinearColor(0.55f, 0.38f, 0.28f);
	FLinearColor FallbackGearColor = FLinearColor(0.03f, 0.03f, 0.03f);   // Boots, belt, pads.
	FLinearColor FallbackAccentColor = FLinearColor(0.1f, 0.75f, 0.95f);  // Goggles.

	bool HasRealBody() const;

private:
	UFUNCTION()
	void HandleDeathStateChanged(bool bNowDead);

	UFUNCTION()
	void HandleKilled(AActor* Victim, AController* Killer);

	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float Delta);

	UFUNCTION()
	void HandleDownedStateChanged(bool bNowDowned);

	void ResolveAppearance();
	void UpdateFallbackBodyHeight();
	void BuildFallbackHumanoid();
	void AnimateFallbackBody(float DeltaSeconds);
	void ApplyFallbackColors();
	void SetFallbackVisible(bool bVisible);
	float FallbackWalkPhase = 0.f;

	/** Real body without an Animation Blueprint: clips found beside the mesh, switched in code. */
	void AnimateRealBody(float DeltaSeconds);
	FNALocomotionAnims BodyClips;
	bool bUseBodyClips = false;
	/** Mixamo-style hand: the gun sits in the palm but is kept pointing where the body faces. */
	bool bHoldGunForward = false;
	float AirSeconds = 0.f;
	bool bMountedPose = false;
	void UpdateRotationMode();
	void AttachWeapon(ANAWeapon* Weapon);

	FVector DefaultMeshRelativeLocation = FVector::ZeroVector;
	FRotator DefaultMeshRelativeRotation = FRotator::ZeroRotator;
	FName DefaultMeshCollisionProfile = NAME_None;
	TEnumAsByte<ECollisionResponse> DefaultCapsuleVisibilityResponse = ECR_Block;

	float InvulnerableUntil = -100.f;
	float LastHitConfirmTime = -100.f;
	float LastHitDamage = 0.f;
	bool bLastHitHeadshot = false;
	bool bLastHitKill = false;
};
