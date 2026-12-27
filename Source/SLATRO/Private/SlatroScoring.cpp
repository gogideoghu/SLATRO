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
    return EvaluateWith(INDEX_NONE,NAME_None);
}

FName USlatroGameSubsystem::EvaluateWith(int32 Reel,FName SymbolId) const
{
    TMap<FName,int32> Counts;
    TSet<FString> Colors;
    int Highest=0, Pairs=0;
    for (int r=0;r<5;++r)
    {
        FName Id=r==Reel?SymbolId:Cell(r).SymbolId;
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
    if (Id=="clover_coin" && Level==1) return D.DescLv1;
    FString Desc=D.DescPattern;
    const double Base=Id=="last_stand"?D.Extra:Id=="all_in_jackpot"?2.:1.;
    Desc.ReplaceInline(TEXT("{v}"),*Value((Id=="piggy_bank" || Id=="interest_coil")?FMath::RoundToDouble(D.Value*L):D.Value*L));
    Desc.ReplaceInline(TEXT("{e}"),*Value(D.Extra*L));
    // Round the increment before adding the base. 1 + 1.175 in binary
    // falls just below 2.175 and would otherwise display 2.17 at Lv.2.
    Desc.ReplaceInline(TEXT("{x}"),*Value(Base+DecimalRound(D.Value*L,100.)));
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
#if WITH_EDITOR
    if (bLinking) ++GearPreviews;
#endif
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
    int32 Cherries=0, Lemons=0, Cells=0;
    int32 Distinct=0, Enhanced=0, StripEnhancements=0, Fused=0, Cursed=0;
    bool Scored[5]={};
    TSet<const FJokerAbilityInstance*> Grown;
};

// Shared by the customizer preview and the onSymbol score path. Enhancement-only
// effects are evaluated separately and do not depend on the chosen symbol.
bool USlatroGameSubsystem::MatchesSymbol(FName Id,FName Sym)
{
    if (Id=="cherry_pop" || Id=="cherry_chip" || Id=="cherry_jam" || Id=="cherry_xmult") return Sym=="cherry";
    if (Id=="lemon_battery" || Id=="lemon_zest" || Id=="lemon_xmult") return Sym=="lemon";
    if (Id=="bell_chime" || Id=="bell_resonance") return Sym=="bell";
    if (Id=="golden_bell") return Sym=="bell" || Sym=="lemon";
    if (Id=="clover_luck" || Id=="clover_coin" || Id=="clover_xmult") return Sym=="clover";
    if (Id=="diamond_cut" || Id=="diamond_spark" || Id=="diamond_prism") return Sym=="diamond";
    if (Id=="crown_tax" || Id=="crown_glow" || Id=="crown_monarch") return Sym=="crown";
    if (Id=="lucky_seven" || Id=="seven_chip") return Sym=="seven";
    if (Id=="cool_circuit") return Sym=="clover" || Sym=="diamond";
    if (Id=="red_power") return Sym=="cherry" || Sym=="seven";
    if (Id=="yellow_power") return Sym=="lemon" || Sym=="bell" || Sym=="crown";
    return false;
}

void USlatroGameSubsystem::ExecuteJokerAbility(FJokerAbilityInstance& A,const FSlatroJokerRow& D,
    const FReelCell* Face,FSlatroScoreContext& C,FScoringStep& S) const
{
    const FName Id=A.JokerId;
    const double L=EffectiveLevel(A.Level);
    const double V=D.Value*L;
    auto Round=[](double X){return DecimalRound(X,100.);};
    auto Amplify=[&](int32 Count=1)
    {
        if (Count<=0) return;
        // Multiply by whole percentage points before rounding to tenths.
        // 3 x 1.65 would otherwise round down because its product is just below 4.95.
        const double Percent=100.+FMath::RoundToDouble(V*Count*100.);
        S.Mult=S.Mult<4503599627370496./Percent
            ? FMath::RoundToDouble(S.Mult*Percent/10.)/10.
            : DecimalRound(Product(S.Mult,Percent/100.),10.);
    };
    if (Face)
    {
        const FName Sym=Face->SymbolId;
        const FName Enh=Face->EnhancementId;
        if (Id=="midas_touch" && Enh=="gold") { S.Mult=Product(S.Mult,Round(1.0+V)); S.Money+=int32(D.Extra); }
        else if (Id=="glass_alchemist" && Enh=="glass") S.Mult=Product(S.Mult,1.0+Round(V));
        else if (Id=="foil_smith" && (Enh=="foil" || Enh=="mult")) { S.Chips+=V; S.Mult+=D.Extra*L; }
        else if (Id=="poly_conductor" && (Enh=="poly" || Enh=="holo")) Amplify();
        else if (!MatchesSymbol(Id,Sym)) return;
        else if (Id=="bell_resonance" || Id=="clover_xmult" || Id=="diamond_prism" || Id=="crown_monarch") Amplify();
        else if (Id=="lucky_seven") S.Mult=Product(S.Mult,Round(1.0+V));
        else if (Id=="cherry_pop" || Id=="lemon_battery" || Id=="bell_chime" || Id=="diamond_spark" || Id=="crown_glow")
            S.Mult+=V;
        else if (Id=="golden_bell" || Id=="cherry_chip" || Id=="lemon_zest" || Id=="seven_chip")
            S.Chips+=V;
        else if (Id=="diamond_cut" || Id=="crown_tax" || Id=="clover_coin")
        {
            S.Money+=int32(D.Extra);
            if (Id!="clover_coin" || A.Level>=2) S.Chips+=V;
        }
        else if (Id=="clover_luck" || Id=="cool_circuit" || Id=="red_power" || Id=="yellow_power")
        {
            S.Chips+=V;
            S.Mult+=D.Extra*L;
        }
        return;
    }

    auto AddPair=[&](int32 Count)
    {
        S.Chips+=V*Count;
        S.Mult+=D.Extra*L*Count;
    };
    if (Id=="classic") S.Mult+=V;
    else if (Id=="chip_starter") S.Chips+=V;
    else if (Id=="high_card_aid" && Hand=="high") AddPair(1);
    else if (Id=="one_pair_chip" && Hand=="pair") S.Chips+=V;
    else if (Id=="two_pair_plus" && Hand=="twopair") AddPair(1);
    else if (Id=="triple_chip" && Hand=="triple") S.Chips+=V;
    else if (Id=="flush_chip" && Hand=="flush") AddPair(1);
    else if (Id=="left_anchor" && !C.CenterLine[0].SymbolId.IsNone()) S.Chips+=V;
    else if (Id=="mid_core" && !C.CenterLine[2].SymbolId.IsNone()) S.Mult+=V;
    else if (Id=="piggy_bank") S.Money+=FMath::RoundToInt(V);
    else if (Id=="nudge_chip") S.Chips+=V*UsedNudges;
    else if (Id=="spare_spin") AddPair(SpinsLeft);
    else if (Id=="neighbor_match")
    {
        for (int32 i=1;i<5;++i)
            if (C.CenterLine[i-1].SymbolId==C.CenterLine[i].SymbolId) S.Mult+=V;
    }
    else if (Id=="odd_reels" || Id=="even_reels")
    {
        for (int32 i=Id=="odd_reels"?0:1;i<5;i+=2)
            if (C.Scored[i]) AddPair(1);
    }
    else if (Id=="foil_collector") S.Chips+=V*C.StripEnhancements;
    else if (Id=="cherry_jam" && C.Cherries>=2) AddPair(1);
    else if (Id=="fullhouse_amp" && (Hand=="fullhouse" || Hand=="four" || Hand=="jackpot")) AddPair(1);
    else if (Id=="reel_trimmer") AddPair(FMath::Max(0,60-C.Cells));
    else if (Id=="ticket_broker") AddPair(OwnedTickets.Num());
    else if (Id=="voucher_chip") AddPair(OwnedVouchers.Num());
    // Clear bonuses are deferred, so neither interest nor another copy funds this check.
    else if (Id=="interest_coil" && S.Money>=D.Extra) S.Money+=FMath::RoundToInt(V);
    else if (Id=="combo_scholar") AddPair(ComboLevels.FindRef(Hand));
    else if (Id=="streak_capacitor" && Hand==LastHandId) AddPair(1);
    else if (Id=="boss_hunter" && BlindIndex%3!=0) AddPair(1);
    else if (Id=="cherry_xmult" && C.Cherries>=D.Extra) Amplify();
    else if (Id=="lemon_xmult" && C.Lemons>=D.Extra) Amplify();
    else if (Id=="twopair_xmult" && Hand=="twopair") Amplify();
    else if (Id=="fullhouse_xmult" && Hand=="fullhouse") Amplify();
    else if (Id=="nudge_overdrive" && NudgesThisSpin>=D.Extra) Amplify();
    else if (Id=="no_nudge_zen" && NudgesThisSpin==0) Amplify();
    else if (Id=="rich_multiplier" && S.Money>=D.Extra) Amplify();
    else if (Id=="foil_overclock" && C.Enhanced>=D.Extra) Amplify();
    else if (Id=="stash_reactor") Amplify(StorageStash.Num());
    else if (Id=="first_xmult" && ScoredSpinsThisRound==1) Amplify();
    else if (Id=="symmetry_xmult" && C.CenterLine[0].SymbolId==C.CenterLine[4].SymbolId &&
        C.CenterLine[1].SymbolId==C.CenterLine[3].SymbolId) Amplify();
    else if (Id=="rainbow_xmult" && C.Distinct==D.Extra) Amplify();
    else if (Id=="elite_slayer" && BlindIndex%3!=0) Amplify();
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
    else if (Id=="neon_overdrive") S.Mult=Product(S.Mult,Round(FMath::Pow(1.0+V,double(ActiveBag.Num()-(DisabledCard(ActiveBag.Num()-1)?1:0)))));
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
    bScoreCommitted=false;
    ScoreId=0;
    Queue.Reset();
    Cursor=ShownJokers=FastJokers=ClearBonus=0;
    bOverloading=false;
}

void USlatroGameSubsystem::BuildQueue()
{
    if (Machine.IsDispatching() || Phase==ESlatroGamePhase::Scoring) return;
    ResetPlayback();
    ShowPreview();
    ++ScoredSpinsThisRound;
    FSlatroMachineEvent Start(ESlatroHook::ScoreStarted,ESlatroCause::Settlement,Machine.State.SpinId);
    Start.Detail=Hand;
    ScoreId=Machine.Dispatch(*this,Start);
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
        // Noise leaves the hand classification intact, but suppresses this face and its hooks.
        if (Noisy(r)) {Context.CenterLine[r].SymbolId=NAME_None;continue;}
        const auto& Face=Context.CenterLine[r]=Cell(r);
        Unique.Add(Face.SymbolId);
        if (Face.SymbolId=="cherry") ++Context.Cherries;
        if (Face.SymbolId=="lemon") ++Context.Lemons;
        if (!Face.EnhancementId.IsNone()) ++Context.Enhanced;
    }
    Context.Distinct=Unique.Num();
    // Count physical cells once, including off-payline enhancements, before glass breaks.
    for (const auto& Strip:ReelStrips)
    {
        Context.Cells+=Strip.Num();
        for (const auto& F:Strip) if (!F.EnhancementId.IsNone()) ++Context.StripEnhancements;
    }
    for (int32 i=0;i<ActiveBag.Num();++i)
    {
        if (DisabledCard(i)) continue;
        const auto& Card=ActiveBag[i];
        if (Card.IsFused()) ++Context.Fused;
        if (Card.bIsCursed) ++Context.Cursed;
    }

    S.Money=FMath::Max(0,S.Money-Context.Cursed-(Boss==ESlatroBossGimmick::TaxMan?2:0));
    Queue[0].Money=S.Money;
    TArray<FSlatroTrigger> SymbolTriggers,EndTriggers,Retriggers,ClearTriggers;
    VisitAbilities([&](const FSlatroTrigger& Trigger)
    {
        const auto& Row=*Trigger.Row;
        if (Row.bRetriggerAll || Row.RetriggerReel>=0) Retriggers.Add(Trigger);
        else if (Row.Hooks==TEXT("onSymbol")) SymbolTriggers.Add(Trigger);
        else if (Row.Hooks==TEXT("onEnd")) EndTriggers.Add(Trigger);
        else if (Row.Hooks==TEXT("onBlindClear")) ClearTriggers.Add(Trigger);
    });

    auto Fire=[&](const FSlatroTrigger& T,const FSlatroMachineEvent& Event,const FReelCell* Face)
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
            Machine.RecordScore(*this,Event.Hook,Event.Id,Event.Reel,T.Source);
            const FString Prefix=T.Source.Copied()?TEXT("복사 · "):TEXT("");
            if (T.Row->Hooks==TEXT("onBlindClear"))
            {
                // Show this activation in order, but defer its cash until FinishScore.
                ClearBonus+=S.Money-OldMoney;
                S.Money=OldMoney;
            }
            Push(Prefix+T.Row->DisplayName,Event.Reel,T.Source.Slot);
        }
    };
    for (int32 r=0;r<5;++r)
    {
        if (!ScoresReel(r)) continue;
        if (Noisy(r))
        {
            Push(TEXT("노이즈 간섭 · 무효"),r);
            continue;
        }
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
        Context.Scored[r]=true;
        uint64 Original=ScoreId;
        auto ScoreFace=[&](const FSlatroTrigger* Trigger,int32 Repeat,bool Resonance=false)
        {
            const int32 Slot=Trigger?Trigger->Source.Slot:INDEX_NONE;
            FSlatroMachineEvent Event(Repeat?ESlatroHook::SymbolRetriggered:ESlatroHook::SymbolScored,
                Resonance?ESlatroCause::Gear:Trigger?ESlatroCause::Cartridge:ESlatroCause::Settlement,Original);
            if (Resonance)
            {
                Event.Link=Event.SourceReel=r-1;
                Event.Gear=ESlatroGear::Resonance;
            }
            if (Trigger) Event.Origin=Trigger->Source;
            Event.Reel=r;
            Event.Repeat=Repeat;
            Event.To=ReelIndices[r];
            Event.After=Face;
            Event.Id=Machine.Dispatch(*this,Event);
            if (!Repeat) Original=Event.Id;
            const auto& Base=Symbol(Face.SymbolId);
            const auto& Enh=Enhancement(Face.EnhancementId);
            S.Chips+=Base.BaseChips+Enh.Chips;
            S.Mult+=Enh.Mult;
            if(Enh.Factor!=1) S.Mult=DecimalRound(Product(S.Mult,Enh.Factor),10.);
            S.Money+=Enh.Gold;
            const bool Broken=Enh.BreakChance>0 && Dice.FRand()<Enh.BreakChance;
            FString Label=Resonance?TEXT("공진 · "):Slot>=0 ? TEXT("재발동 · ") : TEXT("");
            if (!Face.EnhancementId.IsNone()) Label+=Enh.Label+TEXT(" ");
            Push(Label+Base.DisplayName+(Broken?TEXT(" · 파괴"):TEXT("")),r,Slot,Broken);
            if (Broken) Queue.Last().BreakCause=Event.Id;
            for (const auto& T:SymbolTriggers) Fire(T,Event,&Face);
            if (Broken) Face.EnhancementId=NAME_None;
        };
        ScoreFace(nullptr,0);
        int32 Remaining=6;
        for (const auto& T:Retriggers)
        {
            if (T.Row->bRetriggerAll || T.Row->RetriggerReel==r)
                for (int32 k=0;k<T.Ability->Level && Remaining>0;++k,--Remaining) ScoreFace(&T,7-Remaining);
        }
        // Both base faces must really have scored. A resonance repeat cannot
        // start another link and does not use the cartridge repeat budget.
        if (r>0 && Gears.Links[r-1].Kind==ESlatroGear::Resonance && Context.Scored[r-1] &&
            Context.CenterLine[r-1].SymbolId==Face.SymbolId)
            ScoreFace(nullptr,7-Remaining,true);
    }
    FSlatroMachineEvent Modifiers(ESlatroHook::EndModifiers,ESlatroCause::Settlement,ScoreId);
    Modifiers.Detail=Hand;
    Modifiers.Id=Machine.Dispatch(*this,Modifiers);
    for (const auto& T:EndTriggers) Fire(T,Modifiers,nullptr);
    if (Boss==ESlatroBossGimmick::Overheat && ScoredSpinsThisRound>1)
    {
        const int32 Percent=FMath::Max(0,100-14*FMath::Min(8,ScoredSpinsThisRound-1));
        S.Mult=FMath::Max(1.,S.Mult*(Percent/100.));
        Push(FString::Printf(TEXT("과열 회로 · 배수 %d%%"),Percent));
    }
    if (Boost>1)
    {
        S.Chips=double(Total(S.Chips,S.Mult)); S.Mult=Boost;
        Push(FString::Printf(TEXT("황금 레버 ×%d"),Boost));
    }
    // Use the final score, including the lever. Clear-only rewards never feed a score modifier.
    const double Gain=Total(S.Chips,S.Mult);
    const double Projected=RoundScore>=Limit-Gain?Limit:RoundScore+Gain;
    if (Projected>=TargetScore)
    {
        FSlatroMachineEvent Clear(ESlatroHook::ClearBonuses,ESlatroCause::Settlement,ScoreId);
        Clear.bWon=true;
        Clear.Id=Machine.Dispatch(*this,Clear);
        for (const auto& T:ClearTriggers) Fire(T,Clear,nullptr);
    }
}

