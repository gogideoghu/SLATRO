#pragma once
#include "CoreMinimal.h"

// Construction drawing in cm. (0,0,0) is the centre of the front sill.
// X increases into the case. The off-centre lens leaves space for the crank.
namespace SlatroCabinet
{
    constexpr float Lens=168, Unit=Lens/1920, Height=88, Depth=52;
    constexpr float Pitch=224, CentreV=634, Aperture=1120*437.f/1260;
    constexpr float Left=584, Top=CentreV-Aperture/2;
    constexpr float Hub=1810, Travel=155, Arm=24, DrumX=26;
    constexpr float Apothem=Aperture*Unit/(2.f*1.03527618f*.70710678f);
    constexpr float CellHeight=Apothem*.535898385f;
    constexpr float KeyTop=397, KeyBottom=871;
    constexpr float Reel(int32 I) { return Left+Pitch*(I+.5f); }
    inline FVector At(double U,double V,double X=0) { return FVector(X,(U-891)*Unit,(530-V)*Unit+Height*.5); }
    // Local camera only covers the inset track. Dimensions in HUD units.
    constexpr float TrackW=82, TrackH=420;
    inline float Stroke(float T,bool Reduced)
    {
        const float Pull=FMath::SmoothStep(0.f,.34f,T)-FMath::SmoothStep(.51f,Reduced?1.f:.85f,T);
        const float Seat=FMath::SmoothStep(.85f,1.f,T);
        return Reduced?.11f*Pull:Pull+.11f*Seat*(1.f-Seat);
    }
    inline FRotator Crank(float Pull)
    {
        return FRotator(90-FMath::RadiansToDegrees(FMath::Asin((1-2*Pull)*Travel*Unit/Arm)),0,0);
    }
    inline FVector PlateScale() { return FVector((CellHeight+.035)/100.,(Pitch-4)*Unit/100.,1); }
}
