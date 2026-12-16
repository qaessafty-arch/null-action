#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NAFireSystem.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UMaterialInterface;

/** One 5 m patch of burning ground. Heat 0..255 (rises as it catches, falls as the fuel burns out). */
USTRUCT()
struct FNAFireCell
{
	GENERATED_BODY()

	UPROPERTY() FIntPoint Cell = FIntPoint::ZeroValue;
	UPROPERTY() uint8 Heat = 0;
};

/**
 * Wildfire. The server runs a simple combustion model on a 5 m grid:
 *   - fuel depends on the land and the weather (dry grassland burns best; wet ground, snow, sand, rock and
 *     water don't burn; hot days burn faster), see NAClimate::Flammability;
 *   - each burning patch heats up, burns ~25 s and leaves scorched ground that can't burn again for a while;
 *   - fire spreads to neighbours, much faster downwind and on dry fuel;
 *   - rain damps it down and puts it out; standing in it burns you.
 * Lightning (thunderstorms, the Storm power) starts fires; owners can light one with NAFire.
 * Clients draw flames, glow and smoke and burn away the grass and bushes in scorched patches.
 */
UCLASS(NotPlaceable)
class NULLACTION_API ANAFireSystem : public AActor
{
	GENERATED_BODY()

public:
	ANAFireSystem();

	static ANAFireSystem* Get(const UObject* WorldContext);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	/** Server: set fire to the ground here if it can burn. Returns true if it caught. */
	bool Ignite(const FVector& Location);
	/** Any machine: is this spot on fire? */
	bool IsBurning(const FVector& Location) const;
	int32 GetBurningCount() const { return Burning.Num(); }

	static constexpr float CellSize = 500.f;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(ReplicatedUsing = OnRep_Burning) TArray<FNAFireCell> Burning;
	UFUNCTION() void OnRep_Burning();

	/** Most patches burning at once (keeps the network and the GPU in check). */
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Fire") int32 MaxBurning = 240;
	UPROPERTY(EditDefaultsOnly, Category = "NullAction|Fire") float DamagePerSecond = 12.f;

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Flames;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Smoke;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Glow;

private:
	void SimulateServer(float StepSeconds);
	void BurnPawns(float StepSeconds);
	void MaybeLightningFire();
	void RefreshVisuals(bool bLayoutChanged);
	FVector CellCenter(const FIntPoint& Cell) const;

	/** Server: how long each burning patch has burned, and scorched patches that can't re-ignite until a time. */
	TMap<FIntPoint, float> Age;
	TMap<FIntPoint, float> ScorchedUntil;
	float StepAccumulator = 0.f;
	float FlickerAccumulator = 0.f;
	/** Client: what we drew last, to find patches that just finished (to burn their vegetation). */
	TSet<FIntPoint> LastDrawn;
};
