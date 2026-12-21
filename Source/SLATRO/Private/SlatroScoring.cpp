#include "SlatroGameSubsystem.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
    constexpr double Limit=TNumericLimits<double>::Max();

    double Product(double A,double B)
    {
        if(!(A>0.) || !(B>0.)) return 0.;
        if(B>1. && A>=Limit/B) return Limit;
        return A*B;
    }

    double Total(double Chips,double Mult)
    {
        const double Score=Product(Chips,Mult);
        return Score>=4503599627370496.?Score:FMath::RoundToDouble(Score);
    }

    double DecimalRound(double Value,double Scale)
    {
        return Value>=4503599627370496./Scale?Value:FMath::RoundToDouble(Value*Scale)/Scale;
    }
}

FName USlatroGameSubsystem::EvaluatePayline() const
{
    TMap<FName,int32> Counts;
    TSet<FString> Colors;
    int Highest=0, Pairs=0;
    for (int r=0;r<5;++r)
    {
        FName Id=Cell(r).SymbolId;
        Highest=FMath::Max(Highest,++Counts.FindOrAdd(Id));
        Colors.Add(Symbol(Id).ColorGroup);
    }
    for (const auto& Item: Counts) Pairs+=Item.Value==2;
    if (Highest==5) return "jackpot";
    if (Highest==4) return "four";
    if (Highest==3 && Pairs) return "fullhouse";
    if (Colors.Num()==1) return "flush";
    if (Highest==3) return "triple";
    if (Pairs==2) return "twopair";
    if (Pairs==1) return "pair";
    return "high";
}

double USlatroGameSubsystem::GetEffectiveLevel(int32 Level)
{
    if(Level<=1) return 1.;
    if(Level==2) return 2.35;
    if(Level==3) return 3.55;
    if(Level==4) return 4.45;
    return 4.45+.95*FMath::Sqrt(double(Level-4));
}

FString USlatroGameSubsystem::Describe(FName Id,int32 Level) const
{
    const auto& D=Joker(Id);
    const double L=D.bIsBlueprint || D.bRetriggerAll || D.RetriggerReel>=0 ? double(Level):EffectiveLevel(Level);
    auto Value=[](double X){return FString::SanitizeFloat(DecimalRound(X,100.),0);};
    FString Desc=D.DescPattern;
    const double Base=Id=="last_stand"?D.Extra:Id=="all_in_jackpot"?2.:1.;
    Desc.ReplaceInline(TEXT("{v}"),*Value(D.Value*L));
    Desc.ReplaceInline(TEXT("{e}"),*Value(D.Extra*L));
    Desc.ReplaceInline(TEXT("{x}"),*Value(Base+D.Value*L));
    return Desc;
}

bool USlatroGameSubsystem::ScoresReel(int32 Reel) const
{
    if(Hand.IsNone()) return false;
    if(Hand=="jackpot" || Hand=="fullhouse" || Hand=="flush") return true;
    const FName Id=Cell(Reel).SymbolId;
    int32 Count=0;
    for(int32 i=0;i<5;++i)
    {
        const FName Other=Cell(i).SymbolId;
        if(Hand=="high" && Symbol(Other).BaseChips>Symbol(Id).BaseChips) return false;
        Count+=Other==Id;
    }
    return Hand=="high" || Count>=(Hand=="four"?4:Hand=="triple"?3:2);
}

void USlatroGameSubsystem::ShowPreview()
{
    Hand=EvaluatePayline();
    const auto& C=Combo(Hand);
    const int L=ComboLevels.FindRef(Hand)-1;
    Display=FScoringStep();
    Display.Chips=C.BaseChips+double(C.AddChipsPerLevel)*L+ExtraChips;
    Display.Mult=C.BaseMult+double(C.AddMultPerLevel)*L+ExtraMult;
    Display.Caption=C.DisplayName;
    Display.Money=Gold;
}

struct FSlatroScoreContext
{
    FReelCell CenterLine[5];
    int32 Distinct=0, Enhanced=0, Fused=0, Cursed=0;
    TSet<const FJokerAbilityInstance*> Grown;
};

