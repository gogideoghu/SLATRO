#pragma once

#include "CoreMinimal.h"
#include "SlatroDataTypes.h"
#include "SlatroDrive.generated.h"

// The controls belong to the five reels. Usage survives stashing, swapping and
// saving, while the currently equipped circuits determine available capacity.
USTRUCT()
struct SLATRO_API FSlatroDrive
{
    GENERATED_BODY()

    UPROPERTY(SaveGame) TArray<FReelCell> Previous;
    UPROPERTY(SaveGame) TArray<int32> Rows;
    UPROPERTY(SaveGame) TMap<FName,int32> Spent;
    UPROPERTY(SaveGame) int32 Held=0;
    UPROPERTY(SaveGame) int32 Bypass=0;
    UPROPERTY(SaveGame) int32 Auxiliary=-1;
    UPROPERTY(SaveGame) bool bReverse=false;
    UPROPERTY(SaveGame) int32 LastDirection=0;
    UPROPERTY(SaveGame) int32 Streak=0;
    // Eligibility only. No resource is produced or spent by these counters.
    uint64 LastGeneratorEvent=0;
    UPROPERTY(SaveGame) int32 GeneratorMoves=0;
    UPROPERTY(SaveGame) TSet<int32> Converted;
    UPROPERTY(SaveGame) int32 Linked=0;
    UPROPERTY(SaveGame) int32 Reversed=0;
    UPROPERTY(SaveGame) int32 Refunds=0;
    UPROPERTY(SaveGame) bool bBonusSpin=false;
    UPROPERTY(SaveGame) int32 Restores=0;
    UPROPERTY(SaveGame) TMap<int32,FName> TempEnhancements;

    FSlatroDrive() { Rows.Init(0,5); }
    void NextSpin()
    {
        Rows.Init(0,5);
        Converted.Reset();
        Bypass=Streak=Linked=Reversed=GeneratorMoves=0;
        bReverse=false;
        Auxiliary=-1;
        TempEnhancements.Reset();
        Spent.Reset();
    }
    static int32 Units(FName Id,int32 Level);
};
