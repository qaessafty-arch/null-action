#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Inventory/NAInventoryComponent.h"
#include "NAPlayerRecord.generated.h"

/**
 * Server-side saved record for one player, keyed by their stable ID. Lives on the server machine
 * only (Saved/SaveGames); clients never write it. Version lets future changes migrate old saves.
 */
UCLASS()
class NULLACTION_API UNAPlayerRecord : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Version = 3;
	UPROPERTY() FString LastKnownName;
	UPROPERTY() int32 Kills = 0;
	UPROPERTY() int32 Deaths = 0;
	UPROPERTY() float PlaySeconds = 0.f;
	UPROPERTY() FDateTime FirstSeen;
	UPROPERTY() FDateTime LastSeen;
	// Version 2: progression.
	UPROPERTY() int32 Level = 1;
	UPROPERTY() int32 XP = 0;
	UPROPERTY() int32 SkillPoints = 0;
	UPROPERTY() TArray<int32> SkillRanks;
	// Version 3: class and backpack. Items are only saved from a living body, so dying (items drop
	// in the world) and then logging out can't duplicate them.
	UPROPERTY() uint8 Archetype = 0;
	UPROPERTY() bool bSavedItems = false;
	UPROPERTY() TArray<FNAItemStack> Items;
};