void USlatroGameSubsystem::ExecuteJokerAbility(FJokerAbilityInstance& A,const FSlatroJokerRow& D,
    const FReelCell* Face,FSlatroScoreContext& C,FScoringStep& S) const
{
    const FName Id=A.JokerId;
    const double L=EffectiveLevel(A.Level);
    const double V=D.Value*L;
    auto Round=[](double X){return DecimalRound(X,100.);};
    if (Face)
    {
        const FName Sym=Face->SymbolId;
        const FName Enh=Face->EnhancementId;
        if (Id=="cherry_pop" && Sym=="cherry") S.Mult+=V;
        else if (Id=="golden_bell" && (Sym=="bell" || Sym=="lemon")) S.Chips+=V;
        else if (Id=="lucky_seven" && Sym=="seven") S.Mult=Product(S.Mult,Round(1.0+V));
        else if (Id=="diamond_cut" && Sym=="diamond") { S.Chips+=V; S.Money+=int32(D.Extra); }
        else if (Id=="clover_luck" && Sym=="clover") { S.Chips+=V; S.Mult+=D.Extra*L; }
        else if (Id=="midas_touch" && Enh=="gold") { S.Mult=Product(S.Mult,Round(1.0+V)); S.Money+=int32(D.Extra); }
        else if (Id=="glass_alchemist" && Enh=="glass") S.Mult=Product(S.Mult,Round(1.0+V));
        else if (Id=="crown_tax" && Sym=="crown") { S.Chips+=V; S.Money+=int32(D.Extra); }
        else if (Id=="lemon_battery" && Sym=="lemon") S.Mult+=V;
        else if (Id=="foil_smith" && (Enh=="foil" || Enh=="mult")) { S.Chips+=V; S.Mult+=D.Extra*L; }
        return;
    }

    if (Id=="classic") S.Mult+=V;
    else if (Id=="nudge_master") S.Mult+=V*UsedNudges;
    else if (Id=="miser") S.Chips+=V*NudgesLeft;
    else if (Id=="last_stand" && SpinsLeft==0) S.Mult=Product(S.Mult,Round(D.Extra+V));
    else if (Id=="pair_boost" && (Hand=="pair" || Hand=="twopair")) S.Mult+=V;
    else if (Id=="triple_crown")
    {
        const int32 Rank=ComboOrder.IndexOfByKey(Hand);
        if (Rank!=INDEX_NONE && Rank<=ComboOrder.IndexOfByKey(FName("triple"))) S.Mult=Product(S.Mult,Round(1.0+V));
    }
    else if (Id=="golden_touch") S.Chips+=V*Gold;
    else if (Id=="rainbow" && C.Distinct>=D.Extra) S.Mult+=V;
    else if (Id=="high_roller") S.Mult=Product(S.Mult,Round(1.0+V));
    else if (Id=="spin_addict") S.Mult+=V*ScoredSpinsThisRound;
    else if (Id=="compound_wizard" || Id=="vampire_reel")
    {
        // A Blueprint replays the multiplier. Only the equipped ability owns growth.
        if (!C.Grown.Contains(&A))
        {
            A.StoredMult=Round(A.StoredMult+V*(Id=="vampire_reel"?C.Enhanced:1));
            C.Grown.Add(&A);
        }
        S.Mult=Product(S.Mult,A.StoredMult);
    }
    else if (Id=="neon_overdrive") S.Mult=Product(S.Mult,Round(FMath::Pow(1.0+V,double(ActiveBag.Num()))));
    else if (Id=="all_in_jackpot" && (Hand=="four" || Hand=="jackpot"))
    {
        S.Mult=Product(S.Mult,2.0+V);
        S.Money+=int32(D.Extra);
    }
    else if (Id=="symmetry_mirror" && C.CenterLine[0].SymbolId==C.CenterLine[4].SymbolId) S.Mult+=V;
    else if (Id=="stash_hoarder")
    {
        S.Chips+=V*StorageStash.Num();
        S.Mult+=D.Extra*L*StorageStash.Num();
    }
    else if (Id=="fusion_reactor" && C.Fused>0) S.Mult=Product(S.Mult,Round(1.0+V*C.Fused));
    else if (Id=="curse_eater" && C.Cursed>0) S.Mult=Product(S.Mult,Round(1.0+V*C.Cursed));
    else if (Id=="debt_collector" && Gold<=D.Extra) S.Mult=Product(S.Mult,Round(1.0+V));
    else if (Id=="flush_painter" && Hand=="flush") S.Mult=Product(S.Mult,Round(1.0+V));
    else if (Id=="edge_sniper") S.Chips+=V;
    else if (Id=="minimalist")
    {
        const int32 Empty=FMath::Max(0,MaxBagSlots-ActiveBag.Num());
        if (Empty>0) S.Mult=Product(S.Mult,Round(1.0+V*Empty));
    }
    else if (Id=="first_strike" && ScoredSpinsThisRound==1)
    {
        S.Chips+=V;
        S.Mult+=D.Extra*L;
    }
}

