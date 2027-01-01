#pragma once
#include "CoreMinimal.h"

// Fixed inspection camera. Centimetres with +X into the housing. The station
// shares a drawing with Slate. The extra field around it shows the workbench.
namespace SlatroBench
{
    constexpr float Cm=.0875f, Width=2368, Height=1332;
    constexpr double Distance=408.;
    inline const FRotator View(-17,-19,0);
    inline const FVector Right=View.RotateVector(FVector::RightVector);
    inline const FVector Up=View.RotateVector(FVector::UpVector);
    inline const FVector Forward=View.Vector();

    inline const FVector Eye=-Distance*Forward;
    // Ray whose dot product with Forward is one. The screen is calibrated at
    // the cabinet datum, not at the handles or at a fixed view-space depth.
    inline FVector Ray(double U,double V)
    {
        return Forward+(Right*(U-960.)+Up*(540.-V))*(Cm/Distance);
    }
    inline FVector At(double U,double V,double X=0.)
    {
        const FVector Sight=Ray(U,V);
        return Eye+Sight*((X-Eye.X)/Sight.X);
    }
    inline double ScaleAt(FVector P) { return ((P-Eye)|Forward)/Distance; }
    inline FVector2D Drawing(FVector P)
    {
        const double Scale=Cm*ScaleAt(P);
        return {960+(P|Right)/Scale,540-(P|Up)/Scale};
    }
    // Inclined lower keyboard. The forward lip reaches 16 cm beyond the gate.
    inline double Ramp(double V)
    {
        return -2.-14.*FMath::Clamp((V-832.)/183.,0.,1.);
    }
    enum class EPart : uint8 { Case, Glass, Key, Dock, Cartridge, Gear, Gauge, Monitor, Console, Dial, Paddle, Socket, Node, Roll, Count };
    struct FPart
    {
        EPart Type;
        float X,Y,W,H,Setback,Roll;
        uint32 Color;
        bool operator==(const FPart&) const = default;
    };
    enum class EStation : uint8 { Idle, Play, Console, Terminal, Toolboard };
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
