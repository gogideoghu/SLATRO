#include "SlatroGears.h"
#include "SlatroGameSubsystem.h"

namespace
{
    using GearKind=ESlatroGear;
    const FSlatroGearSpec Specs[]={
        {TEXT("빈 연결점"),TEXT("빈 칸"),TEXT("이 지점에서 너지 연동이 멈춥니다."),0,0},
        {TEXT("동기화 기어"),TEXT("동기"),TEXT("같은 방향으로 한 칸 움직입니다."),0,24},
        {TEXT("역회전 기어"),TEXT("역회전"),TEXT("반대 방향으로 한 칸 움직입니다."),0,24},
        {TEXT("가속 기어"),TEXT("가속"),TEXT("다음 릴만 같은 방향으로 두 칸 움직입니다."),1,14},
        {TEXT("감속 기어"),TEXT("감속"),TEXT("양쪽의 너지를 합쳐 두 번에 한 번씩 움직입니다. 방향은 두 번째 너지를 따릅니다."),1,14},
        {TEXT("클러치 기어"),TEXT("클러치"),TEXT("스핀마다 풀립니다. 멈춘 뒤 연결하면 한 칸 동기화합니다."),2,7},
        {TEXT("복제 기어"),TEXT("복제"),TEXT("왼쪽 릴의 정지 위치를 오른쪽 릴에 복제합니다. 너지는 양쪽으로 전달됩니다."),2,7},
        {TEXT("발전 기어"),TEXT("발전"),TEXT("다음 릴을 같은 방향으로 한 칸 움직일 때마다 전력 1을 만듭니다."),2,7},
        {TEXT("공진 기어"),TEXT("공진"),TEXT("한 칸씩 함께 움직입니다. 두 릴이 같은 심볼로 득점하면 오른쪽 심볼이 한 번 더 발동합니다."),3,3}
    };
    static_assert(UE_ARRAY_COUNT(Specs)==FSlatroGearTrain::Count+1);
}

const FSlatroGearSpec& FSlatroGearTrain::Spec(GearKind Kind)
{
    return Specs[int32(Kind)<=Count?int32(Kind):0];
}

int32 FSlatroGearTrain::Available(GearKind Kind) const
{
    if (Kind==GearKind::None || !Earned.IsValidIndex(int32(Kind))) return 0;
    int32 Left=Earned[int32(Kind)];
    for (const auto& Link:Links) Left-=Link.Kind==Kind;
    return Left;
}

bool FSlatroGearTrain::Installed() const
{
    return Links.ContainsByPredicate([](const auto& Link){return Link.Kind!=GearKind::None;});
}

void FSlatroGearTrain::Draw(int32 Seed)
{
    Leave();
    FRandomStream Local(Seed ^ 0x4a31b85d);
    TArray<GearKind> Pool;
    int32 Weight=0;
    for (int32 I=1; I<=Count; ++I)
        if (Earned[I]<4) { Pool.Add(GearKind(I)); Weight+=Specs[I].Weight; }
    while (!Pool.IsEmpty() && Offers.Num()<3)
    {
        int32 Pick=Local.RandRange(1,Weight);
        for (int32 I=0;I<Pool.Num();++I)
        {
            const int32 W=Spec(Pool[I]).Weight;
            if ((Pick-=W)>0) continue;
            Offers.Add(Pool[I]);
            Pool.RemoveAtSwap(I);
            Weight-=W;
            break;
        }
    }
}

bool FSlatroGearTrain::Valid(bool Event) const
{
    if (Links.Num()!=4 || Earned.Num()!=Count+1 || Earned[0]!=0 || Offers.Num()>3 ||
        (!Event && (!Offers.IsEmpty() || bClaimed)) || (bClaimed && Offers.IsEmpty())) return false;
    for (const auto& Link:Links)
        if (int32(Link.Kind)>Count || (Link.bHalf && Link.Kind!=GearKind::Reduce) ||
            (Link.bEngaged && Link.Kind!=GearKind::Clutch)) return false;
    for (int32 I=1;I<=Count;++I)
        if (Earned[I]<0 || Earned[I]>4 || Available(GearKind(I))<0) return false;
    for (int32 I=0;I<Offers.Num();++I)
        if (Offers[I]==GearKind::None || int32(Offers[I])>Count || Offers.IndexOfByKey(Offers[I])!=I ||
            (!bClaimed && Earned[int32(Offers[I])]>=4)) return false;
    return true;
}

int32 FSlatroGearTrain::MapStop(int32 From,int32 SourceSize,int32 TargetSize)
{
    return From*TargetSize/SourceSize;
}

