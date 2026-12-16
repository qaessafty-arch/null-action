#include "Core/NAGameMode.h"

#include "Creatures/NAHorse.h"
#include "Creatures/NADeer.h"
#include "Creatures/NAWolf.h"
#include "Creatures/NAWildlife.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "World/NATerrainManager.h"

// Biome wildlife: each land has its own hunters and prey, spawned out of sight around players and
// removed once nobody is near. This keeps the 16 x 16 km map alive without simulating thousands of
// animals (and without the server building terrain around animals nobody can see).

namespace NAWildlifeSpawn
{
	const FName AmbientTag(TEXT("NA.Ambient"));
	constexpr uint8 AmbientGroup = 3;

	FTransform RandomFacing(const FVector& Location)
	{
		return FTransform(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Location);
	}

	FVector GroundNear(const FVector& Center, float Radius)
	{
		const FVector2D Offset = FMath::RandPointInCircle(Radius);
		const float X = Center.X + Offset.X;
		const float Y = Center.Y + Offset.Y;
		return FVector(X, Y, NATerrain::HeightAt(X, Y) + 130.f);
	}

	template <class T>
	void Predators(UWorld* World, const FVector& Center, int32 Count)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FTransform Spawn = RandomFacing(GroundNear(Center, Index == 0 ? 0.f : 500.f));
			if (T* Animal = World->SpawnActorDeferred<T>(T::StaticClass(), Spawn, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
			{
				Animal->SetSpawnGroup(AmbientGroup);
				Animal->SetDenLocation(Center);
				Animal->Tags.Add(AmbientTag);
				Animal->FinishSpawning(Spawn);
			}
		}
	}

	template <class T>
	void Herd(UWorld* World, const FVector& Center, int32 Count, bool bRandomHorseCoat)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FTransform Spawn = RandomFacing(GroundNear(Center, Index == 0 ? 0.f : 700.f));
			if (T* Animal = World->SpawnActorDeferred<T>(T::StaticClass(), Spawn, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
			{
				Animal->SetHerdCenter(Center);
				if (bRandomHorseCoat)
				{
					Animal->SetCoat(static_cast<uint8>(FMath::RandRange(0, 3)));
				}
				Animal->Tags.Add(AmbientTag);
				Animal->FinishSpawning(Spawn);
			}
		}
	}
}

void ANAGameMode::StartWildlife()
{
	GetWorldTimerManager().SetTimer(WildlifeTimer, this, &ANAGameMode::TickWildlife, 4.f, true, 8.f);
}

void ANAGameMode::TickWildlife()
{
	using namespace NAWildlifeSpawn;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<FVector> Players;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (const APawn* Body = PC ? PC->GetPawn() : nullptr)
		{
			Players.Add(Body->GetActorLocation());
		}
	}
	if (Players.Num() == 0)
	{
		return;
	}

	// Remove wildlife 300 m from everyone; count the rest.
	TArray<FVector> Alive;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Animal = *It;
		if (!Animal->Tags.Contains(AmbientTag))
		{
			continue;
		}
		const ANAHorse* Mount = Cast<ANAHorse>(Animal);
		if (Mount && Mount->IsTamed())
		{
			Animal->Tags.Remove(AmbientTag); // Someone's horse now: it stays.
			continue;
		}
		float Nearest = TNumericLimits<float>::Max();
		for (const FVector& Where : Players)
		{
			Nearest = FMath::Min(Nearest, FVector::Dist2D(Where, Animal->GetActorLocation()));
		}
		if (Nearest > 30000.f)
		{
			Animal->Destroy();
			continue;
		}
		Alive.Add(Animal->GetActorLocation());
	}

	for (const FVector& Where : Players)
	{
		if (Alive.Num() >= MaxWildlife)
		{
			return;
		}
		int32 Around = 0;
		for (const FVector& Animal : Alive)
		{
			Around += FVector::Dist2D(Where, Animal) < 20000.f ? 1 : 0;
		}
		if (Around < WildlifePerPlayer)
		{
			SpawnAmbientAnimals(Where);
			Alive.Add(Where); // Count the new group so one tick doesn't flood an area.
		}
	}
}

void ANAGameMode::SpawnAmbientAnimals(const FVector& Near)
{
	using namespace NAWildlifeSpawn;
	UWorld* World = GetWorld();
	for (int32 Try = 0; Try < 8; ++Try)
	{
		// 60-110 m away, out of sight, on walkable dry ground, away from the start area.
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const float Distance = FMath::FRandRange(6000.f, 11000.f);
		const float X = Near.X + FMath::Cos(Angle) * Distance;
		const float Y = Near.Y + FMath::Sin(Angle) * Distance;
		if (FVector2D(X, Y).Size() < 30000.f || FMath::Max(FMath::Abs(X), FMath::Abs(Y)) > NATerrain::MapHalfSize() - 30000.f)
		{
			continue;
		}
		const float Z = NATerrain::HeightAt(X, Y);
		if (Z < NATerrain::WaterLevel() + 80.f || NATerrain::NormalAt(X, Y).Z < 0.8f)
		{
			continue;
		}
		const FVector Center(X, Y, Z + 130.f);
		const bool bPredator = FMath::FRand() < 0.4f;
		switch (NATerrain::BiomeAt(X, Y))
		{
		case NATerrain::EBiome::Mountains:
			if (bPredator) { Predators<ANAFrostBear>(World, Center, 1); }
			else           { Herd<ANAMountainGoat>(World, Center, FMath::RandRange(2, 4), false); }
			break;
		case NATerrain::EBiome::Desert:
			if (bPredator) { Predators<ANADuneHyena>(World, Center, FMath::RandRange(2, 3)); }
			else           { Herd<ANAOryx>(World, Center, FMath::RandRange(2, 3), false); }
			break;
		case NATerrain::EBiome::Forest:
			if (bPredator) { Predators<ANAWolf>(World, Center, FMath::RandRange(2, 3)); }
			else           { Herd<ANADeer>(World, Center, FMath::RandRange(2, 3), false); }
			break;
		default:
			if (bPredator) { Predators<ANAWildBoar>(World, Center, FMath::RandRange(1, 2)); }
			else           { Herd<ANAHorse>(World, Center, FMath::RandRange(2, 3), true); }
			break;
		}
		return;
	}
}
