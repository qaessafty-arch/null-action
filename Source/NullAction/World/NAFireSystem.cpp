#include "World/NAFireSystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Core/NAAssetSettings.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "World/NAClimate.h"
#include "World/NATerrainManager.h"
#include "World/NAWorldEnvironment.h"

namespace NAFire
{
	constexpr float StepSeconds = 0.5f;
	constexpr float BurnSeconds = 25.f;          // How long a patch burns before its fuel is gone.
	constexpr float ScorchSeconds = 900.f;       // Burnt ground can't catch again for 15 minutes.
	constexpr float SpreadPerSecond = 0.09f;     // Base chance per second to light a neighbour (times fuel, wind).
	constexpr int32 MaxGlowLights = 12;          // Nearest burning patches that cast light.
}

ANAFireSystem::ANAFireSystem()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(4.f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ANAFireSystem* ANAFireSystem::Get(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ANAFireSystem> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void ANAFireSystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANAFireSystem, Burning);
}

void ANAFireSystem::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Flames: tall cones; smoke: wide spheres drifting with the wind. Real materials come from the asset pack
	// (M_NA_Fire is unlit and glowing, M_NA_Smoke translucent); without them the shapes use the plain engine look.
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	const UNAAssetSettings* Assets = UNAAssetSettings::Get();
	auto Make = [this](UStaticMesh* Shape, const TSoftObjectPtr<UMaterialInterface>& Material)
	{
		UInstancedStaticMeshComponent* Instances = NewObject<UInstancedStaticMeshComponent>(this);
		Instances->SetupAttachment(RootComponent);
		Instances->SetStaticMesh(Shape);
		Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Instances->SetCastShadow(false);
		Instances->SetMobility(EComponentMobility::Movable);
		if (!Material.IsNull() && FPackageName::DoesPackageExist(Material.ToSoftObjectPath().GetLongPackageName()))
		{
			if (UMaterialInterface* Loaded = Material.LoadSynchronous())
			{
				Instances->SetMaterial(0, Loaded);
			}
		}
		Instances->RegisterComponent();
		return Instances;
	};
	Flames = Make(Cone, Assets->FireMaterial);
	Smoke = Make(Sphere, Assets->SmokeMaterial);
	for (int32 Index = 0; Index < NAFire::MaxGlowLights; ++Index)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->SetLightColor(FLinearColor(1.f, 0.45f, 0.12f));
		Light->SetAttenuationRadius(1400.f);
		Light->SetIntensity(0.f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
		Glow.Add(Light);
	}
}

FVector ANAFireSystem::CellCenter(const FIntPoint& Cell) const
{
	const float X = (Cell.X + 0.5f) * CellSize;
	const float Y = (Cell.Y + 0.5f) * CellSize;
	return FVector(X, Y, NATerrain::HeightAt(X, Y));
}

bool ANAFireSystem::IsBurning(const FVector& Location) const
{
	const FIntPoint Cell(FMath::FloorToInt(Location.X / CellSize), FMath::FloorToInt(Location.Y / CellSize));
	return Burning.ContainsByPredicate([&Cell](const FNAFireCell& Each) { return Each.Cell == Cell; });
}

bool ANAFireSystem::Ignite(const FVector& Location)
{
	if (!HasAuthority() || Burning.Num() >= MaxBurning)
	{
		return false;
	}
	const FIntPoint Cell(FMath::FloorToInt(Location.X / CellSize), FMath::FloorToInt(Location.Y / CellSize));
	const float* Until = ScorchedUntil.Find(Cell);
	const float Now = GetWorld()->GetTimeSeconds();
	if (IsBurning(Location) || (Until && *Until > Now) || NAClimate::Flammability(this, CellCenter(Cell)) < 0.08f)
	{
		return false;
	}
	FNAFireCell NewCell;
	NewCell.Cell = Cell;
	NewCell.Heat = 60;
	Burning.Add(NewCell);
	Age.Add(Cell, 0.f);
	return true;
}

void ANAFireSystem::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority())
	{
		StepAccumulator += DeltaSeconds;
		while (StepAccumulator >= NAFire::StepSeconds)
		{
			StepAccumulator -= NAFire::StepSeconds;
			SimulateServer(NAFire::StepSeconds);
			BurnPawns(NAFire::StepSeconds);
			MaybeLightningFire();
		}
	}
	if (GetNetMode() != NM_DedicatedServer && Flames)
	{
		FlickerAccumulator += DeltaSeconds;
		if (FlickerAccumulator >= 1.f / 15.f)
		{
			FlickerAccumulator = 0.f;
			RefreshVisuals(false);
		}
	}
}