bool USlatroGameSubsystem::ClaimGear(int32 Offer,int32 Link)
{
    if (bAtMenu || Busy() || Machine.IsDispatching() || Phase!=ESlatroGamePhase::Event || Gears.bClaimed ||
        !Gears.Offers.IsValidIndex(Offer) || !Gears.Links.IsValidIndex(Link)) return false;
    const GearKind Kind=Gears.Offers[Offer];
    auto& Target=Gears.Links[Link];
    if (Kind==GearKind::None || !Gears.Earned.IsValidIndex(int32(Kind)) ||
        Gears.Earned[int32(Kind)]>=4 || Target.Kind==Kind) return false;
    if (!bLegacyGear)
    {
        if (!ActiveEventStations.Contains("gear_forge") || ResolvedChoices.Contains("gear_forge")) return false;
        ResolvedChoices.Add("gear_forge");
    }
    ++Gears.Earned[int32(Kind)];
    Gears.bClaimed=true;
    const GearKind Old=Target.Kind;
    Target=FSlatroCoupling{};
    Target.Kind=Kind;
    FString Result=FString::Printf(TEXT("%d–%d번 릴  ·  %s 장착"),Link+1,Link+2,FSlatroGearTrain::Spec(Kind).Name);
    if (Old!=GearKind::None) Result+=FString::Printf(TEXT("  ·  %s 회수"),FSlatroGearTrain::Spec(Old).Name);
    return Tell(Result,true);
}

bool USlatroGameSubsystem::FitGear(int32 Link,GearKind Kind)
{
    if (bAtMenu || Busy() || Machine.IsDispatching() || !AtService(ESlatroGamePhase::Workshop) ||
        !Gears.Links.IsValidIndex(Link) || Gears.Links[Link].Kind==Kind ||
        (Kind!=GearKind::None && Gears.Available(Kind)<=0)) return false;
    Gears.Links[Link]=FSlatroCoupling{};
    Gears.Links[Link].Kind=Kind;
    return Tell(Kind==GearKind::None?TEXT("기어 해제  ·  다시 장착할 수 있습니다"):TEXT("기어 장착 완료"),true);
}

bool USlatroGameSubsystem::SwapGears(int32 A,int32 B)
{
    if (bAtMenu || Busy() || Machine.IsDispatching() || !AtService(ESlatroGamePhase::Workshop) ||
        A==B || !Gears.Links.IsValidIndex(A) || !Gears.Links.IsValidIndex(B) || Gears.Links[A].Kind==GearKind::None) return false;
    Gears.Links.Swap(A,B);
    return Tell(TEXT("기어 위치 변경 완료"),true);
}

bool USlatroGameSubsystem::BlockedLink(int32 Link) const
{
    return LockedForNudge(Link) || LockedForNudge(Link+1) ||
        (TimedLink(Link) && Circuit.Turn>0 && Circuit.Turn%2==0);
}

bool USlatroGameSubsystem::ToggleClutch(int32 Link)
{
    if (bAtMenu || Busy() || bLinking || Machine.IsDispatching() || Phase!=ESlatroGamePhase::Nudging ||
        !Gears.Links.IsValidIndex(Link) || TimedLink(Link) || BlockedLink(Link) || Gears.Links[Link].Kind!=GearKind::Clutch) return false;
    auto& L=Gears.Links[Link];
    L.bEngaged=!L.bEngaged;
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}

void USlatroGameSubsystem::CopyGearStops()
{
    CopiedStops=0;
    for (int32 I=0;I<4;++I)
    {
        auto& Link=Gears.Links[I];
        Link.bEngaged=false;
        if (Link.Kind!=GearKind::Replica || BlockedLink(I) || (HeldThisSpin & (1<<(I+1)))) continue;
        ReelIndices[I+1]=FSlatroGearTrain::MapStop(ReelIndices[I],ReelStrips[I].Num(),ReelStrips[I+1].Num());
        CopiedStops|=1<<(I+1);
    }
}

