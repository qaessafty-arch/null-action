#include "Core/NAAssetSettings.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace
{
	bool PackageExists(const FSoftObjectPath& Path)
	{
		return Path.IsValid() && FPackageName::DoesPackageExist(Path.GetLongPackageName());
	}
}

bool NAAssets::ApplyModel(const FNAModelSlot& Slot, USkeletalMeshComponent* MeshComponent, float CapsuleHalfHeight)
{
	if (!MeshComponent || !Slot.IsSet() || !PackageExists(Slot.Mesh.ToSoftObjectPath()))
	{
		return false;
	}
	USkeletalMesh* Loaded = Slot.Mesh.LoadSynchronous();
	if (!Loaded)
	{
		return false;
	}
	MeshComponent->SetSkeletalMeshAsset(Loaded);
	if (Slot.FitHeight > 0.f || Slot.bAutoFace)
	{
		// Fit any model to the capsule, whatever its units and facing. Work in the parent's local space:
		// the capsule may itself be scaled (smaller species reuse one body at a smaller size).
		const FBox Box = Loaded->GetBounds().GetBox();
		const USceneComponent* Parent = MeshComponent->GetAttachParent();
		const float ParentScale = Parent ? FMath::Max(0.01f, static_cast<float>(Parent->GetComponentScale().Z)) : 1.f;
		const float WorldScale = Slot.FitHeight > 0.f ? Slot.FitHeight / FMath::Max(1.f, static_cast<float>(Box.GetSize().Z)) : FMath::Max(0.01f, Slot.Scale);
		const float LocalScale = WorldScale / ParentScale;
		FRotator Facing = Slot.Rotation;
		if (Slot.bAutoFace)
		{
			// Pack models are prepared with the tail at the origin, so the head is the side that reaches furthest.
			const float Reach[4] = { static_cast<float>(Box.Max.X), static_cast<float>(-Box.Min.X), static_cast<float>(Box.Max.Y), static_cast<float>(-Box.Min.Y) };
			const float Yaws[4] = { 0.f, 180.f, -90.f, 90.f };
			int32 Best = 0;
			for (int32 Side = 1; Side < 4; ++Side)
			{
				if (Reach[Side] > Reach[Best]) { Best = Side; }
			}
			Facing = FRotator(0.f, Yaws[Best], 0.f);
		}
		const FVector Center = Facing.RotateVector(Box.GetCenter()) * LocalScale;
		const float Bottom = static_cast<float>(Box.Min.Z) * LocalScale;
		MeshComponent->SetRelativeLocationAndRotation(FVector(-Center.X, -Center.Y, -CapsuleHalfHeight - Bottom) + Slot.Offset, Facing);
		MeshComponent->SetRelativeScale3D(FVector(LocalScale));
	}
	else
	{
		MeshComponent->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -CapsuleHalfHeight) + Slot.Offset, Slot.Rotation);
		MeshComponent->SetRelativeScale3D(FVector(FMath::Max(0.01f, Slot.Scale)));
	}
	MeshComponent->SetVisibility(true);
	if (!Slot.AnimClass.IsNull() && PackageExists(Slot.AnimClass.ToSoftObjectPath()))
	{
		if (UClass* AnimClass = Slot.AnimClass.LoadSynchronous())
		{
			MeshComponent->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			MeshComponent->SetAnimInstanceClass(AnimClass);
		}
	}
	return true;
}

UStaticMesh* NAAssets::LoadStatic(const TSoftObjectPtr<UStaticMesh>& Path)
{
	if (Path.IsNull() || !PackageExists(Path.ToSoftObjectPath()))
	{
		return nullptr;
	}
	return Path.LoadSynchronous();
}

bool NAAssets::ApplyProp(const FNAPropSlot& Slot, UStaticMeshComponent* Component)
{
	UStaticMesh* Mesh = Component ? LoadStatic(Slot.Mesh) : nullptr;
	if (!Mesh)
	{
		return false;
	}
	Component->SetStaticMesh(Mesh);
	Component->EmptyOverrideMaterials(); // Use the asset's own (realistic) materials.
	Component->SetRelativeLocationAndRotation(Slot.Offset, Slot.Rotation);
	Component->SetRelativeScale3D(FVector(FMath::Max(0.01f, Slot.Scale)));
	return true;
}

