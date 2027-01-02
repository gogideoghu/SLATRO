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
    // The workshop wall stays on world X. The instrument fascia instead uses
    // optical depth, in cm from the drawing plane. All points at one depth
    // project at the same scale, including the corners of a wide key.
    inline FVector Fascia(double U,double V,double OpticalDepth)
    {
        return Eye+Ray(U,V)*(Distance+OpticalDepth);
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
    // Local X of the surface carrying the legend (see BakeSlatroBench).
    // The cap can move towards the lens without pulling the type off centre.
    inline double LegendX(EPart Type)
    {
        switch(Type)
        {
        case EPart::Glass: return -.14;
        case EPart::Paddle: return -.94;
        case EPart::Cartridge: return -.51;
        case EPart::Dock: return -.21;
        case EPart::Dial: return -.37;
        case EPart::Node: return -.51;
        case EPart::Roll: return -1.44;
        default: return 0.;
        }
    }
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
