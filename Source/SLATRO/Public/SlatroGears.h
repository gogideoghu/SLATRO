#pragma once

#include "CoreMinimal.h"
#include "SlatroGears.generated.h"

UENUM()
enum class ESlatroGear : uint8
{
    None, Sync, Reverse, Accelerate, Reduce, Clutch, Replica, Generator, Resonance
};

struct FSlatroGearSpec
{
    const TCHAR* Name;
    const TCHAR* Label;
    const TCHAR* Rule;
    int32 Tier;
    int32 Weight;
};

USTRUCT()
struct SLATRO_API FSlatroCoupling
{
    GENERATED_BODY()

    UPROPERTY(SaveGame) ESlatroGear Kind=ESlatroGear::None;
    UPROPERTY(SaveGame) bool bEngaged=false;
    UPROPERTY(SaveGame) bool bHalf=false;

    bool Transmits() const
    {
        return Kind!=ESlatroGear::None && (Kind!=ESlatroGear::Clutch || bEngaged);
    }
};

// Exactly four physical mounts. Earned counts include installed gears.
// Dismounting returns one use of that type to the workshop.
USTRUCT()
struct SLATRO_API FSlatroGearTrain
{
    GENERATED_BODY()

    static constexpr int32 Count=8;
    UPROPERTY(SaveGame) TArray<FSlatroCoupling> Links;
    UPROPERTY(SaveGame) TArray<int32> Earned;
    UPROPERTY(SaveGame) TArray<ESlatroGear> Offers;
    UPROPERTY(SaveGame) bool bClaimed=false;

    FSlatroGearTrain() { Links.SetNum(4); Earned.Init(0,Count+1); }
    static const FSlatroGearSpec& Spec(ESlatroGear Kind);
    int32 Available(ESlatroGear Kind) const;
    void Draw(int32 Seed);
    void Leave() { Offers.Reset(); bClaimed=false; }
    bool Valid(bool Event) const;
    bool Installed() const;
    static int32 MapStop(int32 From,int32 SourceSize,int32 TargetSize);
};
