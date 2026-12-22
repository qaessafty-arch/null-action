#include "Character/NACharacterBase.h"

#include "NullAction.h"
#include "Animation/AnimInstance.h"
#include "Combat/NACombatTypes.h"
#include "Combat/NAHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/NAGameMode.h"
#include "Engine/DamageEvents.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Weapons/NAWeapon.h"
#include "World/NAWorldEnvironment.h"
#include "Core/NAAssetSettings.h"

namespace NACharacter
{
	// Engine basic shapes are 100 units across; the cylinder is centred on its pivot.
	constexpr float ShapeSize = 100.f;
	constexpr float CapsuleRadius = 35.f;
	constexpr float CapsuleHalfHeight = 90.f;

	/** A Mixamo bone by its plain name: Unreal may keep, change or drop the "mixamorig:" prefix on import. */
	FName FindBone(const USkeletalMeshComponent* MeshComp, const TCHAR* PlainName)
	{
		for (const TCHAR* Prefix : { TEXT(""), TEXT("mixamorig:"), TEXT("mixamorig_") })
		{
			const FName Candidate(*(FString(Prefix) + PlainName));
			if (MeshComp->DoesSocketExist(Candidate))
			{
				return Candidate;
			}
		}
		return NAME_None;
	}
}

ANACharacterBase::ANACharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->InitCapsuleSize(NACharacter::CapsuleRadius, NACharacter::CapsuleHalfHeight);

	// Third-person action setup: the body turns toward its movement, not toward the camera.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 540.f, 0.f);
	Move->MaxWalkSpeed = RunSpeed;
	Move->MaxWalkSpeedCrouched = CrouchSpeed;
	Move->MaxAcceleration = 1600.f;
	Move->BrakingDecelerationWalking = 1800.f;
	Move->JumpZVelocity = 460.f;
	Move->AirControl = 0.3f;
	Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	Move->bCanWalkOffLedgesWhenCrouching = true;
	Move->SetCrouchedHalfHeight(55.f);

	HealthComponent = CreateDefaultSubobject<UNAHealthComponent>(TEXT("Health"));

	// Mannequin-style meshes have their origin at the feet and face +Y.
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -NACharacter::CapsuleHalfHeight), FRotator(0.f, -90.f, 0.f));
	// Keep bones updated on the server too, so server-side hit detection sees real poses.
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	BodyMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/NullAction/Characters/Standing_Jump_Running_To_Run_Forward.Standing_Jump_Running_To_Run_Forward")));
	BodyAnimClass = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(TEXT("/Game/NullAction/Characters/ABP_NullAction.ABP_NullAction_C")));

	BuildFallbackHumanoid();
	UpdateFallbackBodyHeight();
}

void ANACharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANACharacterBase, Gait);
	DOREPLIFETIME(ANACharacterBase, Weapons);
	DOREPLIFETIME(ANACharacterBase, CurrentWeapon);
	DOREPLIFETIME(ANACharacterBase, bIsAiming);
	DOREPLIFETIME(ANACharacterBase, bIsProne);
	DOREPLIFETIME_CONDITION(ANACharacterBase, bGodMode, COND_OwnerOnly);
}

void ANACharacterBase::BeginPlay()
{
	Super::BeginPlay();
	ApplyFallbackColors();

	DefaultMeshRelativeLocation = GetMesh()->GetRelativeLocation();
	DefaultMeshRelativeRotation = GetMesh()->GetRelativeRotation();
	DefaultMeshCollisionProfile = GetMesh()->GetCollisionProfileName();
	DefaultCapsuleVisibilityResponse = GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Visibility);

	HealthComponent->OnDeathStateChanged.AddDynamic(this, &ANACharacterBase::HandleDeathStateChanged);
	HealthComponent->OnHealthChanged.AddDynamic(this, &ANACharacterBase::HandleHealthChanged);
	HealthComponent->OnDownedStateChanged.AddDynamic(this, &ANACharacterBase::HandleDownedStateChanged);
	if (HasAuthority())
	{
		HealthComponent->OnKilled.AddDynamic(this, &ANACharacterBase::HandleKilled);
	}

	ApplyGait();
	ResolveAppearance();

	if (HasAuthority())
	{
		for (const TSubclassOf<ANAWeapon>& WeaponClass : DefaultWeapons)
		{
			GiveWeapon(WeaponClass, /*bEquip*/ false);
		}
	}
}

