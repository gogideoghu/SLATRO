#include "SlatroGameSubsystem.h"

#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"

bool USlatroGameSubsystem::CheckWild()
{
    using P=ESlatroGamePhase;
    using B=ESlatroBossGimmick;
    if (!bNoSave || GetWorld()) return false;
    int32 Checks=0,Errors=0;
    auto Expect=[&](bool Ok,const TCHAR* Name)
    {
        ++Checks;
        if (!Ok) {++Errors; UE_LOG(LogTemp,Error,TEXT("WILD failed %s"),Name);}
    };
    auto RoundTrip=[&](int32 Version=USlatroRunSaveGame::CurrentVersion)
    {
        auto* Data=NewObject<USlatroRunSaveGame>();
        Data->Capture(*this);
        Data->Version=Version;
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Data,Bytes)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        bAtMenu=true;
        return ResumeRun();
    };
    auto Drain=[&]()
    {
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        Expect(bScoreCommitted,TEXT("settlement committed"));
    };
    int32 Changed=0,Grants=0;
    const auto Handle=Machine.OnTrace.AddLambda([&](const FSlatroMachineEvent& Event,ESlatroTrace Trace,const FSlatroEffectSource&)
    {
        if (Trace!=ESlatroTrace::Event || Event.Hook!=ESlatroHook::SymbolCommitted) return;
        if (Event.Cause==ESlatroCause::WildSelection)
        {
            ++Changed;
            Expect(Event.Parent==Machine.Snapshot().SpinId && Event.Before.SymbolId!=Event.After.SymbolId &&
                Event.Before.EnhancementId==Event.After.EnhancementId && Event.After.bWild,TEXT("selection provenance"));
        }
        if (Event.Cause==ESlatroCause::Station && Event.After.bWild && !Event.Before.bWild) ++Grants;
    });
    ON_SCOPE_EXIT {Machine.OnTrace.Remove(Handle);};
    const FName Bench="overclock_bench";
    const float Chance=EventStations->FindRow<FSlatroEventStationRow>(Bench,TEXT("WILD test"))->WildChance;
    Expect(Chance>0 && Chance<1,TEXT("configured per-cell chance"));
    int32 Frequency[3]={};
    constexpr int32 Samples=4096;
    for (int32 Seed=1;Seed<=Samples;++Seed)
    {
        Dice.Initialize(Seed);
        BeginRun();
        Phase=P::Event;
        ActiveEventStations={Bench,"fusion_forge"}; StockStations(27);
        const int32 Old=Grants;
        if (!ChooseEvent(Bench,1,{}) || ChooseEvent(Bench,1,{})) return false;
        int32 Wild=0,Enhanced=0;
        for (const auto& Strip:ReelStrips) for (const auto& F:Strip)
        {
            Wild+=F.bWild;
            Enhanced+=!F.EnhancementId.IsNone();
            if (F.bWild && F.EnhancementId.IsNone()) return false;
        }
        if (Enhanced!=2 || Wild>2 || Wild!=Grants-Old || Gold!=6) return false;
        ++Frequency[Wild];
    }
    const double Observed=Grants/(2.*Samples);
    Expect(FMath::Abs(Observed-Chance)<.025,TEXT("event distribution"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO WILD grants=%d/%d p=%.5f observed=%.5f events[0/1/2]=%d/%d/%d"),
        Grants,Samples*2,Chance,Observed,Frequency[0],Frequency[1],Frequency[2]);

    BeginRun();
    Phase=P::Workshop;
    Gold=50;
    ReelIndices[1]=3;
    ReelStrips[1][3].bWild=true;
    ReelStrips[1][3].SymbolId="lemon";
    Expect(EditReel(1,3,"replace","bell") && EditReel(1,3,"enhance","foil") && EditReel(1,0,"add","seven") &&
        ReelIndices[1]==4 && Cell(1).bWild && Cell(1).SymbolId=="bell" && !ReelStrips[1][1].bWild,
        TEXT("physical upgrade follows insertion and edits"));
    const int32 Wallet=Gold;
    Expect(!EditReel(1,4,"cut",NAME_None) && Gold==Wallet && EditReel(1,0,"cut",NAME_None) &&
        ReelIndices[1]==3 && Cell(1).bWild && Cell(1).EnhancementId=="foil",TEXT("cut protects WILD"));
    BeginRun();
    if (!EnterNode(0)) return false;
    Expect(!Cell(1).bWild && WildSelections.IsEmpty(),TEXT("new run clears all wild state"));
    for (auto& Strip:ReelStrips) for (auto& F:Strip) F.SymbolId="lemon";
    for (int32 R:{0,2}) for (auto& F:ReelStrips[R]) F.bWild=true;
    TargetScore=1.e10;
    Expect(!ChooseWild(0,"bell"),TEXT("ready locked"));
    Phase=P::Spinning;
    Expect(!ChooseWild(0,"bell"),TEXT("spinning locked"));
    Phase=P::Ready;
    if (!Spin()) return false;
    const int32 I=ReelIndices[0];
    ReelStrips[0][I].EnhancementId="foil";
    Expect(!ChooseWild(1,"seven") && !ChooseWild(-1,"seven") && !ChooseWild(0,"bad_id") &&
        !ChooseWild(0,"lemon") && !Changed,TEXT("reject normal, invalid and identical inputs"));
    Expect(ChooseWild(0,"seven") && !ChooseWild(0,"seven") && ChooseWild(2,"diamond") && Changed==2 &&
        Cell(0).EnhancementId=="foil" && Hand=="triple" && ReelStrips[0][I].SymbolId=="lemon",
        TEXT("independent choices preserve original and enhancement"));
    Expect(NudgeReel(0,1) && Cell(0).SymbolId=="lemon" && Cell(2).SymbolId=="diamond" &&
        ChooseWild(0,"bell"),TEXT("adjacent WILD has its own choice"));
    const uint64 SavedSequence=Machine.Snapshot().Sequence;
    Expect(RoundTrip() && WildSelections.Num()==3 && Cell(0).SymbolId=="bell" &&
        Machine.Snapshot().Sequence==SavedSequence && Changed==3,TEXT("resume hidden and visible choices without replay"));
    SavedRun->WildSelections.Add(1,"cherry");
    Expect(!SavedRun->CanRestore(*this),TEXT("invalid choice on a normal cell"));
    SavedRun->WildSelections.Remove(1);
    SavedRun->WildSelections.Add(999,"cherry");
    Expect(!SavedRun->CanRestore(*this),TEXT("invalid choice outside strip"));
    NextNudge=0;
    Expect(NudgeReel(0,-1) && Cell(0).SymbolId=="seven" && ChooseWild(0,NAME_None) &&
        Cell(0).SymbolId=="lemon" && !ChooseWild(0,NAME_None),TEXT("return to same cell and undo"));
    OwnedTickets={"clone_center"};
    Expect(UseTicket(0) && Cell(1).SymbolId=="diamond" && !Cell(1).bWild && !CanChooseWild(1) &&
        ChooseWild(2,"bell") && Cell(1).SymbolId=="diamond",TEXT("ticket copies resolved symbol only"));
    NextNudge=0;
    if (!Settle()) return false;
    Expect(!ChooseWild(0,"seven") && !Settle(),TEXT("scoring locked"));
    Drain();
    const double Gain=LastGain;
    AdvanceScore(); FinishScore();
    Expect(RoundScore==Gain && !ChooseWild(0,"seven") && !Settle(),TEXT("post score locked"));
    Expect(Spin() && WildSelections.IsEmpty() && Cell(2).SymbolId=="lemon" && Hand=="jackpot" &&
        CanChooseWild(2),TEXT("new spin resets choices only"));
    Expect(RoundTrip(6) && WildSelections.IsEmpty() && !Cell(2).bWild && !CanChooseWild(2) &&
        Machine.Snapshot().SpinId!=0,TEXT("v6 retains machine state without WILD"));

    // Compare each substitution with the identical natural symbol. Compare the
    // whole score plan, including copy order, disabled cards, money and breakage.
    int32 Compared=0;
    for (int32 Kind=0;Kind<=BossCount;++Kind) for (FName Id:Symbols->GetRowNames())
    {
        auto Score=[&](bool Wild)
        {
            Dice.Initialize(813);
            BeginRun(); EnterNode(0);
            Boss=B(Kind); NoiseReel=Boss==B::StaticNoise?0:INDEX_NONE;
            ScoredSpinsThisRound=Boss==B::Overheat?1:0;
            AddCard("blueprint"); AddCard("lemon_battery");
            ActiveBag.Last().Abilities.Add(CreateJokerInstance("lemon_xmult").Abilities[0]);
            ActiveBag.Last().Abilities[0].Level=2;
            AddCard("left_retrigger"); AddCard("high_roller");
            Phase=P::Nudging;
            for (auto& Strip:ReelStrips) Strip[0].SymbolId=Id;
            auto& Face=ReelStrips[0][0];
            Face.EnhancementId="foil";
            Face.bWild=Wild;
            // A cherry on the mutator is only possible through a player override.
            if (Boss==B::Mutator && Id=="cherry")
                for (int32 R=Wild?1:0;R<5;++R) Copies.Add(R,ReelStrips[R][0]);
            if (Wild)
            {
                Face.SymbolId=Id=="bell"?"cherry":"bell";
                Expect(ChooseWild(0,Id),TEXT("valid boss choice"));
            }
            BuildQueue();
            if (Boss==B::StaticNoise || Boss==B::EdgeLock || (Boss==B::NoCherry && Id=="cherry"))
                Expect(!Queue.ContainsByPredicate([](const FScoringStep& Step){return Step.Reel==0 && Step.JokerIndex>=0;}),
                    TEXT("disabled face cannot retrigger"));
            return Queue;
        };
        const auto Natural=Score(false), Wild=Score(true);
        if (Natural.Num()!=Wild.Num() || Hand!="jackpot") return false;
        for (int32 Step=0;Step<Wild.Num();++Step)
        {
            const auto& A=Natural[Step];
            const auto& Z=Wild[Step];
            if (A.Chips!=Z.Chips || A.Mult!=Z.Mult || A.Money!=Z.Money || A.Caption!=Z.Caption ||
                A.JokerIndex!=Z.JokerIndex || A.Reel!=Z.Reel || A.bBroken!=Z.bBroken) return false;
        }
        ++Compared;
    }
    BeginRun(); EnterNode(0);
    Phase=P::Nudging;
    for (auto& Strip:ReelStrips) Strip[0].SymbolId="seven";
    auto& Glass=ReelStrips[2][0];
    Glass.SymbolId="lemon"; Glass.bWild=true; Glass.EnhancementId="glass";
    for (int32 Seed=1;Seed<4096;++Seed)
    {
        FRandomStream Random(Seed);
        if (Random.FRand()<.25f) {Dice.Initialize(Seed);break;}
    }
    Expect(ChooseWild(2,"seven") && Settle(),TEXT("glass substitution"));
    Drain();
    Expect(Glass.EnhancementId.IsNone() && Glass.bWild && Glass.SymbolId=="lemon",TEXT("glass breaks without erasing WILD"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO WILD checks=%d failed=%d natural comparisons=%d"),Checks,Errors,Compared);
    return !Errors && Compared==(BossCount+1)*7;
}
// Public-information policy. Compare the unchanged line and filling the
// visible WILDs with each single symbol. Prefer the strongest hand, then
// total printed chips. Never inspect future RNG, glass rolls or the queue.
bool USlatroGameSubsystem::AutoWild()
{
    TArray<int32,TInlineAllocator<5>> Slots;
    for (int32 R=0;R<5;++R) if (CanChooseWild(R)) Slots.Add(R);
    if (Slots.IsEmpty()) return false;
    auto Rank=[&]()
    {
        int32 Value=-1000*ComboOrder.IndexOfByKey(EvaluatePayline());
        for (int32 R=0;R<5;++R) Value+=Symbol(Cell(R).SymbolId).BaseChips;
        return Value;
    };
    const auto Original=WildSelections;
    int32 Best=Rank();
    FName Pick;
    for (FName Id:Symbols->GetRowNames())
    {
        for (int32 R:Slots) WildSelections.Add(WildKey(R),Id);
        const int32 V=Rank();
        if (V>Best) {Best=V; Pick=Id;}
    }
    WildSelections=Original;
    if (Pick.IsNone()) return false;
    bool Changed=false;
    for (int32 R:Slots) Changed|=ChooseWild(R,Pick);
    return Changed;
}

bool USlatroGameSubsystem::MeasureWild()
{
    if (!bNoSave || GetWorld()) return false;
    constexpr int32 Trials=4096;
    const TCHAR* Builds[]={TEXT("base"),TEXT("add"),TEXT("multiply"),TEXT("retrigger"),TEXT("fused")};
    const TCHAR* Modes[]={TEXT("none"),TEXT("installed1"),TEXT("installed2"),TEXT("visible1"),TEXT("visible2")};
    TArray<double> Scores[5][5];
    int32 Visible[5]={},Chosen[5]={};
    for (int32 Seed=1;Seed<=Trials;++Seed)
    {
        Dice.Initialize(Seed);
        BeginRun();
        if (!EnterNode(0) || !Spin()) return false;
        // Sample independent *placements* only in the editor. Each group
        // reuses exactly the same physical strips, stop vector and budget.
        FRandomStream Placement(Seed+350831);
        const int32 Index0=Placement.RandRange(0,11),Index2=Placement.RandRange(0,11);
        const int32 StopSeed=Dice.GetCurrentSeed();
        for (int32 Mode=0;Mode<5;++Mode)
        {
            for (auto& Strip:ReelStrips) for (auto& F:Strip) F.bWild=false;
            WildSelections.Reset();
            if (Mode) ReelStrips[0][Mode<3?Index0:ReelIndices[0]].bWild=true;
            if (Mode==2 || Mode==4) ReelStrips[2][Mode==2?Index2:ReelIndices[2]].bWild=true;
            Visible[Mode]+=CanChooseWild(0) || CanChooseWild(2);
            ActiveBag.Reset();
            Chosen[Mode]+=AutoWild();
            for (int32 Build=0;Build<5;++Build)
            {
                ActiveBag.Reset();
                if (Build==1 || Build==4) AddCard("lemon_battery");
                if (Build==2) AddCard("lemon_xmult");
                if (Build==3) AddCard("center_amp");
                if (Build==4) for (FName Id:{"lemon_xmult","center_amp"})
                    ActiveBag[0].Abilities.Add(CreateJokerInstance(Id).Abilities[0]);
                ScoredSpinsThisRound=0;
                BuildQueue();
                const auto& Final=Queue.Last();
                const double Gain=FMath::RoundToDouble(Final.Chips*Final.Mult);
                if (!FMath::IsFinite(Gain) || Gain<=0 || Dice.GetCurrentSeed()!=StopSeed) return false;
                Scores[Build][Mode].Add(Gain);
            }
        }
    }
    for (int32 Build=0;Build<5;++Build)
    {
        double Baseline=0;
        for (int32 Mode=0;Mode<5;++Mode)
        {
            auto& Values=Scores[Build][Mode];
            Values.Sort();
            double Mean=0,Variance=0;
            int32 Clears=0;
            for (double Value:Values) {Mean+=Value; Clears+=Value>=750.;}
            Mean/=Trials;
            if (!Mode) Baseline=Mean;
            for (double Value:Values) Variance+=FMath::Square(Value-Mean);
            Variance/=Trials;
            UE_LOG(LogTemp,Display,TEXT("SLATRO WILD matched build=%s mode=%s n=%d visible=%d changed=%d mean=%.3f variance=%.3f median=%.1f p99=%.0f max=%.0f lift=%.4f clear750=%d"),
                Builds[Build],Modes[Mode],Trials,Visible[Mode],Chosen[Mode],Mean,Variance,
                .5*(Values[Trials/2-1]+Values[Trials/2]),Values[(Trials*99+99)/100-1],Values.Last(),Mean/Baseline,Clears);
        }
    }
    return Visible[0]==0 && Visible[1]>0 && Visible[2]>Visible[1] && Visible[3]==Trials && Visible[4]==Trials;
}
#endif