USoundBase* NAAssets::LoadSound(const TSoftObjectPtr<USoundBase>& Path)
{
	if (Path.IsNull() || !PackageExists(Path.ToSoftObjectPath()))
	{
		return nullptr;
	}
	return Path.LoadSynchronous();
}

void NAAssets::PlayAt(const UObject* WorldContext, const TSoftObjectPtr<USoundBase>& Path, const FVector& Location, float Volume)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (USoundBase* Sound = LoadSound(Path))
	{
		UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, Volume);
	}
}

UNiagaraComponent* NAAssets::SpawnEffect(const UObject* WorldContext, const TSoftObjectPtr<UNiagaraSystem>& Path, const FVector& Location, const FRotator& Rotation)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || Path.IsNull() || !PackageExists(Path.ToSoftObjectPath()))
	{
		return nullptr;
	}
	UNiagaraSystem* System = Path.LoadSynchronous();
	return System ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Location, Rotation) : nullptr;
}

UNiagaraComponent* NAAssets::SpawnEffectAttached(const TSoftObjectPtr<UNiagaraSystem>& Path, USceneComponent* AttachTo, const FVector& RelativeLocation)
{
	const UWorld* World = AttachTo ? AttachTo->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || Path.IsNull() || !PackageExists(Path.ToSoftObjectPath()))
	{
		return nullptr;
	}
	UNiagaraSystem* System = Path.LoadSynchronous();
	return System ? UNiagaraFunctionLibrary::SpawnSystemAttached(System, AttachTo, NAME_None, RelativeLocation, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ false) : nullptr;
}

void NAAssets::FindLocomotionAnims(const USkeletalMesh* Mesh, FNALocomotionAnims& Out)
{
	Out = FNALocomotionAnims();
	if (!Mesh || !Mesh->GetSkeleton())
	{
		return;
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*FPackageName::GetLongPackagePath(Mesh->GetPackage()->GetName())));
	Filter.ClassPaths.Add(UAnimSequence::StaticClass()->GetClassPathName());
	Filter.bRecursivePaths = true;
	TArray<FAssetData> Found;
	Registry.GetAssets(Filter, Found);

	// Clip names differ between artists: match common words. An earlier word in a list beats a later one,
	// then the shortest name wins (the plain clip over variants like "Walk_L").
	struct FWanted { TWeakObjectPtr<UAnimSequence>* Slot; const TCHAR* Words[5]; int32 BestScore; };
	FWanted Wanted[] =
	{
		{ &Out.Idle,   { TEXT("idle"), TEXT("ilde"), TEXT("breath"), TEXT("eat"), nullptr }, MAX_int32 },
		{ &Out.Walk,   { TEXT("walk"), nullptr }, MAX_int32 },
		{ &Out.Run,    { TEXT("run"), TEXT("gallop"), TEXT("sprint"), TEXT("trot"), nullptr }, MAX_int32 },
		{ &Out.Jump,   { TEXT("standing_jump"), TEXT("jump"), nullptr }, MAX_int32 },
		{ &Out.Attack, { TEXT("attack"), TEXT("bite"), TEXT("charge"), nullptr }, MAX_int32 },
		{ &Out.Death,  { TEXT("death"), TEXT("die"), TEXT("dead"), nullptr }, MAX_int32 },
	};
	// Variants to use only when nothing plainer exists: sideways/backwards, lying, sitting, jumping, swimming, transitions.
	static const TCHAR* Avoid[] = { TEXT("b"), TEXT("bl"), TEXT("br"), TEXT("l"), TEXT("r"), TEXT("left"), TEXT("right"), TEXT("back"),
		TEXT("turn"), TEXT("turnl"), TEXT("turnr"), TEXT("start"), TEXT("stop"), TEXT("end"), TEXT("swim"), TEXT("pose"), TEXT("deathpose"),
		TEXT("lying"), TEXT("lie"), TEXT("sitting"), TEXT("siting"), TEXT("sit"), TEXT("sleep"), TEXT("jump"), TEXT("trans"), TEXT("dig"),
		TEXT("fall"), TEXT("fallen"), TEXT("falling"), TEXT("sneak"), TEXT("arise") };
	UAnimSequence* AnyClip = nullptr;
	for (const FAssetData& Data : Found)
	{
		UAnimSequence* Clip = Cast<UAnimSequence>(Data.GetAsset());
		if (!Clip || Clip->GetSkeleton() != Mesh->GetSkeleton())
		{
			continue;
		}
		Out.Keep.Emplace(Clip);
		const FString Name = Data.AssetName.ToString().ToLower();
		// A death or attack clip is only ever used for that ("death" contains "eat", "attack_run" contains "run").
		const bool bDeathClip = Name.Contains(TEXT("death")) || Name.Contains(TEXT("_die")) || Name.Contains(TEXT("dead"));
		const bool bAttackClip = !bDeathClip && (Name.Contains(TEXT("attack")) || Name.Contains(TEXT("bite")));
		AnyClip = (AnyClip || bDeathClip || bAttackClip) ? AnyClip : Clip;
		// Whole words of the name ("Arm_Boar|Walk_B_IP" -> arm boar walk b ip).
		FString Spaced = Name;
		for (TCHAR& Char : Spaced)
		{
			if (!FChar::IsAlpha(Char)) { Char = TEXT(' '); }
		}
		TArray<FString> Tokens;
		Spaced.ParseIntoArray(Tokens, TEXT(" "), true);
		bool bAvoid = false;
		for (const TCHAR* Word : Avoid) { bAvoid |= Tokens.Contains(FString(Word)); }
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Wanted); ++Index)
		{
			FWanted& Want = Wanted[Index];
			const bool bDeathSlot = Want.Slot == &Out.Death;
			const bool bAttackSlot = Want.Slot == &Out.Attack;
			if ((bDeathClip && !bDeathSlot) || (bAttackClip && !bAttackSlot) || (bDeathSlot && !bDeathClip) || (bAttackSlot && !bAttackClip))
			{
				continue;
			}
			int32 WordIndex = 0;
			for (const TCHAR* const* Word = Want.Words; *Word; ++Word, ++WordIndex)
			{
				const int32 Score = WordIndex * 100000 + Name.Len() + (bAvoid ? 1000000 : 0);
				if (Name.Contains(*Word) && Score < Want.BestScore)
				{
					*Want.Slot = Clip;
					Want.BestScore = Score;
				}
			}
		}
	}
	Out.bRealIdle = Out.Idle.IsValid();
	if (!Out.Idle.IsValid() && AnyClip)
	{
		Out.Idle = AnyClip; // A model with one clip (e.g. a flying loop) just plays it.
	}
}