bool USlatroGameSubsystem::CanSettle() const
{
    return !bLinking && !Machine.IsDispatching() && Phase==ESlatroGamePhase::Nudging && FPlatformTime::Seconds()>=NextNudge;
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
    if (Machine.IsDispatching() || bAdvancing || bScoreCommitted ||
        Phase!=ESlatroGamePhase::Scoring || Queue.IsEmpty()) return;
    TGuardValue<bool> Lock(bAdvancing,true);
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
            const FReelCell Before=Cell(R);
            if (Copies.Contains(R)) Copies[R].EnhancementId=NAME_None;
            else ReelStrips[R][ReelIndices[R]].EnhancementId=NAME_None;
            CommitCell(ESlatroCause::Breakage,R,ReelIndices[R],Before,Cell(R),Next.BreakCause);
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
    // Record once, after every ability and Blueprint has seen the previous hand.
    bScoreCommitted=true;
    LastHandId=Hand;
    LastGain=Total(Display.Chips,Display.Mult);
    RoundScore=RoundScore>=Limit-LastGain?Limit:RoundScore+LastGain;
    Display.Caption=TEXT("정산 완료");
    Display.Reel=Display.JokerIndex=-1;
    RunBest=FMath::Max(RunBest,LastGain);
    Boost=1;
    FSlatroMachineEvent End(ESlatroHook::ScoreEnded,ESlatroCause::Settlement,ScoreId);
    End.Detail=Hand;
    End.bWon=RoundScore>=TargetScore;
    Machine.Dispatch(*this,End);
    if (LastGain>=TargetScore/2. || LastGain>=500) OnLethalSpinFire.Broadcast();
    UpdateRecords();
    OnStateChanged.Broadcast();
    Schedule((RoundScore>=TargetScore ? 1.0f : .52f)/FMath::Sqrt(Speed),&USlatroGameSubsystem::FinishScore);
}

