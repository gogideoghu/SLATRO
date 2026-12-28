#include "SlatroGameSubsystem.h"
#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"

bool USlatroGameSubsystem::CheckBosses()
{
    if (!bNoSave || GetWorld()) return false;
    using B=ESlatroBossGimmick;
    using K=ESlatroGear;
    using P=ESlatroGamePhase;
    int32 Checks=0,Errors=0;
    auto Check=[&](bool OK,const TCHAR* Case)
    {
        ++Checks;
        if (!OK) {++Errors;UE_LOG(LogTemp,Error,TEXT("Q13 %s boss=%d turn=%d"),Case,int(Boss),Circuit.Turn);}
    };
    auto SaveBack=[&](USlatroRunSaveGame* Save)
    {
        TArray<uint8> Data;
        if (!UGameplayStatics::SaveGameToMemory(Save,Data)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Data));
        bAtMenu=true;
        return ResumeRun();
    };
    auto Reload=[&]()
    {
        auto* Save=NewObject<USlatroRunSaveGame>();
        Save->Capture(*this);
        return SaveBack(Save);
    };
    auto Start=[&](B Kind,int32 Seed=1321,K Gear=K::None)
    {
        Dice.Initialize(Seed);
        BeginRun();
        BossDeck.Swap(0,BossDeck.IndexOfByKey(Kind));
        if (Gear!=K::None)
        {
            Gears.Links[0].Kind=Gear;
            ++Gears.Earned[int32(Gear)];
        }
        Route.TraceTo(Route.Nodes.Num()-1);
        StartBlind(2);
    };
    auto Pay=[&]()
    {
        NextNudge=0;
        if (!Settle()) return false;
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        const bool Committed=bScoreCommitted;
        FinishScore(); // Opening the next map clears the playback latch.
        return Committed && !Settle();
    };
    auto Fill=[&](FName Id)
    {
        for (auto& Strip:ReelStrips) for (auto& F:Strip) F.SymbolId=Id;
    };
    for (int32 A:{1,5,9,10,16,27,32})
    {
        Dice.Initialize(17); BeginRun(); OpenMap(A);
        auto* Save=NewObject<USlatroRunSaveGame>();
        Save->Capture(*this);
        Save->Version=11; Save->BossCycle=(A-1)/9;
        Save->BossDeck.Reset();
        for (int32 I=9;I>0;--I) Save->BossDeck.Add(B(I));
        const int32 Index=(A-1)%9;
        Check(SaveBack(Save) && Dice.GetCurrentSeed()==Save->Seed && BossDeck.Num()==21 &&
            UpcomingBoss()==Save->BossDeck[Index],TEXT("v11 preview and RNG"));
        for (int32 I=0;I<=Index;++I) Check(BossDeck[I]==Save->BossDeck[I],TEXT("v11 prefix"));
        const auto Deck=BossDeck;
        Check(Reload() && BossDeck==Deck && BossBase==A-1-Index,TEXT("v12 retains partial block"));
        for (int32 I=Index+1;I<21;++I)
        {
            OpenMap(A+I-Index);
            Check(UpcomingBoss()==Deck[I],TEXT("expanded rotation"));
        }
        OpenMap(A+21-Index);
        Check(UpcomingBoss()!=Deck.Last() && BossCycle==1,TEXT("expanded boundary"));
    }
    Start(B::TaxMan);
    auto* Old=NewObject<USlatroRunSaveGame>();
    Old->Capture(*this); Old->Version=11;
    Old->BossDeck.RemoveAll([](B Id){return Id>B::LockedReel;});
    Check(SaveBack(Old) && Boss==B::TaxMan && UpcomingBoss()==B::TaxMan && BossDeck.Num()==21,TEXT("active v11 boss"));
    for (int32 I=10;I<=BossCount;++I)
    {
        Start(B(I)); Fill("lemon");
        const double Initial=I==int(B::Generator)?3450.:I==int(B::Resonance)?3600.:3000.;
        Check(TargetScore==Initial && Textures.Contains(BossIcon(Boss)) && !RuleHint().IsEmpty(),TEXT("map and target"));
        Check(Spin() && Circuit.Turn==1 && !Spin(),TEXT("one activation per lever"));
        const auto Stops=ReelIndices;
        Check(Reload() && ReelIndices==Stops && Circuit.Turn==1 && Boss==B(I) && Hand=="jackpot",TEXT("stop save"));
        if (Boss==B::Magnet)
            Check(NudgeReel(1,-1) && MovedMask==10 && NudgeSteps[3]==-1 && NudgesLeft==3,TEXT("magnetic pair"));
        if (Boss==B::Generator)
            Check(EnergyVisible() && NudgeReel(2,1) && Energy.Power==3 && Reload() && Energy.Power==3,TEXT("generated once"));
        if (Boss==B::Clutch) Check(LinkActive(1) && Gears.Installed()==0,TEXT("loan link"));
        if (Boss==B::Chameleon) Check(Circuit.Mark=="cherry",TEXT("first target"));
        if (Boss==B::Switch) Check(ReadRow(3)==0,TEXT("first row"));
        TargetScore=1.e12;
        Check(Pay() && ScoredSpinsThisRound==1 && Phase==P::Ready,TEXT("single payout"));
        if (Boss==B::Mirror) Check(ReverseRead() && Queue.Num()>1 && Queue[1].Reel==4,TEXT("right to left"));
        if (Boss==B::Generator) Check(LastGain==3840,TEXT("base build power benefit"));
        if (Boss==B::Furnace) Check(EnergyVisible() && Energy.Heat==10 && LastGain==3600,TEXT("base build heat benefit"));
        if (Boss==B::Echo) Fill("bell");
        if (Boss==B::Mutator || Boss==B::Chameleon) Fill(Boss==B::Mutator?"cherry":"diamond");
        Check(Reload() && Spin() && Circuit.Turn==2 && Reload() && Circuit.Turn==2,TEXT("second spin after reload"));
        if (Boss==B::Echo)
        {
            const int32 R=Circuit.EchoReel;
            Check(R==0 && Cell(0).SymbolId=="lemon" && NudgeReel(0,1) && Cell(0).SymbolId=="bell" &&
                Cell(0,-1).SymbolId=="lemon",TEXT("echo follows physical stop"));
        }
        if (Boss==B::Mutator)
        {
            auto& Face=ReelStrips[0][ReelIndices[0]];
            Face.bWild=true;
            Check(Cell(0).SymbolId=="seven" && ChooseWild(0,"cherry") && Cell(0).SymbolId=="cherry" &&
                Reload() && Cell(0).SymbolId=="cherry" && ChooseWild(0,NAME_None) &&
                Cell(0).SymbolId=="seven" && ReelStrips[0][ReelIndices[0]].SymbolId=="cherry",TEXT("WILD wins over projection"));
        }
        if (Boss==B::Clutch) Check(!LinkActive(1) && BlockedLink(1),TEXT("temporary disconnect"));
        if (Boss==B::Furnace) Check(TargetScore==3300 && Energy.Heat==10,TEXT("next target"));
        if (Boss==B::Switch) Check(ReadRow(1)==-1,TEXT("upper"));
        if (Boss==B::Overdrive) Check(Rule(B::Magnet) && Rule(B::Clock) && !Rule(B::Mirror),TEXT("cumulative"));
        TargetScore=1.e12;
        Check(Pay(),TEXT("second payout"));
        if (Boss==B::Resonance) Check(LastGain==4608,TEXT("repeat hand"));
        if (Boss==B::Chameleon) Check(Circuit.Mark=="diamond" && LastGain==310.*42.,TEXT("new target scores once per reel"));
        Check(Spin(),TEXT("third spin"));
        if (Boss==B::Switch) Check(ReadRow(1)==1,TEXT("lower"));
        TargetScore=1;
        Check(Pay() && Phase==P::MapSelect && Ante==2 && !Circuit.Turn && Circuit.Link<0 && !EnergyVisible() &&
            Boss==B::None && !Gears.Installed() && !ReverseRead() && !LinkActive(1),TEXT("clean exit"));
    }
    for (int32 I=1;I<=8;++I)
    {
        Start(B::Clutch,135,K(I)); Fill("bell");
        TargetScore=1.e12;
        Check(Spin() && LinkActive(0) && !ToggleClutch(0) && Reload() && LinkActive(0),TEXT("forced coupling active"));
        Check(Pay() && Spin() && !LinkActive(0) && Reload() && !LinkActive(0) && !CopiedStops &&
            NudgeReel(0,1) && MovedMask==1 && Gears.Links[0].Kind==K(I),TEXT("coupling isolated without gear loss"));
    }
    Start(B::Magnet,139,K::Reverse);
    Gears.Links[1].Kind=Gears.Links[2].Kind=Gears.Links[3].Kind=K::Generator;
    Gears.Earned[int32(K::Generator)]=3;
    Check(Spin() && NudgeReel(0,1) && MovedMask==31 && NudgeSteps[1]==-1 && NudgeSteps[3]==-1 &&
        Energy.Power==2 && NudgesThisSpin==1,TEXT("two paid links and one forced pole"));
    Start(B::Mirror); AddCard("reverse_cpu");
    Check(Spin() && DriveAction("reverse_cpu",0) && !ReverseRead() && Reload() && !ReverseRead(),TEXT("direction counterplay"));
    Start(B::Clock);
    Check(Spin(),TEXT("clock spin"));
    const int32 Adjusted=ReelIndices[2];
    Start(B::Mirror);
    Check(Spin() && (ReelIndices[2]+1)%ReelStrips[2].Num()==Adjusted,TEXT("clock shifts exactly one"));
    Start(B::Clock); AddCard("hold_control");
    const int32 Stop=ReelIndices[2];
    Check(DriveAction("hold_control",2) && Spin() && ReelIndices[2]==Stop,TEXT("hold protects clock"));
    Start(B::Switch); AddCard("parallel_cpu"); AddCard("upper_sensor");
    Fill("lemon"); TargetScore=1.e12;
    Check(Spin() && Pay() && LastGain==5760 && Spin() && ReadRow(0)==-1,TEXT("parallel and rotated"));
    for (int32 R=0;R<5;++R) ReelStrips[R][ReelIndices[R]].SymbolId="bell";
    Drive.Auxiliary=-1;
    Check(DriveAction("upper_sensor",0,-1) && Circuit.bManualRow && Reload() && ReadRow(0)==-1 &&
        Pay() && LastGain==6000,TEXT("primary upper and auxiliary center"));
    Start(B::Generator); AddCard("blueprint"); AddCard("power_amp");
    ActiveBag.Last().Abilities.Add(CreateJokerInstance("lemon_battery").Abilities[0]);
    Fill("lemon"); TargetScore=1.e12;
    Check(Spin() && NudgeReel(2,1) && Reload() && Pay() && Energy.Power==3 && LastGain==240.*78.,
        TEXT("fusion and blueprint consume one boss input"));
    Start(B::Furnace); AddCard("heat_amp"); Fill("lemon");
    TargetScore=1.e12; SpinsLeft=1;
    Check(Spin() && Pay() && LastGain==3888 && Phase==P::GameOver && Energy.Heat==0 &&
        !Circuit.Turn && Boss==B::None,TEXT("loss cleanup and thermal multiplier"));
    Start(B::Overdrive);
    SpinsLeft=13;
    for (int32 I=1;I<=12;++I)
    {
        if (!Spin()) return false;
        TargetScore=1.e12;
        Check(Circuit.Turn==I && Rule(B::Magnet) && Rule(B::Clutch)==(I>=8) &&
            Rule(B::Resonance)==(I>=11) && Reload() && Pay(),TEXT("stack survives saves"));
    }

    // Matched stop streams. Identical starting reels and one +1 nudge of reel 2 per spin.
    // Measure three spins including a true clear on each natural threshold, but play
    // the complete budget even when a three-spin sample would already have cleared.
    constexpr int32 Samples=96;
    for (int32 Build=0;Build<3;++Build)
    {
        TArray<double> Scores;
        double Sum=0,Squares=0,SpinTotals[3]={};
        int32 Clears=0;
        for (int32 I=10;I<=BossCount;++I)
        {
            double BossTotal=0;
            int32 Passed=0;
            for (int32 Run=1;Run<=Samples;++Run)
            {
                Start(B(I),Run,Build==1?K::Sync:K::None);
                if (Build==1) AddCard("gear_master");
                if (Build==2) AddCard("power_amp");
                if (Build==0) AddCard("classic");
                bool Won=false;
                for (int32 Turn=1;Turn<=3;++Turn)
                {
                    Dice.Initialize(101*Run+Turn);
                    NextNudge=0;
                    if (!Spin() || !NudgeReel(1,1)) return false;
                    TargetScore=1.e12;
                    if (!Pay()) return false;
                    Won|=RoundScore>=EncounterTarget(1,2,Boss,Turn);
                    SpinTotals[Turn-1]+=LastGain;
                }
                Scores.Add(RoundScore);
                Passed+=Won;
                Sum+=RoundScore;
                Squares+=RoundScore*RoundScore;
                BossTotal+=RoundScore;
            }
            Clears+=Passed;
            UE_LOG(LogTemp,Display,TEXT("Q13 MATCH build=%d boss=%d mean=%.2f pass=%d/%d"),Build,I,BossTotal/Samples,Passed,Samples);
        }
        Scores.Sort();
        const double Mean=Sum/Scores.Num();
        UE_LOG(LogTemp,Display,TEXT("Q13 SUMMARY build=%d n=%d clear=%d mean=%.2f var=%.2f median=%.0f p99=%.0f max=%.0f spins=%.2f/%.2f/%.2f"),
            Build,Scores.Num(),Clears,Mean,Squares/Scores.Num()-Mean*Mean,Scores[Scores.Num()/2],Scores[Scores.Num()*99/100],Scores.Last(),
            SpinTotals[0]/Scores.Num(),SpinTotals[1]/Scores.Num(),SpinTotals[2]/Scores.Num());
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO BOSS checks=%d errors=%d"),Checks,Errors);
    return Errors==0;
}
#endif