void NAAssets::PlayLocomotion(USkeletalMeshComponent* MeshComponent, FNALocomotionAnims& Anims,
	float Speed, float WalkSpeed, float RunSpeed, bool bAttacking, bool bDead)
{
	if (!MeshComponent || !Anims.IsValid())
	{
		return;
	}
	UAnimSequence* Want = nullptr;
	float Rate = 1.f;
	bool bLoop = true;
	if (bDead && Anims.Death.IsValid())
	{
		Want = Anims.Death.Get();
		bLoop = false;
	}
	else if (bDead)
	{
		// No death clip: let physics take the body (ragdoll), if the model has a physics asset.
		if (!MeshComponent->IsSimulatingPhysics() && MeshComponent->GetPhysicsAsset())
		{
			MeshComponent->SetCollisionProfileName(TEXT("Ragdoll"));
			MeshComponent->SetAllBodiesSimulatePhysics(true);
			MeshComponent->SetSimulatePhysics(true);
			MeshComponent->WakeAllRigidBodies();
		}
		return;
	}
	else if (bAttacking && Anims.Attack.IsValid())
	{
		Want = Anims.Attack.Get();
	}
	else if (Speed > (WalkSpeed + RunSpeed) * 0.5f && Anims.Run.IsValid())
	{
		Want = Anims.Run.Get();
		Rate = FMath::Clamp(Speed / FMath::Max(1.f, RunSpeed), 0.6f, 1.6f);
	}
	else if (Speed > 25.f && (Anims.Walk.IsValid() || Anims.Run.IsValid()))
	{
		Want = Anims.Walk.IsValid() ? Anims.Walk.Get() : Anims.Run.Get();
		Rate = FMath::Clamp(Speed / FMath::Max(1.f, Anims.Walk.IsValid() ? WalkSpeed : RunSpeed), 0.5f, 1.8f);
	}
	else
	{
		Want = Anims.Idle.IsValid() ? Anims.Idle.Get() : (Anims.Walk.IsValid() ? Anims.Walk.Get() : Anims.Run.Get());
	}
	if (!Want)
	{
		return;
	}
	if (Anims.Playing.Get() != Want || MeshComponent->GetAnimationMode() != EAnimationMode::AnimationSingleNode)
	{
		MeshComponent->PlayAnimation(Want, bLoop);
		Anims.Playing = Want;
	}
	MeshComponent->SetPlayRate(Rate);
}