void ANAFireSystem::SimulateServer(float StepSeconds)
{
	if (Burning.Num() == 0)
	{
		return;
	}
	const ANAWorldEnvironment* Environment = ANAWorldEnvironment::Get(this);
	const float Rain = Environment ? Environment->GetBlendedProfile().Rain : 0.f;
	const FVector Wind = NAClimate::Wind(this);
	const FVector WindDir = Wind.GetSafeNormal2D();
	const float WindSpeed = Wind.Size2D();
	const float Now = GetWorld()->GetTimeSeconds();

	TArray<FIntPoint> ToIgnite;
	for (int32 Index = Burning.Num() - 1; Index >= 0; --Index)
	{
		FNAFireCell& Cell = Burning[Index];
		float& Burned = Age.FindOrAdd(Cell.Cell);
		Burned += StepSeconds * (1.f + Rain * 3.f); // Rain makes it burn out (be put out) faster.
		// Heat: catches over ~5 s, burns hot, dies down as the fuel runs out.
		const float Life = Burned / NAFire::BurnSeconds;
		const float Heat = Life < 0.2f ? Life / 0.2f : FMath::Clamp((1.f - Life) / 0.8f, 0.f, 1.f);
		Cell.Heat = static_cast<uint8>(FMath::Clamp(Heat * (1.f - Rain * 0.6f), 0.f, 1.f) * 255.f);
		if (Life >= 1.f || (Rain > 0.6f && FMath::FRand() < 0.04f * Rain))
		{
			ScorchedUntil.Add(Cell.Cell, Now + NAFire::ScorchSeconds);
			Age.Remove(Cell.Cell);
			Burning.RemoveAtSwap(Index);
			continue;
		}
		if (Heat < 0.4f)
		{
			continue; // Smouldering patches don't spread.
		}
		// Spread to the 8 neighbours: fuel x wind (strongly favoured downwind, rarely upwind).
		for (int32 DY = -1; DY <= 1; ++DY)
		{
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				if (DX == 0 && DY == 0)
				{
					continue;
				}
				const FIntPoint Next(Cell.Cell.X + DX, Cell.Cell.Y + DY);
				const FVector Direction = FVector(static_cast<float>(DX), static_cast<float>(DY), 0.f).GetSafeNormal();
				const float Downwind = FVector::DotProduct(Direction, WindDir);
				const float WindFactor = FMath::Max(0.15f, 1.f + Downwind * WindSpeed / 4.f);
				const float Chance = NAFire::SpreadPerSecond * StepSeconds * Heat * WindFactor * (1.f - Rain);
				if (FMath::FRand() < Chance)
				{
					ToIgnite.AddUnique(Next);
				}
			}
		}
	}
	for (const FIntPoint& Next : ToIgnite)
	{
		Ignite(CellCenter(Next));
	}
}

void ANAFireSystem::BurnPawns(float StepSeconds)
{
	if (Burning.Num() == 0)
	{
		return;
	}
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* Pawn = *It;
		const FVector Location = Pawn->GetActorLocation();
		const FIntPoint Cell(FMath::FloorToInt(Location.X / CellSize), FMath::FloorToInt(Location.Y / CellSize));
		for (const FNAFireCell& Each : Burning)
		{
			if (Each.Cell == Cell && Each.Heat > 60 && FMath::Abs(Location.Z - CellCenter(Cell).Z) < 400.f)
			{
				UGameplayStatics::ApplyDamage(Pawn, DamagePerSecond * StepSeconds * Each.Heat / 255.f, nullptr, this, UDamageType::StaticClass());
				break;
			}
		}
	}
}

void ANAFireSystem::MaybeLightningFire()
{
	// Dry lightning: in a thunderstorm, now and then a strike near a player sets the ground alight
	// (only where it can still burn; soaked ground usually won't).
	const ANAWorldEnvironment* Environment = ANAWorldEnvironment::Get(this);
	const float Strikes = Environment ? Environment->GetBlendedProfile().LightningPerMinute : 0.f;
	if (Strikes <= 0.f || FMath::FRand() > Strikes / 120.f * 0.25f)
	{
		return;
	}
	TArray<APawn*> Players;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APawn* Body = It->Get() ? It->Get()->GetPawn() : nullptr)
		{
			Players.Add(Body);
		}
	}
	if (Players.Num() > 0)
	{
		const FVector Near = Players[FMath::RandRange(0, Players.Num() - 1)]->GetActorLocation();
		const FVector2D Offset = FMath::RandPointInCircle(30000.f);
		Ignite(FVector(Near.X + Offset.X, Near.Y + Offset.Y, 0.f));
	}
}

