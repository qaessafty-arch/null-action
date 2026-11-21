#include "Creatures/NAWildlife.h"

#include "Character/NAPlayerCharacter.h"
#include "Combat/NAHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/NAAssetSettings.h"
#include "Interaction/NAResourceNode.h"
#include "Inventory/NAItems.h"

namespace NAWildlife
{
	/** Spawned by the wildlife spawner: never respawned by the old fixed-den timers. */
	constexpr uint8 AmbientGroup = 3;

	void DropAround(const AActor* Animal, FName Item, int32 Count, float Side)
	{
		ANAItemPickup::Drop(Animal->GetWorld(), Animal->GetActorLocation() + Animal->GetActorRightVector() * Side, Item, Count);
	}
}

// ----- Frost Bear ------------------------------------------------------------------------------------

ANAFrostBear::ANAFrostBear(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->SetRelativeScale3D(FVector(1.3f));
	HealthComponent->SetMaxHealth(420.f);
	BiteDamage = 38.f;
	BiteRange = 280.f;
	BiteCooldownSeconds = 2.1f;
	BodyColor = FLinearColor(0.72f, 0.72f, 0.70f);  // Frost-white fur.
	GlowColor = FLinearColor(0.45f, 0.75f, 1.f);     // Pale blue eyes.
	SpawnGroup = NAWildlife::AmbientGroup;
}

void ANAFrostBear::DropLoot()
{
	NAWildlife::DropAround(this, TEXT("WolfPelt"), 3, 140.f); // A heavy pelt: as warm as three wolf pelts.
	NAWildlife::DropAround(this, NAItems::RawMeat(), 5, -140.f);
}

FName ANAFrostBear::GetSkinItem() const { return TEXT("WolfPelt"); }
const FNAModelSlot& ANAFrostBear::GetModelSlot() const { return UNAAssetSettings::Get()->FrostBear; }

// ----- Wild Boar -------------------------------------------------------------------------------------

ANAWildBoar::ANAWildBoar(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->SetRelativeScale3D(FVector(0.6f));
	HealthComponent->SetMaxHealth(110.f);
	BiteDamage = 16.f;
	BiteRange = 170.f;
	BiteCooldownSeconds = 1.3f;
	BodyColor = FLinearColor(0.16f, 0.11f, 0.08f);  // Dark bristly brown.
	GlowColor = FLinearColor(0.6f, 0.25f, 0.1f);
	SpawnGroup = NAWildlife::AmbientGroup;
}

void ANAWildBoar::DropLoot()
{
	NAWildlife::DropAround(this, NAItems::RawMeat(), 3, 110.f);
	NAWildlife::DropAround(this, TEXT("DeerHide"), 1, -110.f);
}

FName ANAWildBoar::GetSkinItem() const { return TEXT("DeerHide"); }
const FNAModelSlot& ANAWildBoar::GetModelSlot() const { return UNAAssetSettings::Get()->WildBoar; }

// ----- Dune Hyena ------------------------------------------------------------------------------------

ANADuneHyena::ANADuneHyena(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->SetRelativeScale3D(FVector(0.66f));
	HealthComponent->SetMaxHealth(85.f);
	BiteDamage = 13.f;
	BiteRange = 180.f;
	BiteCooldownSeconds = 1.0f;
	BodyColor = FLinearColor(0.50f, 0.40f, 0.26f);  // Sandy coat.
	GlowColor = FLinearColor(0.95f, 0.7f, 0.2f);
	SpawnGroup = NAWildlife::AmbientGroup;
}

void ANADuneHyena::DropLoot()
{
	NAWildlife::DropAround(this, NAItems::RawMeat(), 2, 110.f);
	NAWildlife::DropAround(this, TEXT("WolfPelt"), 1, -110.f);
}

FName ANADuneHyena::GetSkinItem() const { return TEXT("WolfPelt"); }
const FNAModelSlot& ANADuneHyena::GetModelSlot() const { return UNAAssetSettings::Get()->DuneHyena; }

// ----- Mountain Goat ---------------------------------------------------------------------------------

ANAMountainGoat::ANAMountainGoat(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->SetRelativeScale3D(FVector(0.55f));
	HealthComponent->SetMaxHealth(60.f);
	CoatIndex = 5; // Off-white.
}

bool ANAMountainGoat::ShouldSpookFrom(const ANAPlayerCharacter* Hunter, float Distance) const
{
	// Goats see you from further away than deer do.
	return Distance < 2200.f && Hunter->GetVelocity().Size2D() > 150.f;
}

void ANAMountainGoat::DropLoot()
{
	NAWildlife::DropAround(this, NAItems::RawMeat(), 2, 100.f);
	NAWildlife::DropAround(this, TEXT("DeerHide"), 1, -100.f);
}

const FNAModelSlot& ANAMountainGoat::GetModelSlot() const { return UNAAssetSettings::Get()->MountainGoat; }

// ----- Oryx ------------------------------------------------------------------------------------------

ANAOryx::ANAOryx(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GetCapsuleComponent()->SetRelativeScale3D(FVector(0.8f));
	HealthComponent->SetMaxHealth(95.f);
	CoatIndex = 6; // Sand.
}

void ANAOryx::DropLoot()
{
	NAWildlife::DropAround(this, NAItems::RawMeat(), 4, 110.f);
	NAWildlife::DropAround(this, TEXT("DeerHide"), 2, -110.f);
}

const FNAModelSlot& ANAOryx::GetModelSlot() const { return UNAAssetSettings::Get()->Oryx; }
