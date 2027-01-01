#pragma once
#include "CoreMinimal.h"

// Fixed inspection camera. Centimetres with +X into the housing. The station
// shares a drawing with Slate. The extra field around it shows the workbench.
namespace SlatroBench
{
    constexpr float Cm=.0875f, Width=2368, Height=1332;
    inline const FRotator View(-14,-17,0);
    inline const FVector Right=View.RotateVector(FVector::RightVector);
    inline const FVector Up=View.RotateVector(FVector::UpVector);
    inline const FVector Forward=View.Vector();

    inline FVector At(double U,double V,double Setback=0.)
    {
        const FVector Offset=Right*((U-960.)*Cm)+Up*((540.-V)*Cm);
        return Offset+Forward*((Setback-Offset.X)/Forward.X);
    }
    inline FVector2D Drawing(FVector P)
    {
        return {960+(P|Right)/Cm,540-(P|Up)/Cm};
    }
    enum class EPart : uint8 { Case, Glass, Key, Dock, Cartridge, Gear, Gauge, Monitor, Count };
    struct FPart
    {
        EPart Type;
        float X,Y,W,H,Setback,Roll;
        uint32 Color;
        bool operator==(const FPart&) const = default;
    };
    enum class EStation : uint8 { Idle, Play, Console, Terminal };
    struct FPlan
    {
        EStation Station=EStation::Idle;
        TArray<FPart,TInlineAllocator<64>> Parts;
        void Add(EPart Kind,float X,float Y,float W,float H,float Setback,uint32 Color=0xffffff,float Roll=0)
        {
            Parts.Add({Kind,X,Y,W,H,Setback,Roll,Color});
        }
    };
}