void ANACharacterBase::Destroyed()
{
	if (HasAuthority())
	{
		for (ANAWeapon* Weapon : Weapons)
		{
			if (Weapon)
			{
				Weapon->Destroy();
			}
		}
		Weapons.Empty();
	}
	Super::Destroyed();
}

// ----- Movement --------------------------------------------------------------------------------

void ANACharacterBase::SetDesiredGait(ENAGait NewGait)
{
	if (NewGait == ENAGait::Sprint && !CanSprint())
	{
		NewGait = ENAGait::Run;
	}

	if (NewGait == ENAGait::Sprint && bIsCrouched)
	{
		SetProne(false);
		UnCrouch();
	}

	if (Gait != NewGait)
	{
		Gait = NewGait;
		ApplyGait();
	}

	if (!HasAuthority())
	{
		ServerSetGait(NewGait);
	}
}

void ANACharacterBase::ServerSetGait_Implementation(ENAGait NewGait)
{
	if (static_cast<uint8>(NewGait) > static_cast<uint8>(ENAGait::Sprint))
	{
		return; // Reject garbage from a modified client.
	}
	SetDesiredGait(NewGait);
}

void ANACharacterBase::OnRep_Gait()
{
	ApplyGait();
}

void ANACharacterBase::ApplyGait()
{
	float Speed = RunSpeed;
	switch (Gait)
	{
	case ENAGait::Walk:   Speed = WalkSpeed;   break;
	case ENAGait::Run:    Speed = RunSpeed;    break;
	case ENAGait::Sprint: Speed = SprintSpeed; break;
	}

	// Aiming slows you down; you can't sprint and aim at once.
	if (bIsAiming)
	{
		Speed = FMath::Min(Speed, RunSpeed) * AimSpeedMultiplier;
	}

	float CrouchedSpeed = bIsProne ? ProneSpeed : CrouchSpeed;
	if (bIsAiming)
	{
		CrouchedSpeed *= AimSpeedMultiplier;
	}

	// Badly hurt: limp.
	if (HealthComponent && !HealthComponent->IsDead() &&
		HealthComponent->GetHealth() < HealthComponent->GetMaxHealth() * InjuredHealthFraction)
	{
		Speed *= 0.75f;
		CrouchedSpeed *= 0.75f;
	}

	// Downed: crawl.
	if (IsDowned())
	{
		Speed = 60.f;
		CrouchedSpeed = 60.f;
	}

	const float Extra = GetExtraSpeedMultiplier();
	Speed *= Extra;
	CrouchedSpeed *= Extra;

	// Deep snow / blizzards slow everyone.
	if (const ANAWorldEnvironment* Environment = ANAWorldEnvironment::Get(this))
	{
		Speed *= Environment->GetMoveSpeedScale();
		CrouchedSpeed *= Environment->GetMoveSpeedScale();
	}

	GetCharacterMovement()->MaxWalkSpeed = Speed;
	GetCharacterMovement()->MaxWalkSpeedCrouched = CrouchedSpeed;
}

void ANACharacterBase::ToggleCrouch()
{
	if (IsDead())
	{
		return;
	}

	if (bIsProne)
	{
		SetProne(false); // Prone -> crouch.
		return;
	}

	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}

	if (Gait == ENAGait::Sprint)
	{
		SetDesiredGait(ENAGait::Run);
	}
	Crouch(); // ACharacter crouch is client-predicted and server-replicated by the movement component.
}

void ANACharacterBase::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	UpdateFallbackBodyHeight();
}

void ANACharacterBase::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	if (bIsProne)
	{
		bIsProne = false; // Standing up always ends prone.
		ApplyGait();
	}
	UpdateFallbackBodyHeight();
}

void ANACharacterBase::SetProne(bool bNewProne)
{
	if (IsDead() || IsInWater())
	{
		bNewProne = false;
	}
	if (bIsProne == bNewProne)
	{
		return;
	}

	if (bNewProne)
	{
		if (Gait == ENAGait::Sprint)
		{
			SetDesiredGait(ENAGait::Run);
		}
		if (!bIsCrouched)
		{
			Crouch(); // Prone uses the crouched capsule; it's predicted by the movement component.
		}
	}

	bIsProne = bNewProne;
	OnRep_Prone();

	if (!HasAuthority())
	{
		ServerSetProne(bNewProne);
	}
}

void ANACharacterBase::ServerSetProne_Implementation(bool bNewProne)
{
	SetProne(bNewProne);
}