void ANAFireSystem::OnRep_Burning()
{
	RefreshVisuals(true);
}

void ANAFireSystem::RefreshVisuals(bool bLayoutChanged)
{
	if (!Flames || !Smoke)
	{
		return;
	}
	// Patches that just stopped burning: burn away their grass and bushes.
	TSet<FIntPoint> Now;
	for (const FNAFireCell& Each : Burning)
	{
		Now.Add(Each.Cell);
	}
	if (bLayoutChanged || HasAuthority())
	{
		for (const FIntPoint& Old : LastDrawn)
		{
			if (!Now.Contains(Old))
			{
				for (TActorIterator<ANATerrainManager> It(GetWorld()); It; ++It)
				{
					It->ScorchArea(CellCenter(Old), CellSize * 0.75f);
				}
			}
		}
		LastDrawn = Now;
	}

	// Flames (3 per patch) and one smoke puff per patch, flickering, sized by heat, leaning with the wind.
	const float Time = GetWorld()->GetTimeSeconds();
	const FVector Wind = NAClimate::Wind(this);
	const FRotator Lean(FMath::Clamp(Wind.Size2D() * 2.f, 0.f, 25.f), Wind.Rotation().Yaw, 0.f);
	TArray<FTransform> FlameTransforms;
	TArray<FTransform> SmokeTransforms;
	for (const FNAFireCell& Each : Burning)
	{
		const float Heat = Each.Heat / 255.f;
		const FVector Center = CellCenter(Each.Cell);
		const uint32 Seed = GetTypeHash(Each.Cell);
		for (int32 Tongue = 0; Tongue < 3; ++Tongue)
		{
			const float Phase = (Seed % 97) * 0.13f + Tongue * 2.1f;
			const float Flicker = 0.75f + 0.25f * FMath::Sin(Time * (9.f + Tongue * 3.f) + Phase);
			const FVector Offset(((Seed >> (Tongue * 3)) % 7 - 3) * 60.f, ((Seed >> (Tongue * 4 + 1)) % 7 - 3) * 60.f, 0.f);
			const float Height = (90.f + 160.f * Heat) * Flicker;
			FlameTransforms.Add(FTransform(FRotator(Lean.Pitch * 0.5f, Lean.Yaw, 0.f), Center + Offset + FVector(0.f, 0.f, Height * 0.5f),
				FVector(1.2f * Heat + 0.3f, 1.2f * Heat + 0.3f, Height / 100.f)));
		}
		const float Rise = FMath::Fmod(Time * 0.35f + (Seed % 13) * 0.07f, 1.f);
		const FVector Drift = Wind * 100.f * Rise * 0.8f;
		SmokeTransforms.Add(FTransform(FRotator::ZeroRotator, Center + Drift + FVector(0.f, 0.f, 300.f + Rise * 900.f),
			FVector(2.f + Rise * 5.f) * (0.4f + Heat)));
	}
	Flames->ClearInstances();
	Flames->AddInstances(FlameTransforms, false);
	Smoke->ClearInstances();
	Smoke->AddInstances(SmokeTransforms, false);

	// Glow: the nearest patches light the surroundings.
	FVector View = FVector::ZeroVector;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager) { View = PC->PlayerCameraManager->GetCameraLocation(); }
	}
	TArray<const FNAFireCell*> Sorted;
	for (const FNAFireCell& Each : Burning) { Sorted.Add(&Each); }
	Sorted.Sort([this, &View](const FNAFireCell& A, const FNAFireCell& B)
	{
		return FVector::DistSquared(CellCenter(A.Cell), View) < FVector::DistSquared(CellCenter(B.Cell), View);
	});
	for (int32 Index = 0; Index < Glow.Num(); ++Index)
	{
		UPointLightComponent* Light = Glow[Index];
		if (Index < Sorted.Num())
		{
			const float Heat = Sorted[Index]->Heat / 255.f;
			Light->SetWorldLocation(CellCenter(Sorted[Index]->Cell) + FVector(0.f, 0.f, 150.f));
			Light->SetIntensity(30000.f * Heat * (0.8f + 0.2f * FMath::Sin(Time * 13.f + Index)));
		}
		else
		{
			Light->SetIntensity(0.f);
		}
	}
}