void USlatroGameSubsystem::ResetPlayback()
{
    Queue.Reset();
    Cursor=ShownJokers=FastJokers=0;
    bOverloading=false;
}

void USlatroGameSubsystem::BuildQueue()
{
    ResetPlayback();
    ShowPreview();
    ++ScoredSpinsThisRound;
    FScoringStep S=Display;
    auto Push=[&](const FString& Label, int Reel=-1, int Card=-1, bool Broken=false)
    {
        if(!FMath::IsFinite(S.Chips)) S.Chips=Limit;
        if(!FMath::IsFinite(S.Mult)) S.Mult=Limit;
        S.Caption=Label;
        S.Reel=Reel;
        S.JokerIndex=Card;
        S.bBroken=Broken;
        Queue.Add(S);
    };
    Push(Combo(Hand).DisplayName+FString::Printf(TEXT("  Lv.%d"),ComboLevels[Hand]));

    // Count actual cards and the five visible cells before breakage or retriggers.
    FSlatroScoreContext Context;
    TSet<FName> Unique;
    for (int32 r=0;r<5;r++)
    {
        const auto& Face=Context.CenterLine[r]=Cell(r);
        Unique.Add(Face.SymbolId);
        if (!Face.EnhancementId.IsNone()) ++Context.Enhanced;
    }
    Context.Distinct=Unique.Num();
    for (const auto& Card:ActiveBag)
    {
        if (Card.IsFused()) ++Context.Fused;
        if (Card.bIsCursed) ++Context.Cursed;
    }

    S.Money=FMath::Max(0,S.Money-Context.Cursed-(Boss==ESlatroBossGimmick::TaxMan?2:0));
    Queue[0].Money=S.Money;
    struct FTrigger
    {
        int32 Slot;
        bool Copied;
        FJokerAbilityInstance* Ability;
        const FSlatroJokerRow* Row;
    };
    TArray<FTrigger> SymbolTriggers,EndTriggers,Retriggers;
    // Copy the entire card to the right in its original ability order. A nested
    // Blueprint follows the next slot, so recursion always ends at the bag edge.
    // Guard the current path, never global visits. Separate copies must still fire.
    TSet<int32> CopyPath;
    TFunction<void(int32,int32)> Visit=[&](int32 Slot,int32 Source)
    {
        if (!ActiveBag.IsValidIndex(Source) || Source<Slot || Source-Slot>5 || CopyPath.Contains(Source)) return;
        CopyPath.Add(Source);
        for (auto& Ability:ActiveBag[Source].Abilities)
        {
            const auto& Row=Joker(Ability.JokerId);
            if (Row.bIsBlueprint)
            {
                if(ActiveBag.IsValidIndex(Source+1))
                    for (int32 i=0;i<FMath::Clamp(Ability.Level,1,10);++i) Visit(Slot,Source+1);
                continue;
            }
            const FTrigger Trigger{Slot,Slot!=Source,&Ability,&Row};
            if (Row.bRetriggerAll || Row.RetriggerReel>=0) Retriggers.Add(Trigger);
            else if (Row.Hooks==TEXT("onSymbol")) SymbolTriggers.Add(Trigger);
            else if (Row.Hooks==TEXT("onEnd")) EndTriggers.Add(Trigger);
        }
        CopyPath.Remove(Source);
    };
    for (int32 i=0;i<ActiveBag.Num();++i) Visit(i,i);

    auto Fire=[&](const FTrigger& T,int32 Reel,const FReelCell* Face)
    {
        const double OldChips=S.Chips,OldMult=S.Mult;
        const int32 OldMoney=S.Money;
        ExecuteJokerAbility(*T.Ability,*T.Row,Face,Context,S);
        if (S.Mult!=OldMult)
        {
            const FName Id=T.Ability->JokerId;
            const bool IsMultiplier=Id=="lucky_seven" || Id=="midas_touch" || Id=="glass_alchemist" ||
                Id=="last_stand" || Id=="triple_crown" || Id=="high_roller" || Id=="compound_wizard" ||
                Id=="vampire_reel" || Id=="neon_overdrive" || Id=="all_in_jackpot" || Id=="fusion_reactor" ||
                Id=="curse_eater" || Id=="debt_collector" || Id=="flush_painter" || Id=="minimalist";
            if(IsMultiplier) S.Mult=DecimalRound(S.Mult,10.);
        }
        if (OldChips!=S.Chips || OldMult!=S.Mult || OldMoney!=S.Money)
        {
            const FString Prefix=T.Copied?TEXT("복사 · "):TEXT("");
            Push(Prefix+T.Row->DisplayName,Reel,T.Slot);
        }
    };
    for (int32 r=0;r<5;++r)
    {
        if (!ScoresReel(r)) continue;
        if (Boss==ESlatroBossGimmick::EdgeLock && ScoredSpinsThisRound==1 && (r==0 || r==4))
        {
            Push(TEXT("외곽 봉쇄"),r);
            continue;
        }
        FReelCell Face=Context.CenterLine[r];
        if (Boss==ESlatroBossGimmick::NoCherry && Face.SymbolId=="cherry")
        {
            Push(TEXT("체리 무효"),r);
            continue;
        }
        auto ScoreFace=[&](int32 Slot)
        {
            const auto& Base=Symbol(Face.SymbolId);
            const auto& Enh=Enhancement(Face.EnhancementId);
            S.Chips+=Base.BaseChips+Enh.Chips;
            S.Mult+=Enh.Mult;
            if(Enh.Factor!=1) S.Mult=DecimalRound(Product(S.Mult,Enh.Factor),10.);
            S.Money+=Enh.Gold;
            const bool Broken=Enh.BreakChance>0 && Dice.FRand()<Enh.BreakChance;
            FString Label=Slot>=0 ? TEXT("재발동 · ") : TEXT("");
            if (!Face.EnhancementId.IsNone()) Label+=Enh.Label+TEXT(" ");
            Push(Label+Base.DisplayName+(Broken?TEXT(" · 파괴"):TEXT("")),r,Slot,Broken);
            for (const auto& T:SymbolTriggers) Fire(T,r,&Face);
            if (Broken) Face.EnhancementId=NAME_None;
        };
        ScoreFace(-1);
        int32 Remaining=6;
        for (const auto& T:Retriggers)
        {
            if (T.Row->bRetriggerAll || T.Row->RetriggerReel==r)
                for (int32 k=0;k<T.Ability->Level && Remaining>0;++k,--Remaining) ScoreFace(T.Slot);
        }
    }
    for (const auto& T:EndTriggers) Fire(T,-1,nullptr);
    if (Boost>1)
    {
        S.Chips=double(Total(S.Chips,S.Mult)); S.Mult=Boost;
        Push(FString::Printf(TEXT("황금 레버 ×%d"),Boost));
    }
}