void NAAssets::LockClipsInPlace(FNALocomotionAnims& Anims)
{
	for (const TWeakObjectPtr<UAnimSequence>& Clip : { Anims.Idle, Anims.Walk, Anims.Run, Anims.Jump })
	{
		if (UAnimSequence* Sequence = Clip.Get())
		{
			Sequence->bForceRootLock = true;
			Sequence->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
		}
	}
}

void NAAssets::PlayHumanLocomotion(USkeletalMeshComponent* MeshComponent, FNALocomotionAnims& Anims, float ForwardSpeed, bool bInAir)
{
	if (!MeshComponent || (!Anims.Walk.IsValid() && !Anims.Run.IsValid()))
	{
		return;
	}
	// How fast the Mixamo Walking and Running clips travel (measured from the files), so feet match the ground.
	constexpr float WalkClipSpeed = 186.f;
	constexpr float RunClipSpeed = 595.f;
	// The upright, feet-together moment of the Walking clip; and the airborne part of the running jump clip.
	constexpr float StillPoint = 0.525f;
	constexpr float JumpStart = 0.22f;
	constexpr float JumpHold = 0.42f;

	enum EState { Still, Idle, Walk, Run, Jump = HumanJumpState };
	const float Speed = FMath::Abs(ForwardSpeed);
	// A little hysteresis, so a speed near the border doesn't flicker between walk and run.
	const float RunFrom = Anims.HumanState == Run ? 240.f : 290.f;

	int32 State = Anims.bRealIdle ? Idle : Still;
	UAnimSequence* Clip = nullptr;
	float Rate = 1.f;
	if (bInAir && Anims.Jump.IsValid())
	{
		State = Jump;
		Clip = Anims.Jump.Get();
	}
	else if (Speed > 20.f && Anims.Run.IsValid() && (Speed > RunFrom || !Anims.Walk.IsValid()))
	{
		State = Run;
		Clip = Anims.Run.Get();
		Rate = FMath::Clamp(Speed / RunClipSpeed, 0.6f, 1.5f);
	}
	else if (Speed > 20.f)
	{
		State = Walk;
		Clip = Anims.Walk.Get();
		Rate = FMath::Clamp(Speed / WalkClipSpeed, 0.5f, 1.6f);
	}
	else if (State == Idle)
	{
		Clip = Anims.Idle.Get();
	}
	else
	{
		Clip = Anims.Walk.IsValid() ? Anims.Walk.Get() : Anims.Run.Get();
		Rate = 0.f;
	}
	if (!Clip)
	{
		return;
	}
	if (ForwardSpeed < 0.f && (State == Walk || State == Run))
	{
		Rate = -Rate; // Stepping backwards: play the steps in reverse.
	}

	const float Length = Clip->GetPlayLength();
	if (Anims.HumanState != State || Anims.Playing.Get() != Clip || MeshComponent->GetAnimationMode() != EAnimationMode::AnimationSingleNode)
	{
		MeshComponent->PlayAnimation(Clip, State != Jump);
		if (State == Still)
		{
			MeshComponent->SetPosition(Length * StillPoint, false);
		}
		else if (State == Jump)
		{
			MeshComponent->SetPosition(Length * JumpStart, false);
		}
		Anims.HumanState = State;
		Anims.Playing = Clip;
	}
	if (State == Jump && MeshComponent->GetPosition() >= Length * JumpHold)
	{
		Rate = 0.f; // Hold the mid-air pose until landing, however long the fall.
	}
	MeshComponent->SetPlayRate(Rate);
}