void ANACharacterBase::OnRep_Prone()
{
	ApplyGait();
	UpdateFallbackBodyHeight();
}

void ANACharacterBase::HandleHealthChanged(float NewHealth, float Delta)
{
	ApplyGait(); // Limp starts/stops as health crosses the injury threshold.
	if (Delta < -2.f)
	{
		NAAssets::SpawnEffect(this, UNAAssetSettings::Get()->Blood, GetActorLocation() + FVector(0.f, 0.f, 40.f)); // Real blood, if set.
	}
}

void ANACharacterBase::SetGodMode(bool bNewGodMode)
{
	if (HasAuthority())
	{
		bGodMode = bNewGodMode;
		if (HealthComponent)
		{
			HealthComponent->SetInvulnerable(bNewGodMode);
		}
	}
}

void ANACharacterBase::GrantInvulnerability(float Seconds)
{
	if (HasAuthority())
	{
		InvulnerableUntil = GetWorld()->GetTimeSeconds() + Seconds;
	}
}

void ANACharacterBase::Landed(const FHitResult& Hit)
{
	const float FallSpeed = -GetVelocity().Z;
	Super::Landed(Hit);

	// Hard landings hurt (server decides).
	if (HasAuthority() && FallSpeed > SafeLandingSpeed && !IsInWater())
	{
		const float Damage = (FallSpeed - SafeLandingSpeed) * 0.12f;
		if (HealthComponent)
		{
			HealthComponent->ApplyDamage(Damage, ENAHitZone::Limb, nullptr, nullptr, /*bBypassArmor*/ true);
		}
	}
}

// ----- Health and death ------------------------------------------------------------------------

bool ANACharacterBase::IsDead() const
{
	return HealthComponent && HealthComponent->IsDead();
}

bool ANACharacterBase::IsDowned() const
{
	return HealthComponent && HealthComponent->IsDowned();
}

void ANACharacterBase::HandleDownedStateChanged(bool bNowDowned)
{
	OnDownedChanged(bNowDowned);
}

void ANACharacterBase::OnDownedChanged(bool bNowDowned)
{
	if (bNowDowned)
	{
		if (CurrentWeapon) { CurrentWeapon->StopFire(); }
		bIsAiming = false;
		bIsProne = false;
		if (HasAuthority() || IsLocallyControlled()) { Crouch(); } // Low capsule while crawling.
		// Teammates must be able to aim the interact key at a downed body.
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	else if (!IsDead())
	{
		if (HasAuthority() || IsLocallyControlled()) { UnCrouch(); }
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, DefaultCapsuleVisibilityResponse);
	}
	UpdateRotationMode();
	ApplyGait();
	UpdateFallbackBodyHeight();
}

float ANACharacterBase::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (GetWorld() && GetWorld()->GetTimeSeconds() < InvulnerableUntil)
	{
		return 0.f; // Mid-dodge.
	}
	OnTookDamageHook();

	const float Damage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (Damage <= 0.f || !HealthComponent)
	{
		return 0.f;
	}

	ENAHitZone Zone = ENAHitZone::Body;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		Zone = NACombat::GetHitZone(static_cast<const FPointDamageEvent&>(DamageEvent).HitInfo);
	}
	return HealthComponent->ApplyDamage(Damage, Zone, EventInstigator, DamageCauser);
}

void ANACharacterBase::HandleKilled(AActor* Victim, AController* Killer)
{
	OnKilled(Killer);
}

void ANACharacterBase::OnKilled(AController* Killer)
{
	if (ANAGameMode* GameMode = GetWorld()->GetAuthGameMode<ANAGameMode>())
	{
		GameMode->OnCharacterKilled(this, Killer);
	}
}