bool USlatroGameSubsystem::NudgeReel(int32 Reel,int32 Direction)
{
    if (!CanNudge(Reel) || (Direction!=1 && Direction!=-1) || FPlatformTime::Seconds()<NextNudge) return false;
    TGuardValue<bool> Lock(bLinking,true);
    using Hook=ESlatroHook;
    using Cause=ESlatroCause;
    if (!FreeNudge()) --NudgesLeft;
    ++UsedNudges;
    ++NudgesThisSpin;
    if (Drive.LastDirection==Direction) ++Drive.Streak;
    Drive.LastDirection=Direction;
    NextNudge=FPlatformTime::Seconds()+.175/Speed;
    MovedMask=0;
    for (int32& Step:NudgeSteps) Step=0;
    // Plan outwards from the input. Reserve every destination before invoking
    // subscribers so a nested move cannot consume a pending destination twice.
    TArray<FSlatroMachineEvent,TInlineAllocator<5>> Moves;
    uint8 Links=0,Generators=0;
    auto Move=[&](int32 R,int32 Steps,int32 Source,int32 Link)
    {
        FSlatroMachineEvent E(Hook::ReelMoved,Link<0?Cause::Nudge:Cause::Gear);
        E.Reel=R;
        E.Direction=Steps;
        E.From=ReelIndices[R];
        E.Before=Cell(R);
        E.SourceReel=Source;
        E.Link=Link;
        if (Link>=0)
        {
            E.Gear=Gears.Links[Link].Kind;
            Links|=1<<Link;
            if (E.Gear==GearKind::Generator) Generators|=1<<Link;
        }
        Drive.TempEnhancements.Remove(R);
        Copies.Remove(R);
        const int32 Size=ReelStrips[R].Num();
        E.To=ReelIndices[R]=(E.From+Steps+Size)%Size;
        E.After=Cell(R);
        NudgeSteps[R]=Steps;
        MovedMask|=1<<R;
        Moves.Add(E);
    };
    // Reserve the remote pole before traversing physical couplings. A magnetic
    // jump is not an installed gear and cannot produce a second link payment.
    int32 Pole=INDEX_NONE, PoleSign=0;
    auto Couple=[&](int32 Source,int32 Sign)
    {
        if (!Rule(ESlatroBossGimmick::Magnet) || (Source!=1 && Source!=3) || (MovedMask & (1<<(4-Source)))) return;
        Pole=4-Source;
        PoleSign=Sign;
        Move(Pole,Sign,Source,INDEX_NONE);
        Moves.Last().Detail="magnet";
    };
    Move(Reel,Direction,INDEX_NONE,INDEX_NONE);
    Couple(Reel,Direction);
    uint8 Attempted=0;
    auto Walk=[&](int32 From,int32 Side,int32 Sign)
    {
        for (int32 R=From+Side;ReelIndices.IsValidIndex(R);R+=Side)
        {
            const int32 Source=R-Side, Link=FMath::Min(Source,R);
            auto& L=Gears.Links[Link];
            if (!LinkActive(Link) || (MovedMask & (1<<R)) || (Attempted & (1<<Link))) break;
            Attempted|=1<<Link;
            if (L.Kind==GearKind::Reduce)
            {
                L.bHalf=!L.bHalf;
                if (L.bHalf) break;
            }
            if (L.Kind==GearKind::Reverse) Sign=-Sign;
            int32 Steps=L.Kind==GearKind::Accelerate?Sign*2:Sign;
            if (L.Kind==GearKind::Replica)
            {
                const int32 Size=ReelStrips[R].Num();
                const int32 Target=FSlatroGearTrain::MapStop(ReelIndices[Source],ReelStrips[Source].Num(),Size);
                Steps=Target-ReelIndices[R];
                if (!Steps) break;
                if (Sign*Steps<0) Steps+=Sign*Size;
            }
            Move(R,Steps,Source,Link);
            Couple(R,Sign);
        }
    };
    for (int32 Side:{-1,1}) Walk(Reel,Side,Direction);
    if (Pole!=INDEX_NONE) for (int32 Side:{-1,1}) Walk(Pole,Side,PoleSign);

    FSlatroMachineEvent Input=Moves[0];
    Input.Hook=Hook::NudgeUsed;
    Input.Parent=Machine.State.SpinId;
    Input.LinkedMask=Links;
    Input.GeneratorMask=Generators;
    const uint64 Root=Machine.Dispatch(*this,Input);
    uint64 Stops[5]={};
    for (auto& E:Moves)
    {
        E.Root=Root;
        E.Parent=E.SourceReel>=0?Stops[E.SourceReel]:Root;
        if (E.Link>=0)
        {
            E.Hook=Hook::GearLinked;
            E.Parent=Machine.Dispatch(*this,E);
            E.Hook=Hook::ReelMoved;
        }
        Stops[E.Reel]=Machine.Dispatch(*this,E);
        CommitCell(E.Cause,E.Reel,E.To,E.Before,E.After,Stops[E.Reel],NAME_None,Root);
    }
    ShowPreview();
    OnNudge.Broadcast(Reel,Direction);
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}
