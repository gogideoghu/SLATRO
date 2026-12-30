#include "SlatroGameSubsystem.h"

namespace
{
    using B13=ESlatroBossGimmick;
    // Each new spin adds a rule. After all eleven, the per-spin bonus keeps growing.
    constexpr B13 OverdriveRuleSequence[]={B13::Magnet,B13::Clock,B13::Mirror,B13::Chameleon,B13::Switch,
        B13::Mutator,B13::Echo,B13::Clutch,B13::Generator,B13::Furnace,B13::Resonance};
    const TCHAR* const OverdriveRuleLabels[]={TEXT("자석"),TEXT("시계"),TEXT("역순"),TEXT("표적"),TEXT("행 전환"),
        TEXT("변이"),TEXT("메아리"),TEXT("클러치"),TEXT("발전"),TEXT("용광로"),TEXT("공명")};
    static_assert(UE_ARRAY_COUNT(OverdriveRuleSequence)==UE_ARRAY_COUNT(OverdriveRuleLabels));
    int32 Unlock(B13 Kind)
    {
        for (int32 I=0;I<int32(UE_ARRAY_COUNT(OverdriveRuleSequence));++I) if (OverdriveRuleSequence[I]==Kind) return I+1;
        return MAX_int32;
    }
}

bool USlatroGameSubsystem::Rule(B13 Kind) const
{
    return Boss==Kind || (Boss==B13::Overdrive && Circuit.Turn>=Unlock(Kind));
}

FName USlatroGameSubsystem::BossIcon(B13 Kind) const
{
    if (Kind<B13::Magnet) return NAME_None;
    return FName(*(TEXT("T_Boss_")+BossRow(Kind).BossGimmickId.ToLower()+TEXT("_512")));
}

double USlatroGameSubsystem::EncounterTarget(int32 Stage,int32 Blind,B13 Kind,int32 Turn) const
{
    const double Base=ComputeTargetScore(Stage,Blind);
    if (Blind!=2) return Base;
    double Percent=100.;
    if (Kind==B13::Generator) Percent+=15.;
    if (Kind==B13::Resonance) Percent+=20.;
    if (Kind==B13::Furnace) Percent+=10.*FMath::Max(0,Turn-1);
    if (Kind==B13::Overdrive) Percent+=10.*FMath::Max(0,Turn-Unlock(B13::Furnace));
    if (Percent==100.) return Base;
    const double Limit=TNumericLimits<double>::Max();
    if (Base>Limit/(Percent/100.)) return Limit;
    return Base>Limit/Percent?Base*(Percent/100.):Base*Percent/100.;
}

bool USlatroGameSubsystem::TimedLink(int32 Link) const
{
    return Link>=0 && Circuit.Link==Link && Rule(B13::Clutch);
}

bool USlatroGameSubsystem::ReverseRead() const
{
    return Drive.bReverse!=Rule(B13::Mirror);
}

void USlatroGameSubsystem::BeginBossSpin()
{
    if (Boss<B13::Magnet) return;
    ++Circuit.Turn;
    Circuit.bManualRow=false;
    Circuit.EchoReel=Circuit.EchoAt=INDEX_NONE;
    Circuit.EchoSymbol=NAME_None;
    if (Rule(B13::Furnace) && Circuit.Turn>1)
        TargetScore=EncounterTarget(Ante,2,Boss,Circuit.Turn);
    if (Rule(B13::Chameleon))
    {
        static const FName Targets[]={"cherry","diamond","bell","seven","clover","lemon","crown"};
        Circuit.Mark=Targets[(Circuit.Turn-1)%UE_ARRAY_COUNT(Targets)];
    }
}

void USlatroGameSubsystem::FinishBossStops()
{
    if (Rule(B13::Clock) && !(HeldThisSpin & (1<<2))) ReelIndices[2]=(ReelIndices[2]+1)%ReelStrips[2].Num();
    if (!Rule(B13::Echo)) return;
    const int32 Reel=Circuit.PendingEcho;
    if (Drive.Previous.IsValidIndex(Reel) && !(HeldThisSpin & (1<<Reel)))
    {
        Circuit.EchoReel=Reel;
        Circuit.EchoAt=ReelIndices[Reel];
        Circuit.EchoSymbol=Drive.Previous[Reel].SymbolId;
    }
}

FReelCell USlatroGameSubsystem::BossFace(int32 Reel,int32 At,FReelCell Face) const
{
    // Read-time overlays on physical cells. Player copies and WILD picks have final say.
    if (Rule(B13::Mutator) && Face.SymbolId=="cherry") Face.SymbolId="seven";
    if (Reel==Circuit.EchoReel && At==Circuit.EchoAt && Rule(B13::Echo)) Face.SymbolId=Circuit.EchoSymbol;
    return Face;
}

FString USlatroGameSubsystem::RuleHint() const
{
    if (Boss<B13::Magnet || !Circuit.Turn) return BossText;
    const bool Next=Phase==ESlatroGamePhase::Ready;
    const int32 SpinNumber=Circuit.Turn+int32(Next);
    if (Boss==B13::Overdrive)
    {
        const int32 N=FMath::Min(SpinNumber,int32(UE_ARRAY_COUNT(OverdriveRuleSequence)));
        return FString::Printf(TEXT("%s%d개 누적 · %s · 주 배수 +%lld"),Next?TEXT("다음 "):TEXT(""),N,
            OverdriveRuleLabels[N-1],int64(SpinNumber)*2);
    }
    if (Boss==B13::Switch && Next)
    {
        const TCHAR* Rows[]={TEXT("중앙"),TEXT("상단"),TEXT("하단")};
        return FString(TEXT("다음 정산 행 · "))+Rows[(SpinNumber-1)%3]+TEXT(" · 센서로 변경 가능");
    }
    if (Boss==B13::Chameleon && !Circuit.Mark.IsNone() && !Next)
        return Symbol(Circuit.Mark).DisplayName+TEXT(" 득점 릴당 배수 +6 · 다음 스핀에 교체");
    if (Boss==B13::Mirror) return ReverseRead()?TEXT("오른쪽 → 왼쪽 · 5번 릴부터 정산"):TEXT("역방향 프로세서 · 왼쪽부터 정산");
    if (Boss==B13::Clutch) return FString::Printf(TEXT("%s%d·%d번 릴 %s · 매 스핀 교대"),
        Next?TEXT("다음 "):TEXT(""),Circuit.Link+1,Circuit.Link+2,SpinNumber%2?TEXT("연결"):TEXT("차단"));
    if (Boss==B13::Furnace && Next)
        return FString::Printf(TEXT("다음 목표 +%lld%% · 정산마다 열 +10 · 배수 +3"),int64(Circuit.Turn)*10);
    if (Boss==B13::Resonance && !LastHandId.IsNone())
        return Combo(LastHandId).DisplayName+TEXT(" 반복 시 주 배수 ×1.6");
    if (Boss==B13::Echo && !Next && Circuit.EchoReel>=0)
        return FString::Printf(TEXT("%d번 릴 · %s 복원 · 너지로 이동 가능"),Circuit.EchoReel+1,*Symbol(Circuit.EchoSymbol).DisplayName);
    return BossText;
}
