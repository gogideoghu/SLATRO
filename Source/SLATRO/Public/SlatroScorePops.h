#pragma once

#include "CoreMinimal.h"

struct FScoringStep;
class USlatroGameSubsystem;

// One transient feed per HUD. Neither playback nor rendering owns gameplay state.
struct FSlatroScorePops
{
    enum class EKind : uint8 { Chips, Add, Multiply, Score };
    static constexpr int32 Capacity=4;
    static constexpr double Cutoff=1'000'000.;
    static constexpr float Lifetime=.52f;
    static constexpr float PeakScale=1.36f;
    static constexpr float MaxOpacity=.94f;
    static constexpr float Rise=52.f;

    struct FPop
    {
        EKind Kind;
        double Amount;
        int32 Reel,Row,Card;
        float Born,Duration,Strength;
        bool bStill;
        struct FPose { float Scale,Alpha,Lift; };
        SLATRO_API FPose Pose(float Now) const;
    };

    TArray<FPop,TInlineAllocator<Capacity>> Live;
    SLATRO_API void Reset();
    SLATRO_API void Expire(float Now);
    SLATRO_API void Step(const USlatroGameSubsystem& Game,const FScoringStep& Step,float Now,bool Reduced);
    SLATRO_API void Finish(const USlatroGameSubsystem& Game,float Now,bool Reduced);

private:
    int32 LastCursor=0;
    bool bFinished=false;
    void Emit(EKind Kind,double Amount,int32 Reel,int32 Row,int32 Card,float Now,float Speed,bool Reduced);
};