bool USlatroGameSubsystem::CanSettle() const
{
    return Phase==ESlatroGamePhase::Nudging && FPlatformTime::Seconds()>=NextNudge;
}

bool USlatroGameSubsystem::Settle()
{
    if (!CanSettle()) return false;
    BuildQueue();
    ChangePhase(ESlatroGamePhase::Scoring);
    AdvanceScore();
    return true;
}

void USlatroGameSubsystem::AdvanceScore()
{
    // Playback consumes the original ordered queue. Only per-step presentation
    // stops at the limit. All broken cells and money changes still commit.
    auto Schedule=[this](float Delay,void (USlatroGameSubsystem::*Callback)())
    {
        if (auto* World=GetWorld()) World->GetTimerManager().SetTimer(Flow,this,Callback,Delay,false);
    };
    if (Phase!=ESlatroGamePhase::Scoring || Queue.IsEmpty()) return;
    while (Cursor<Queue.Num())
    {
        const auto& Next=Queue[Cursor];
        if (!bOverloading && Next.JokerIndex>=0 && ShownJokers==JokerAnimationLimit)
        {
            bOverloading=true;
            for (int32 I=Cursor;I<Queue.Num();++I) FastJokers+=Queue[I].JokerIndex>=0;
            Display.Reel=Display.JokerIndex=-1;
            Display.Caption=TEXT("고속 집계");
            OnMachineOverload.Broadcast();
            OnStateChanged.Broadcast();
            Schedule(OverloadSeconds,&USlatroGameSubsystem::AdvanceScore);
            return;
        }
        ++Cursor;
        Gold=Next.Money;
        if (Next.bBroken)
        {
            const int R=Next.Reel;
            if (Copies.Contains(R)) Copies[R].EnhancementId=NAME_None;
            else ReelStrips[R][ReelIndices[R]].EnhancementId=NAME_None;
        }
        if (bOverloading) continue;
        Display=Next;
        ShownJokers+=Display.JokerIndex>=0;
        OnScoringStepTriggered.Broadcast(Display);
        OnStateChanged.Broadcast();
        Schedule(.26f/Speed,&USlatroGameSubsystem::AdvanceScore);
        return;
    }
    if (bOverloading)
    {
        Display=Queue.Last();
        bOverloading=false;
    }
    LastGain=Total(Display.Chips,Display.Mult);
    RoundScore=RoundScore>=Limit-LastGain?Limit:RoundScore+LastGain;
    Display.Caption=TEXT("정산 완료");
    Display.Reel=Display.JokerIndex=-1;
    RunBest=FMath::Max(RunBest,LastGain);
    Boost=1;
    if (LastGain>=TargetScore/2. || LastGain>=500) OnLethalSpinFire.Broadcast();
    UpdateRecords();
    OnStateChanged.Broadcast();
    Schedule((RoundScore>=TargetScore ? 1.0f : .52f)/FMath::Sqrt(Speed),&USlatroGameSubsystem::FinishScore);
}

void USlatroGameSubsystem::FinishScore()
{
    if (RoundScore>=TargetScore)
    {
        bOverkill=SpinsLeft>=2;
        Interest=FMath::Min(5,Gold/5);
        Payout=BlindReward+SpinsLeft+(bOverkill?2:0)+Interest;
        RecordResult(true);
        if (BlindIndex%3==2 && OwnedTickets.Num()<2)
        {
            const auto Items=Tickets->GetRowNames();
            BossTicket=Items[Dice.RandRange(0,Items.Num()-1)];
            OwnedTickets.Add(BossTicket);
        }
        Gold+=Payout;
        ++Cleared;
        if (BlindIndex%3==2) ++MaxBagSlots;
        UpdateRecords();
        GenerateHubOffers(true);
        ChangePhase(BlindIndex==8 ? ESlatroGamePhase::VictoryEndlessPrompt : ESlatroGamePhase::HubShopAndEvents);
    }
    else if(SpinsLeft<=0) { RecordResult(false); ChangePhase(ESlatroGamePhase::GameOver); }
    else ChangePhase(ESlatroGamePhase::Ready);
}
