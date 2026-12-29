#pragma once

#include "CoreMinimal.h"
#include "SlatroEnergy.generated.h"

// A run balance, never an input requirement. Flow totals cover the current
// spin and are saved so a cold resume can show the same instrument readings.
USTRUCT()
struct SLATRO_API FSlatroEnergy
{
    GENERATED_BODY()

    UPROPERTY(SaveGame) int64 Power=0;
    UPROPERTY(SaveGame) int64 Heat=0;
    UPROPERTY(SaveGame) int64 Produced=0;
    UPROPERTY(SaveGame) int64 Spent=0;
    UPROPERTY(SaveGame) int64 Heated=0;
    UPROPERTY(SaveGame) int64 Cooled=0;
    UPROPERTY(SaveGame) TSet<FName> Paused;

    // Read-only settlement snapshot. Neither playback nor auxiliary lines
    // can repeat a transfer or charge for another spin.
    int64 Input=0,Peak=0;
    int32 BonusSpins=0,BonusNudges=0;
    TMap<int32,int64> Paid;
    double ChangedAt=-1.;
    uint64 LastRoot=0;

    static bool Owns(FName Id);
    static bool Switchable(FName Id);
    static int32 Units(FName Id,int32 Level);
    static int64 Keep(int64 Amount,int32 Percent)
    {
        return (Amount/100)*Percent+(Amount%100)*Percent/100;
    }
    static int32 Retention(int32 Level) {return 45+5*FMath::Clamp(Level,1,10);}
    bool Valid() const;
    void ResetFlow();
};