void ANACharacterBase::HandleDeathStateChanged(bool bNowDead)
{
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	UCharacterMovementComponent* Move = GetCharacterMovement();
	USkeletalMeshComponent* MeshComp = GetMesh();
	const bool bRealBody = HasRealBody();

	if (bNowDead)
	{
		if (CurrentWeapon)
		{
			CurrentWeapon->StopFire();
		}
		bIsAiming = false;
		UpdateRotationMode();

		Move->StopMovementImmediately();
		Move->DisableMovement();

		// The body no longer blocks players or bullets.
		Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Capsule->SetCollisionResponseToChannel(NA_TRACE_WEAPON, ECR_Ignore);
		Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);

		if (bRealBody)
		{
			MeshComp->SetCollisionProfileName(TEXT("Ragdoll"));
			MeshComp->SetSimulatePhysics(true);
		}
		else
		{
			UpdateFallbackBodyHeight(); // Stand-in body falls onto its back.
		}
	}
	else
	{
		Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Capsule->SetCollisionResponseToChannel(NA_TRACE_WEAPON, bRealBody ? ECR_Ignore : ECR_Block);
		Capsule->SetCollisionResponseToChannel(ECC_Visibility, DefaultCapsuleVisibilityResponse);
		Move->SetMovementMode(MOVE_Walking);

		if (MeshComp->IsSimulatingPhysics())
		{
			MeshComp->SetSimulatePhysics(false);
			MeshComp->AttachToComponent(Capsule, FAttachmentTransformRules::KeepRelativeTransform);
			MeshComp->SetRelativeLocationAndRotation(DefaultMeshRelativeLocation, DefaultMeshRelativeRotation);
		}
		if (DefaultMeshCollisionProfile != NAME_None)
		{
			MeshComp->SetCollisionProfileName(DefaultMeshCollisionProfile);
		}

		SetFallbackVisible(!bRealBody);
		UpdateFallbackBodyHeight();
	}
}

// ----- Weapons ---------------------------------------------------------------------------------

ANAWeapon* ANACharacterBase::GiveWeapon(TSubclassOf<ANAWeapon> WeaponClass, bool bEquip)
{
	if (!HasAuthority() || !WeaponClass || IsDead())
	{
		return nullptr;
	}

	// Already carrying this gun: take its ammo instead.
	for (ANAWeapon* Existing : Weapons)
	{
		if (Existing && Existing->GetClass() == WeaponClass)
		{
			return Existing->AddReserveAmmo(Existing->GetStats().MagazineSize * 2) > 0 ? Existing : nullptr;
		}
	}

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.Instigator = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ANAWeapon* Weapon = GetWorld()->SpawnActor<ANAWeapon>(WeaponClass, GetActorTransform(), Params);
	if (!Weapon)
	{
		return nullptr;
	}

	// One weapon per slot: a new gun replaces whatever was in its slot.
	for (int32 Index = Weapons.Num() - 1; Index >= 0; --Index)
	{
		ANAWeapon* Other = Weapons[Index];
		if (Other && Other->GetStats().Slot == Weapon->GetStats().Slot)
		{
			if (CurrentWeapon == Other)
			{
				CurrentWeapon = nullptr;
			}
			Other->Destroy();
			Weapons.RemoveAt(Index);
		}
	}

	Weapons.Add(Weapon);
	AttachWeapon(Weapon);
	Weapon->SetActorHiddenInGame(true);

	if (bEquip || !CurrentWeapon)
	{
		EquipWeapon(Weapon);
	}
	return Weapon;
}

void ANACharacterBase::EquipWeapon(ANAWeapon* Weapon)
{
	if (!Weapon || Weapon == CurrentWeapon || IsDead())
	{
		return;
	}

	if (!HasAuthority())
	{
		ServerEquipWeapon(Weapon);
		return;
	}

	if (!Weapons.Contains(Weapon))
	{
		return; // Can't equip a gun you don't own.
	}

	if (CurrentWeapon)
	{
		CurrentWeapon->OnUnequipped();
	}
	CurrentWeapon = Weapon;
	CurrentWeapon->OnEquipped();
	OnRep_CurrentWeapon();
}

void ANACharacterBase::ServerEquipWeapon_Implementation(ANAWeapon* Weapon)
{
	EquipWeapon(Weapon);
}

void ANACharacterBase::EquipWeaponInSlot(int32 Slot)
{
	for (ANAWeapon* Weapon : Weapons)
	{
		if (Weapon && Weapon->GetStats().Slot == Slot)
		{
			EquipWeapon(Weapon);
			return;
		}
	}
}

void ANACharacterBase::CycleWeapon(int32 Direction)
{
	TArray<ANAWeapon*> Sorted;
	for (ANAWeapon* Weapon : Weapons)
	{
		if (Weapon)
		{
			Sorted.Add(Weapon);
		}
	}
	if (Sorted.Num() < 2)
	{
		return;
	}
	Sorted.Sort([](const ANAWeapon& A, const ANAWeapon& B) { return A.GetStats().Slot < B.GetStats().Slot; });

	const int32 CurrentIndex = FMath::Max(0, Sorted.IndexOfByKey(CurrentWeapon.Get()));
	const int32 NextIndex = (CurrentIndex + (Direction >= 0 ? 1 : -1) + Sorted.Num()) % Sorted.Num();
	EquipWeapon(Sorted[NextIndex]);
}

