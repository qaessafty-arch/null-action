#pragma once

#include "CoreMinimal.h"
#include "Creatures/NACreature.h"
#include "Creatures/NADeer.h"
#include "NAWildlife.generated.h"

/**
 * Biome wildlife for the big map. Each land has its own hunter and its own prey:
 *   Frostfang Peaks  - Frost Bear (predator), Mountain Goat (prey)
 *   Ember Desert     - Dune Hyena (pack predator), Oryx (prey)
 *   Ashen Grassland  - Wild Boar (predator), wild horses
 *   Whispering Pines - Grey Wolf (pack predator), Deer
 * They are spawned around players by the game mode's wildlife spawner and removed when nobody is near.
 * Bodies reuse the procedural creature / herd-animal rigs with their own size, colour and behaviour,
 * until real rigged models are set in Project Settings -> NULL-ACTION Assets.
 */

/** Frost Bear: big, slow to anger, hits very hard and takes a lot of punishment. */
UCLASS()
class NULLACTION_API ANAFrostBear : public ANACreature
{
	GENERATED_BODY()

public:
	ANAFrostBear(const FObjectInitializer& ObjectInitializer);
	virtual FString GetSpeciesName() const override { return TEXT("Frost Bear"); }
	virtual int32 GetXPReward() const override { return 120; }
	virtual const FNAModelSlot& GetModelSlot() const override;

protected:
	virtual void DropLoot() override;
	virtual FName GetSkinItem() const override;
};

/** Wild Boar: small, fast, charges anyone who gets too close on the grassland. */
UCLASS()
class NULLACTION_API ANAWildBoar : public ANACreature
{
	GENERATED_BODY()

public:
	ANAWildBoar(const FObjectInitializer& ObjectInitializer);
	virtual FString GetSpeciesName() const override { return TEXT("Wild Boar"); }
	virtual int32 GetXPReward() const override { return 35; }
	virtual const FNAModelSlot& GetModelSlot() const override;

protected:
	virtual void DropLoot() override;
	virtual FName GetSkinItem() const override;
};

/** Dune Hyena: hunts the desert in packs (one call brings the rest), quick bites, flees when hurt. */
UCLASS()
class NULLACTION_API ANADuneHyena : public ANACreature
{
	GENERATED_BODY()

public:
	ANADuneHyena(const FObjectInitializer& ObjectInitializer);
	virtual FString GetSpeciesName() const override { return TEXT("Dune Hyena"); }
	virtual int32 GetXPReward() const override { return 30; }
	virtual bool IsPackHunter() const override { return true; }
	virtual const FNAModelSlot& GetModelSlot() const override;

protected:
	virtual void DropLoot() override;
	virtual FName GetSkinItem() const override;
};

/** Mountain Goat: small, very skittish prey of the peaks; bolts at anyone not sneaking. */
UCLASS()
class NULLACTION_API ANAMountainGoat : public ANADeer
{
	GENERATED_BODY()

public:
	ANAMountainGoat(const FObjectInitializer& ObjectInitializer);

protected:
	virtual bool ShouldSpookFrom(const ANAPlayerCharacter* Hunter, float Distance) const override;
	virtual float GetFleeSpeed() const override { return 1250.f; }
	virtual FString GetMountName() const override { return TEXT("mountain goat"); }
	virtual void DropLoot() override;
	virtual const FNAModelSlot& GetModelSlot() const override;
};

/** Oryx: desert antelope, wary but slower than deer; good meat and hide. */
UCLASS()
class NULLACTION_API ANAOryx : public ANADeer
{
	GENERATED_BODY()

public:
	ANAOryx(const FObjectInitializer& ObjectInitializer);

protected:
	virtual float GetFleeSpeed() const override { return 1050.f; }
	virtual FString GetMountName() const override { return TEXT("oryx"); }
	virtual void DropLoot() override;
	virtual const FNAModelSlot& GetModelSlot() const override;
};
