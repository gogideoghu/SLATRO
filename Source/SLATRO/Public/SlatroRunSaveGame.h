#pragma once

#include "CoreMinimal.h"
#include "SlatroGameSubsystem.h"
#include "SlatroRunSaveGame.generated.h"

USTRUCT()
struct FSlatroSavedStrip
{
    GENERATED_BODY()
    UPROPERTY(SaveGame) TArray<FReelCell> Cells;
};

UCLASS()
class SLATRO_API USlatroRunSaveGame : public USaveGame
{
    GENERATED_BODY()
public:
    static constexpr int32 CurrentVersion=15;
    UPROPERTY(SaveGame) TArray<FSlatroStationStock> StationStock;
    UPROPERTY(SaveGame) bool bLegacyGear=false;
    UPROPERTY(SaveGame) FSlatroEnergy Energy;
    UPROPERTY(SaveGame) FSlatroDrive Drive;
    UPROPERTY(SaveGame) FSlatroGearTrain Gears;
    UPROPERTY(SaveGame) int32 Version=1;
    UPROPERTY(SaveGame) FSlatroMachineState Machine;
    UPROPERTY(SaveGame) TArray<ESlatroBossGimmick> BossDeck;
    UPROPERTY(SaveGame) int32 BossBase=0;
    UPROPERTY(SaveGame) FSlatroBossState Circuit;
    UPROPERTY(SaveGame) int32 BossCycle=INDEX_NONE;
    UPROPERTY(SaveGame) int32 NoiseReel=INDEX_NONE;
    UPROPERTY(SaveGame) int32 PendingSpinPenalty=0;
    UPROPERTY(SaveGame) TArray<FName> ResolvedChoices;
    UPROPERTY(SaveGame) double TargetScore=0;
    UPROPERTY(SaveGame) int32 Seed=0;
    UPROPERTY(SaveGame) ESlatroGamePhase GamePhase=ESlatroGamePhase::Ready;
    UPROPERTY(SaveGame) TArray<FSlatroSavedStrip> ReelStrips;
    UPROPERTY(SaveGame) int32 Ante;
    UPROPERTY(SaveGame) int32 BlindIndex;
    UPROPERTY(SaveGame) int32 Gold;
    UPROPERTY(SaveGame) int32 SpinsLeft;
    UPROPERTY(SaveGame) int32 MaxSpins;
    UPROPERTY(SaveGame) int32 NudgesLeft;
    UPROPERTY(SaveGame) int32 MaxNudges;
    UPROPERTY(SaveGame) int32 MaxBagSlots;
    UPROPERTY(SaveGame) int32 MaxStashSlots;
    UPROPERTY(SaveGame) int32 ScoredSpinsThisRound;
    UPROPERTY(SaveGame) int32 BlindReward;
    UPROPERTY(SaveGame) int32 Payout;
    UPROPERTY(SaveGame) int32 Cleared;
    UPROPERTY(SaveGame) int32 UsedNudges;
    UPROPERTY(SaveGame) FName LastHandId = NAME_None;
    UPROPERTY(SaveGame) int32 NudgesThisSpin = 0;
    UPROPERTY(SaveGame) int32 ExtraChips;
    UPROPERTY(SaveGame) int32 ExtraMult;
    UPROPERTY(SaveGame) int32 Boost;
    UPROPERTY(SaveGame) FSlatroRoute Route;
    UPROPERTY(SaveGame) TArray<FName> RewardChoices;
    UPROPERTY(SaveGame) TArray<FName> ReserveTickets;
    UPROPERTY(SaveGame) int32 PurchasedMask = 0;
    UPROPERTY(SaveGame) int32 AltarUseCount;
    UPROPERTY(SaveGame) int32 LuckMeter;
    UPROPERTY(SaveGame) int32 SampleCount;
    UPROPERTY(SaveGame) int32 GambleUses;
    UPROPERTY(SaveGame) int32 Interest;
    UPROPERTY(SaveGame) int32 RunSpins;
    UPROPERTY(SaveGame) int32 FreeAdds;
    UPROPERTY(SaveGame) int32 FreeCuts;
    UPROPERTY(SaveGame) int32 PaidReplacements=0;
    UPROPERTY(SaveGame) double RoundScore;
    UPROPERTY(SaveGame) double LastGain;
    UPROPERTY(SaveGame) double RunBest;
    UPROPERTY(SaveGame) bool bOverkill;
    UPROPERTY(SaveGame) bool bDismantled;
    UPROPERTY(SaveGame) bool bLastAnvilCursed;
    UPROPERTY(SaveGame) FName Hand;
    UPROPERTY(SaveGame) FName BossTicket;
    UPROPERTY(SaveGame) ESlatroBossGimmick Boss;
    UPROPERTY(SaveGame) FString BlindName;
    UPROPERTY(SaveGame) FString BossText;
    UPROPERTY(SaveGame) FScoringStep Display;
    UPROPERTY(SaveGame) TArray<int32> ReelIndices;
    UPROPERTY(SaveGame) TArray<FName> OwnedTickets;
    UPROPERTY(SaveGame) TArray<FName> ActiveEventStations;
    UPROPERTY(SaveGame) TArray<FName> Offers;
    UPROPERTY(SaveGame) TArray<FName> ComboOffers;
    UPROPERTY(SaveGame) TArray<FName> ModOffers;
    UPROPERTY(SaveGame) TSet<FName> OwnedVouchers;
    UPROPERTY(SaveGame) TMap<FName,int32> ComboLevels;
    UPROPERTY(SaveGame) TMap<FName,int32> JokerUpgradePurchases;
    UPROPERTY(SaveGame) TMap<int32,FReelCell> Copies;
    UPROPERTY(SaveGame) TMap<int32,FName> WildSelections;
    UPROPERTY(SaveGame) TArray<FJokerCardInstance> ActiveBag;
    UPROPERTY(SaveGame) TArray<int32> BaySlots;
    UPROPERTY(SaveGame) TArray<int32> StashSlots;
    UPROPERTY(SaveGame) TArray<FJokerCardInstance> StorageStash;
    void Capture(const USlatroGameSubsystem& G);
    bool CanRestore(const USlatroGameSubsystem& G) const;
    void Restore(USlatroGameSubsystem& G) const;
};

UCLASS()
class SLATRO_API USlatroUserSettings : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY(SaveGame) int32 Master=100;
    UPROPERTY(SaveGame) int32 Machine=100;
    UPROPERTY(SaveGame) int32 Scoring=100;
    UPROPERTY(SaveGame) bool bMuted=false;
    UPROPERTY(SaveGame) bool bCRT=false;
    UPROPERTY(SaveGame) bool bReduced=false;
    UPROPERTY(SaveGame) int32 Speed=1;
};