void ANACharacterBase::OnRep_Weapons()
{
	for (ANAWeapon* Weapon : Weapons)
	{
		AttachWeapon(Weapon);
	}
}

void ANACharacterBase::OnRep_CurrentWeapon()
{
	if (CurrentWeapon)
	{
		AttachWeapon(CurrentWeapon);
	}
	UpdateRotationMode();
}

void ANACharacterBase::AttachWeapon(ANAWeapon* Weapon)
{
	if (!Weapon)
	{
		return;
	}

	static const FName HandSocket(TEXT("hand_r"));
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (HasRealBody() && MeshComp->DoesSocketExist(HandSocket))
	{
		Weapon->AttachToComponent(MeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HandSocket);
	}
	else if (const FName MixamoHand = HasRealBody() ? NACharacter::FindBone(MeshComp, TEXT("RightHand")) : FName(NAME_None); MixamoHand != NAME_None)
	{
		// The hand bone starts at the wrist: slide the grip into the palm. AnimateRealBody keeps the barrel forward.
		bHoldGunForward = true;
		Weapon->AttachToComponent(MeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, MixamoHand);
		const FName Knuckle = NACharacter::FindBone(MeshComp, TEXT("RightHandMiddle1"));
		if (Knuckle != NAME_None)
		{
			Weapon->SetActorRelativeLocation(MeshComp->GetSocketTransform(Knuckle, RTS_ParentBoneSpace).GetLocation() * 0.7f);
		}
	}
	else
	{
		// Stand-in body: hold the gun at the right side, chest height, pointing forward.
		Weapon->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Weapon->SetActorRelativeLocation(FVector(30.f, 24.f, 25.f));
	}
}

void ANACharacterBase::SetAiming(bool bNewAiming)
{
	if (IsDead() || !CurrentWeapon)
	{
		bNewAiming = false;
	}
	if (bIsAiming == bNewAiming)
	{
		return;
	}

	bIsAiming = bNewAiming;
	if (bIsAiming && Gait == ENAGait::Sprint)
	{
		SetDesiredGait(ENAGait::Run);
	}
	OnRep_Aiming();

	if (!HasAuthority())
	{
		ServerSetAiming(bNewAiming);
	}
}

void ANACharacterBase::ServerSetAiming_Implementation(bool bNewAiming)
{
	SetAiming(bNewAiming);
}

void ANACharacterBase::OnRep_Aiming()
{
	ApplyGait();
	UpdateRotationMode();
}

void ANACharacterBase::UpdateRotationMode()
{
	// While aiming, the body faces where the camera looks (strafe); otherwise it faces its movement.
	const bool bStrafe = bIsAiming && CurrentWeapon != nullptr;
	GetCharacterMovement()->bOrientRotationToMovement = !bStrafe;
	GetCharacterMovement()->bUseControllerDesiredRotation = bStrafe;
}

void ANACharacterBase::GetAimViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	GetActorEyesViewPoint(OutLocation, OutRotation);
}

void ANACharacterBase::NotifyHitConfirmed(float Damage, bool bHeadshot, bool bKilled)
{
	LastHitConfirmTime = GetWorld()->GetTimeSeconds();
	LastHitDamage = Damage;
	bLastHitHeadshot = bHeadshot;
	bLastHitKill = bKilled;
}

// ----- Appearance ------------------------------------------------------------------------------

bool ANACharacterBase::HasRealBody() const
{
	return GetMesh() && GetMesh()->GetSkeletalMeshAsset() != nullptr;
}

