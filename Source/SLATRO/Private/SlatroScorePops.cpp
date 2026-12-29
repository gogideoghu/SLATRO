#include "SlatroScorePops.h"
#include "SlatroGameSubsystem.h"

void FSlatroScorePops::Reset()
{
    Live.Reset();
    LastCursor=0;
    bFinished=false;
}

void FSlatroScorePops::Expire(float Now)
{
    if (Live.Num()) Live.RemoveAll([Now](const FPop& P){return Now-P.Born>=P.Duration;});
}

FSlatroScorePops::FPop::FPose FSlatroScorePops::FPop::Pose(float Now) const
{
    const float T=FMath::Clamp((Now-Born)/Duration,0.f,1.f);
    const float Fade=1.f-FMath::SmoothStep(.48f,1.f,T);
    if (bStill) return {1.f,.84f*Fade,0.f};
    const float Attack=FMath::SmoothStep(0.f,.17f,T);
    const float Settle=FMath::SmoothStep(.17f,.46f,T);
    const float Scale=FMath::Lerp(.76f,FMath::Lerp(1.09f,PeakScale,Strength),Attack)-.14f*Settle;
    return {Scale,FMath::Lerp(.78f,MaxOpacity,Strength)*Fade,
        Rise*(.58f+.42f*Strength)*T*(2.f-T)};
}

void FSlatroScorePops::Emit(EKind Kind,double Amount,int32 Reel,int32 Row,int32 Card,float Now,float Speed,bool Reduced)
{
    if (!FMath::IsFinite(Amount) || Amount>=Cutoff || Amount<.00005 ||
        (Kind==EKind::Multiply && Amount<1.00005)) return;
    // Replace a repeated hit at the same origin instead of drawing over it.
    Live.RemoveAll([&](const FPop& P)
    {
        if (Reel>=0) return P.Reel==Reel && P.Row==Row;
        if (Card>=0) return P.Card==Card;
        return P.Reel<0 && P.Card<0 && (P.Kind==EKind::Chips)==(Kind==EKind::Chips);
    });
    if (Live.Num()==Capacity) Live.RemoveAt(0,1,EAllowShrinking::No);
    // A factor of two is already significant. Scale the four units independently.
    const double Reference=Kind==EKind::Score?100000.:Kind==EKind::Chips?500.:Kind==EKind::Add?50.:10.;
    const float Strength=float(FMath::Min(1.,FMath::Loge(1.+Amount)/FMath::Loge(1.+Reference)));
    const float Duration=Lifetime/FMath::Sqrt(FMath::Clamp(Speed,1.f,4.f));
    Live.Add(FPop{Kind,Amount,Reel,Row,Card,Now,Duration,Strength,Reduced});
}

void FSlatroScorePops::Step(const USlatroGameSubsystem& G,const FScoringStep& S,float Now,bool Reduced)
{
    if (bFinished || G.bOverloading || G.FastJokers || G.Cursor<=LastCursor ||
        G.Phase!=ESlatroGamePhase::Scoring || !G.Queue.IsValidIndex(G.Cursor-1)) return;
    LastCursor=G.Cursor;
    if (G.Cursor==1) return; // The hand base is already shown in the preview.
    const auto& Before=G.Queue[G.Cursor-2];
    const double Chips=S.bRebase?0.:S.Chips-Before.Chips;
    const bool Factor=S.AppliedFactor>1.;
    const double Mult=Factor?S.AppliedFactor:S.bRebase?0.:S.Mult-Before.Mult;
    const bool Boosted=S.bRebase || S.Mult>Before.Mult;
    // A paired change has two origins. Prefer the reel for chips and the
    // cartridge for the modifier, falling back to the respective score panel.
    if (Chips>0.)
        Emit(EKind::Chips,Chips,S.Reel,S.Row,S.Reel<0 && !Boosted?S.JokerIndex:-1,Now,G.Speed,Reduced);
    if (Boosted && Mult>0.)
        Emit(Factor?EKind::Multiply:EKind::Add,Mult,S.JokerIndex<0 && Chips<=0.?S.Reel:-1,
            S.Row,S.JokerIndex,Now,G.Speed,Reduced);
}

void FSlatroScorePops::Finish(const USlatroGameSubsystem& G,float Now,bool Reduced)
{
    if (bFinished || G.Phase!=ESlatroGamePhase::Scoring) return;
    bFinished=true;
    Live.Reset();
    if (!G.FastJokers) Emit(EKind::Score,G.LastGain,-1,0,-1,Now,G.Speed,Reduced);
}