void USlatroGameSubsystem::FinishScore()
{
    if (Machine.IsDispatching() || bAdvancing) return;
    // Only isolated fixtures may supply a completed round without a playback.
    if (Phase==ESlatroGamePhase::Scoring)
    {
        if (!bScoreCommitted) return;
    }
    else if ((!bNoSave && !bSessionQA) || (Phase!=ESlatroGamePhase::Ready && Phase!=ESlatroGamePhase::Nudging)) return;
    TGuardValue<bool> Lock(bAdvancing,true);
    auto EndBlind=[this](bool Won)
    {
        FSlatroMachineEvent End(ESlatroHook::BlindEnded,ESlatroCause::Settlement,ScoreId?ScoreId:Machine.State.BlindId);
        End.bWon=Won;
        Machine.Dispatch(*this,End);
    };
    if (RoundScore>=TargetScore)
    {
        bOverkill=SpinsLeft>=2;
        // Settle onBlindClear rewards once, after calculating interest on pre-reward gold.
        Interest=FMath::Min(5,Gold/5);
        Payout=BlindReward+SpinsLeft+(bOverkill?2:0)+Interest+ClearBonus;
        RecordResult(true);
        if (BlindIndex%3==2 && OwnedTickets.Num()<2)
        {
            const auto Items=Tickets->GetRowNames();
            BossTicket=Items[Dice.RandRange(0,Items.Num()-1)];
            OwnedTickets.Add(BossTicket);
        }
        Gold+=Payout;
        ClearBonus=0;
        ++Cleared;
        if (BlindIndex%3==2) ++MaxBagSlots;
        UpdateRecords();
        EndBlind(true);
        WildSelections.Reset();
        CompleteNode();
    }
    else if(SpinsLeft<=0) { RecordResult(false); EndBlind(false); WildSelections.Reset(); ChangePhase(ESlatroGamePhase::GameOver); }
    else ChangePhase(ESlatroGamePhase::Ready);
}