void ANACharacterBase::ResolveAppearance()
{
	USkeletalMeshComponent* MeshComp = GetMesh();

	// 1) A model plugged in through Project Settings -> NULL-ACTION Assets wins.
	if (const FNAModelSlot* Slot = GetModelSlot())
	{
		if (!MeshComp->GetSkeletalMeshAsset())
		{
			NAAssets::ApplyModel(*Slot, MeshComp, GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());
		}
	}

	// Only touch disk if the asset is actually in the project; a missing pack is expected, not an error.
	auto AssetExists = [](const FSoftObjectPath& Path)
	{
		return Path.IsValid() && FPackageName::DoesPackageExist(Path.GetLongPackageName());
	};

	// Epic's free UE mannequin from the Third Person content pack: its folder layout differs between engine
	// versions, so try the known locations when the configured one isn't there.
	if (!AssetExists(BodyMesh.ToSoftObjectPath()))
	{
		static const TCHAR* MeshCandidates[] = {
			TEXT("/Game/NullAction/Characters/Standing_Jump_Running_To_Run_Forward.Standing_Jump_Running_To_Run_Forward"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn"),
		};
		for (const TCHAR* Candidate : MeshCandidates)
		{
			if (AssetExists(FSoftObjectPath(Candidate)))
			{
				BodyMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(Candidate));
				break;
			}
		}
	}
	if (!AssetExists(BodyAnimClass.ToSoftObjectPath()))
	{
		static const TCHAR* AnimCandidates[] = {
			TEXT("/Game/NullAction/Characters/ABP_NullAction.ABP_NullAction_C"),
			TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C"),
			TEXT("/Game/Characters/Mannequins/Animations/ABP_Manny.ABP_Manny_C"),
			TEXT("/Game/Characters/Mannequins/Animations/ABP_Quinn.ABP_Quinn_C"),
		};
		for (const TCHAR* Candidate : AnimCandidates)
		{
			if (AssetExists(FSoftObjectPath(Candidate)))
			{
				BodyAnimClass = TSoftClassPtr<UAnimInstance>(FSoftObjectPath(Candidate));
				break;
			}
		}
	}

	if (!MeshComp->GetSkeletalMeshAsset() && AssetExists(BodyMesh.ToSoftObjectPath()))
	{
		if (USkeletalMesh* Loaded = BodyMesh.LoadSynchronous())
		{
			MeshComp->SetSkeletalMeshAsset(Loaded);
		}
	}

	// Clips imported beside our own character mesh (Walking, Running, Idle, a jump): switch between them in code.
	if (!bUseBodyClips && MeshComp->GetSkeletalMeshAsset() && !MeshComp->GetAnimInstance()
		&& MeshComp->GetSkeletalMeshAsset()->GetPathName().StartsWith(TEXT("/Game/NullAction/")))
	{
		NAAssets::FindLocomotionAnims(MeshComp->GetSkeletalMeshAsset(), BodyClips);
		if (BodyClips.Walk.IsValid() || BodyClips.Run.IsValid())
		{
			bUseBodyClips = true;
			NAAssets::LockClipsInPlace(BodyClips);
			UE_LOG(LogNullAction, Log, TEXT("%s: animation clips: idle %s, walk %s, run %s, jump %s"), *GetName(),
				BodyClips.bRealIdle ? *GetNameSafe(BodyClips.Idle.Get()) : TEXT("(none, holding a still pose)"),
				*GetNameSafe(BodyClips.Walk.Get()), *GetNameSafe(BodyClips.Run.Get()), *GetNameSafe(BodyClips.Jump.Get()));
		}
	}

	if (!bUseBodyClips && MeshComp->GetSkeletalMeshAsset() && !MeshComp->GetAnimInstance() && AssetExists(BodyAnimClass.ToSoftObjectPath()))
	{
		if (UClass* AnimClass = BodyAnimClass.LoadSynchronous())
		{
			MeshComp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			MeshComp->SetAnimInstanceClass(AnimClass);
		}
	}

	const bool bRealBody = HasRealBody();
	SetFallbackVisible(!bRealBody);

	// With a real skeleton, bullets hit the mesh (per-bone headshots); with a stand-in they hit the capsule.
	GetCapsuleComponent()->SetCollisionResponseToChannel(NA_TRACE_WEAPON, bRealBody ? ECR_Ignore : ECR_Block);
	MeshComp->SetCollisionResponseToChannel(NA_TRACE_WEAPON, bRealBody ? ECR_Block : ECR_Ignore);

	if (!bRealBody)
	{
		UE_LOG(LogNullAction, Verbose,
			TEXT("%s: no skeletal mesh found at %s. Showing stand-in body. Add the Third Person content pack or set BodyMesh in a Blueprint subclass."),
			*GetName(), *BodyMesh.ToString());
	}

	// Weapons attached before the body loaded may need to move to the hand socket.
	for (ANAWeapon* Weapon : Weapons)
	{
		AttachWeapon(Weapon);
	}
}
