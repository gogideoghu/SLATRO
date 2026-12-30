#include "SlatroGameSubsystem.h"

#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"

bool USlatroGameSubsystem::CheckDrive()
{
    if (GetWorld() || !bNoSave) return false;
    using PhaseT=ESlatroGamePhase;
    using Gear=ESlatroGear;
    using BossT=ESlatroBossGimmick;
    int32 Checks=0,Failed=0,Matrix=0,Restores=0;
    auto Check=[&](bool Pass,const FString& What)
    {
        ++Checks;
        if (!Pass) {++Failed; UE_LOG(LogTemp,Error,TEXT("SLATRO drive failure %s"),*What);}
    };
    auto Reload=[&](int32 Version=USlatroRunSaveGame::CurrentVersion)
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
    auto Ready=[&](FName Id,int32 Level=1,int32 Mode=0)
    {
        Dice.Initialize(2512);
        BeginRun();
        if (Mode==2) AddCard("blueprint");
        if (!Id.IsNone())
        {
            AddCard(Id);
            auto& A=ActiveBag.Last().Abilities;
            A[0].Level=Level;
            if (Mode) A.Add(CreateJokerInstance("cherry_chip").Abilities[0]);
        }
        EnterNode(0);
        for (auto& Strip:ReelStrips) for (auto& CellOnStrip:Strip) CellOnStrip.SymbolId="lemon";
        TargetScore=1.e15;
        LuckMeter=0;
    };
    auto Link=[&](int32 I,Gear Kind)
    {
        Gears.Links[I].Kind=Kind;
        ++Gears.Earned[int32(Kind)];
    };
    auto Set=[&](int32 I,int32 Offset=0)->FReelCell&
    {
        return ReelStrips[I][(ReelIndices[I]+Offset+12)%12];
    };
    auto Move=[&](int32 I,int32 D){NextNudge=0;return NudgeReel(I,D);};
    auto Pay=[&]()
    {
        NextNudge=0;
        if (!Settle()) return false;
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        if (!bScoreCommitted || Settle()) return false;
        FinishScore();
        return true;
    };
    const int32 Steps[]={1,1,1,2,2,2,3,3,3,4};
    const int32 Spins[]={1,1,1,1,2,2,2,2,2,3};
    const int32 Pair[]={2,2,2,3,3,4,4,5,5,6};
    const int32 Charge[]={3,3,3,4,4,5,6,7,8,9};
    int32 Ids=0;
    for (FName Id:Jokers->GetRowNames())
    {
        if (!IsDriveId(Id)) continue;
        ++Ids;
        for (int32 Mode=0;Mode<3;++Mode)
        for (int32 Level=1;Level<=10;++Level)
        {
            const int32 M=Mode==2?2:1;
            const int32 N=Steps[Level-1]*M, P=Pair[Level-1]*M, B=Spins[Level-1]*M;
            const double L=EffectiveLevel(Level);
            Ready(Id,Level,Mode);
            const FString Label=FString::Printf(TEXT("%s L%d mode%d"),*Id.ToString(),Level,Mode);
            const int32 Potential=Capacity(Id);
            Check(Potential>0 && !Describe(Id,Level).Contains(TEXT("{")),Label+TEXT(" level"));
            if (Mode==2)
            {
                Boss=BossT::HighVoltage;
                Check(Capacity(Id)==0 && !HasDrive(Id),Label+TEXT(" owner disabled"));
                Boss=BossT::None;
            }
            const bool Dual=Id=="dual_motor", Fine=Id=="fine_control";
            Check(SpinsLeft==4+(Dual?B:0) && NudgesLeft==4+(Fine?P:0),Label+TEXT(" blind"));
            const int32 Stop=ReelIndices[1];
            if (Id=="hold_control")
                Check(DriveAction(Id,1) && Drive.Held==2 && Potential==N && Reload(),Label+TEXT(" hold"));
            if (Id=="backup_drive") SpinsLeft=1;
            if (!Spin()) return false;
            const int32 Left=SpinsLeft;
            bool Ok=false;
            auto Score=[&](double Chips,double Mult)
            {
                if (!Pay()) return false;
                return FMath::IsNearlyEqual(Display.Chips,Chips,.001) && FMath::IsNearlyEqual(Display.Mult,Mult,.001);
            };
            if (Dual) Ok=Left==3+B;
            if (Fine) Ok=NudgesLeft==4+P;
            if (Id=="turbo_motor") Ok=Pay() && SpinsLeft==Left+B && Drive.Refunds==B;
            if (Id=="backup_drive") Ok=NudgesLeft==4+P;
            if (Id=="forecast_sensor") Ok=SampleCount==2+N;
            if (Id=="hold_control") Ok=ReelIndices[1]==Stop && !Drive.Held && !DriveAction(Id,0);
            if (Id=="solo_drive")
            {
                const auto Before=ReelIndices;
                Ok=Potential==N && DriveAction(Id,1) && UsesLeft(Id)==N-1 && !DriveAction(Id,1) &&
                   RunSpins==1 && SpinsLeft==Left && NudgesLeft==4 && ReelIndices[0]==Before[0] && ReelIndices[2]==Before[2];
            }
            if (Id=="auto_lube")
            {
                Ok=Potential==N;
                for (int32 I=0;I<N;++I) Ok&=Move(1,1) && NudgesLeft==4;
                Ok&=Move(1,1) && NudgesLeft==3 && UsedNudges==N+1;
            }
            if (Id=="inertia_motor") Ok=Move(0,1) && Move(2,1) && Move(1,-1) && Score(240+25*L*M,12);
            if (Id=="gear_master")
            {
                Link(0,Gear::Sync);
                double Mult=12;
                const double Factor=1.+FMath::RoundToDouble(15*L)/100.;
                for (int32 K=0;K<M;++K) Mult=FMath::RoundToDouble(Mult*Factor*Factor*10.)/10.;
                Ok=Score(240,Mult);
            }
            if (Id=="resonance_amp") {Link(1,Gear::Sync);Ok=Score(240+12*N,12);}
            if (Id=="transmission" || Id=="gear_dynamo" || Id=="reverse_amp")
            {
                Link(0,Gear::Sync);Link(1,Gear::Reverse);Link(2,Gear::Accelerate);
                Ok=Move(2,1) && Drive.Linked==3 && Drive.Reversed==1 && NudgesLeft==3;
                if (Id=="gear_dynamo") Ok&=PendingPower(Id)==3*N && Drive.GeneratorMoves==3 && Reload() && PendingPower(Id)==3*N;
                else Ok&=Score(240+(Id=="transmission"?60.*L*M:0),12+(Id=="reverse_amp"?4.*L*M:0));
            }
            if (Id=="fine_clutch")
            {
                Link(0,Gear::Sync);
                Ok=DriveAction(Id,0) && Potential==N && !LinkActive(0) && Reload() && !LinkActive(0) &&
                    Move(0,1) && !Drive.Linked;
                NextNudge=0;
                Ok&=DriveAction(Id,0) && Move(1,1) && Drive.Linked==1;
            }
            if (Id=="chain_drive") {Link(1,Gear::Sync); Ok=Pay() && NudgesLeft==4+N;}
            if (Id=="island_circuit") {Link(0,Gear::Sync);Ok=Score(240+90*L*M,12);}
            if (Id=="reverse_cpu")
            {
                Ok=DriveAction(Id,1) && Score(240+10*(L-1.)*M,12) && Queue[1].Reel==4;
            }
            if (Id=="parallel_cpu") Ok=Pay() && LastGain==2880*(1+B) && ScoredSpinsThisRound==1;
            if (Id=="upper_sensor" || Id=="lower_sensor" || Id=="variable_bus")
            {
                const int32 Row=Id=="lower_sensor"?1:-1;
                Set(2).SymbolId="bell";
                Ok=DriveAction(Id,2,Row) && Hand=="jackpot" && ReadRow(2)==Row && Reload() &&
                    ReadRow(2)==Row && Score(240+10*(L-1.)*M,12);
            }
            if (Id=="center_focus") Ok=Score(240+12*L*M,12);
            if (Id=="dual_reader") Ok=Score(240+12*N,12);
            if (Id=="memory_core" || Id=="full_restore")
            {
                Ok=!DriveAction(Id,2) && Pay() && Spin();
                Set(2).SymbolId="bell"; Set(4).SymbolId="bell";
                Ok&=DriveAction(Id,2) && UsesLeft(Id)==(Id=="memory_core"?N:B)-1 && Cell(2).SymbolId=="lemon" &&
                    Cell(4).SymbolId==(Id=="memory_core"?"bell":"lemon") && Set(2).SymbolId=="bell";
            }
            if (Id=="symbol_copier")
            {
                Set(1).SymbolId="bell";
                Ok=!DriveAction(Id,0,-1) && DriveAction(Id,1,-1) && UsesLeft(Id)==N-1 &&
                    Cell(0).SymbolId=="bell" && Set(0).SymbolId=="lemon" && Cell(2).SymbolId=="lemon";
            }
            if (Id=="wild_amp" || Id=="conversion_dynamo")
            {
                Set(1).SymbolId="bell"; Set(1).bWild=true;
                Ok=ChooseWild(1,"seven") && ChooseWild(1,"lemon");
                if (Id=="wild_amp")
                {
                    double Mult=12;
                    for (int32 K=0;K<M;++K) Mult=FMath::RoundToDouble(Mult*(1.+FMath::RoundToDouble(30*L)/100.)*10.)/10.;
                    Ok&=Score(240,Mult);
                }
                else Ok&=PendingPower(Id)==Charge[Level-1]*M && Reload() && PendingPower(Id)==Charge[Level-1]*M &&
                    ChooseWild(1,NAME_None) && PendingPower(Id)==0;
            }
            if (Id=="record_circuit") Ok=Pay() && Spin() && Score(240,12+8*L*M);
            if (Id=="adaptive_memory")
            {
                const double Earned=FMath::RoundToDouble(3000.*L)/100.;
                Ok=Score(240+Earned*M,12) && Reload() && Spin() && Score(240+Earned*M,12) &&
                    ActiveBag.Last().Abilities[0].Learned.Num()==1;
            }
            if (Id=="enhance_copier")
            {
                Set(1).EnhancementId="foil";
                Ok=DriveAction(Id,1,1) && UsesLeft(Id)==N-1 && Reload() && Score(300,12) &&
                    Set(2).EnhancementId.IsNone() && ReadFace(2).EnhancementId.IsNone();
            }
            Check(Ok,Label+TEXT(" effect"));
            Matrix+=Ok;
            const bool Restored=Reload() && ActiveBag.Last().Abilities[0].JokerId==Id &&
                ActiveBag.Last().Abilities[0].Level==Level && Capacity(Id)==Potential &&
                ActiveBag.Last().IsFused()==(Mode!=0);
            Restores+=Restored;
            Check(Restored,Label+TEXT(" save"));
        }
    }
    Check(Ids==32 && Matrix==960 && Restores==960,TEXT("complete drive matrix"));
    Ready("turbo_motor",10,2);
    AddCard("parallel_cpu");
    AddCard("dual_reader");
    int32 Attempts=0;
    while (Phase==PhaseT::Ready && Attempts<40)
    {
        ++Attempts;
        if (!Spin() || !Pay() || (SpinsLeft>0 && !Reload())) return false;
    }
    Check(Attempts==28 && SpinsLeft==0 && Drive.Refunds==0,TEXT("four original spins earn 24 non-refundable spins"));
    // Two Blueprint reads and the motor itself grant nine credits on the winning spin.
    Ready("turbo_motor",10,2);
    ActiveBag[0].Abilities[0].Level=2;
    Route.TraceTo(Route.Nodes.Num()-1);
    BossDeck.Swap(0,BossDeck.IndexOfByKey(BossT::TaxMan));
    StartBlind(2);
    TargetScore=1;
    if (!Spin() || !Pay()) return false;
    const int32 MapGold=Gold,MapSeed=Dice.GetCurrentSeed();
    const auto MapRoute=Route;
    UE_LOG(LogTemp,Display,TEXT("SLATRO next map ante=%d remaining=%d credits=%d"),Ante,SpinsLeft,Drive.Refunds);
    Check(Ante==2 && Phase==PhaseT::MapSelect && SpinsLeft==4 && Drive.Refunds==0 && Reload() &&
        Route.SameAs(MapRoute) && ActiveBag.Num()==2,TEXT("boss spin credits expire before next map autosave"));
    Drive.Refunds=9;
    Check(Reload(15) && !Drive.Refunds && Gold==MapGold && Dice.GetCurrentSeed()==MapSeed &&
        Route.SameAs(MapRoute),TEXT("v15 map with stale credits remains resumable"));
    Ready("turbo_motor",10,2);
    Check(Spin() && Pay() && Reload() && Drive.Refunds==6 && SpinsLeft==9,TEXT("live credits retained"));
    Drive.Refunds=SpinsLeft+1;
    Check(!Reload(),TEXT("excess live credits still rejected"));
    // Accelerated Endless: skip the ordinary nodes, supply charge and keep the
    // real target, boss deck, payout, next-map generation and serialization.
    Ready("turbo_motor",10,2);
    ActiveBag[0].Abilities[0].Level=2;
    AddCard("discharge");
    AddCard("classic");
    OpenMap(4);
    int32 Cycles=0;
    for (;Cycles<256;++Cycles)
    {
        Route.TraceTo(Route.Nodes.Num()-1);
        StartBlind((Ante-1)*3+2);
        Energy.Power=10000;
        if (!FMath::IsFinite(TargetScore) || !Spin() || !Pay() || Phase!=PhaseT::MapSelect ||
            Ante!=Cycles+5 || !FMath::IsFinite(LastGain) || Drive.Refunds || Energy.Power || !Reload()) break;
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO endless boss saves=%d ante=%d"),Cycles,Ante);
    Check(Cycles==256,TEXT("Endless boss payouts and reloads"));
    Ready("parallel_cpu");
    AddCard("dual_reader"); AddCard("compound_wizard"); AddCard("adaptive_memory");
    Boss=BossT::TaxMan;
    if (!Spin() || !Pay()) return false;
    Check(Gold==4 && ScoredSpinsThisRound==1 && ActiveBag[3].Abilities[0].Learned.Num()==1 &&
        FMath::IsNearlyEqual(ActiveBag[2].Abilities[0].StoredMult,1.35,.001),TEXT("one growth and one tax across two lines"));
    Ready("hold_control");
    AddCard("solo_drive"); AddCard("symbol_copier"); AddCard("gear_master");
    Boss=BossT::LockedReel;
    Check(!DriveAction("hold_control",2) && !DriveAction("solo_drive",1) && Spin() &&
        !DriveAction("solo_drive",2) && !DriveAction("symbol_copier",1,1),TEXT("locked center and phase gates"));
    Ready("resonance_amp");
    Link(1,Gear::Sync);Link(2,Gear::Sync);
    if (!Spin()) return false;
    Boss=BossT::StaticNoise;
    NoiseReel=2;
    Check(Pay() && Display.Chips==228,TEXT("noise blocks two links and one face"));
    Ready("dual_reader");
    if (!Spin()) return false;
    Boss=BossT::EdgeLock;
    Check(Pay() && Display.Chips==228,TEXT("highest face respects edge lock"));
    Ready("upper_sensor");
    AddCard("dual_reader");
    if (!Spin()) return false;
    for (int32 I=0;I<5;++I) Set(I,-1).SymbolId="cherry";
    Boss=BossT::NoCherry;
    Check(DriveAction("upper_sensor",1,-1) && Pay() && Display.Chips==180,TEXT("selected row obeys no cherry"));
    Ready("full_restore");
    Check(Spin() && Pay() && Spin() && DriveAction("full_restore",0) && Reload() && !DriveAction("full_restore",1) &&
        Pay() && Spin() && !DriveAction("full_restore",0),TEXT("restore allowance persists across spins"));
    Ready("auto_lube");
    AddCard("fine_clutch"); AddCard("conversion_dynamo"); AddCard("gear_dynamo");
    Link(0,Gear::Sync);Link(1,Gear::Reverse);Link(2,Gear::Accelerate);
    if (!Spin()) return false;
    NudgesLeft=0;
    Check(Move(2,1) && !Move(2,1) && Drive.Linked==3 && PendingPower("gear_dynamo")==3 && !NudgesLeft,
        TEXT("one free input with zero stock, three links"));
    Check(Reload(8) && Drive.Linked==0 && PendingPower("gear_dynamo")==0 && Gears.Installed(),TEXT("v8 initializes new registers only"));
    // The HUD checks these five arrows even after the last paid nudge.
    Ready(NAME_None);
    if (!Spin()) return false;
    MaxBagSlots=7;
    for (int32 I=0;I<6;++I)
    {
        auto& Card=ActiveBag.Add_GetRef(CreateJokerInstance("blueprint"));
        Card.Abilities[0].Level=7;
        if (I==4) Card.Abilities.Add(CreateJokerInstance("auto_lube").Abilities[0]);
    }
    ActiveBag.Add(CreateJokerInstance("auto_lube"));
    int32 Visits=0;
    VisitAbilities([&](const FSlatroTrigger& T){ if (T.Source.Id=="auto_lube") ++Visits; });
    NudgesLeft=0;
    UsedNudges=Visits;
    int32 Allowed=0;
    const double T0=FPlatformTime::Seconds();
    for (int32 Frame=0;Frame<32;++Frame)
        for (int32 R=0;R<5;++R) Allowed+=CanNudge(R);
    const double Millis=(FPlatformTime::Seconds()-T0)*1000.;
    UE_LOG(LogTemp,Display,TEXT("SLATRO nudge query frames=32 queries=160 visits=%d ms=%.4f"),Visits,Millis);
    Check(!Allowed && Visits==22409 && Capacity("auto_lube")==Visits,TEXT("bounded Blueprint chain with fused free nudge"));
    --UsedNudges;
    Check(CanNudge(0),TEXT("last free nudge"));
    Boss=BossT::HighVoltage;
    Check(Capacity("auto_lube")==2801 && !CanNudge(0),TEXT("disabled last source and fused copies"));
    for (int32 I=0;I<7;++I)
    {
        Boss=I%2?BossT::HighVoltage:BossT::None;
        ActiveBag.Swap(I,6);
        ActiveBag[I].Abilities[0].Level=I+4;
        int32 Expected=0;
        VisitAbilities([&](const FSlatroTrigger& T)
        {
            if (T.Source.Id=="auto_lube") Expected+=FSlatroDrive::Units(T.Source.Id,T.Source.Level);
        });
        Check(Capacity("auto_lube")==Expected,TEXT("capacity follows reordered and leveled copy paths"));
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO DRIVE ids=%d cases=%d/960 reloads=%d/960 checks=%d failures=%d finiteSpins=%d"),
        Ids,Matrix,Restores,Checks,Failed,Attempts);

    // Reset both RNG and strips for every candidate. Single-spin tests do not
    // reuse the extra draws to simulate later rounds.
    const FName Builds[]={NAME_None,"center_focus","dual_reader","parallel_cpu","forecast_sensor","upper_sensor","variable_bus","island_circuit"};
    for (const FName Build:Builds)
    {
        constexpr int32 Trials=1024;
        TArray<double> Scores;
        int32 Hits=0,Changed=0;
        for (int32 Seed=1;Seed<=Trials;++Seed)
        {
            Dice.Initialize(Seed);
            BeginRun();
            if (!Build.IsNone()) AddCard(Build);
            EnterNode(0);
            if (!Spin()) return false;
            auto Rank=[&]()
            {
                int32 Points=1000*(8-ComboOrder.IndexOfByKey(EvaluatePayline()));
                for(int32 I=0;I<5;++I) Points+=Symbol(ReadFace(I).SymbolId).BaseChips;
                return Points;
            };
            if (Build=="upper_sensor")
            {
                const int32 Before=Rank();
                DriveAction(Build,0,-1);
                if (Rank()<=Before) DriveAction(Build,0,0);
                else ++Changed;
            }
            if (Build=="variable_bus")
            {
                int32 Best=Rank(),Pick=INDEX_NONE;
                for (int32 Candidate=0;Candidate<243;++Candidate)
                {
                    int32 V=Candidate;
                    for (auto& Row:Drive.Rows) {Row=V%3-1;V/=3;}
                    const int32 Result=Rank();
                    if (Result>Best) {Best=Result;Pick=Candidate;}
                }
                Drive.Rows.Init(0,5);
                if (Pick>=0)
                {
                    for (int32 R=0;R<5;++R) {DriveAction(Build,R,Pick%3-1); Pick/=3;}
                    ++Changed;
                }
            }
            if (!Pay()) return false;
            Scores.Add(LastGain);
            Hits+=LastGain>=750;
        }
        Scores.Sort();
        double Mean=0,Var=0;
        for (double X:Scores) Mean+=X/Trials;
        for (double X:Scores) Var+=FMath::Square(X-Mean)/Trials;
        UE_LOG(LogTemp,Display,TEXT("SLATRO DRIVE matched id=%s n=%d mean=%.2f sd=%.2f median=%.1f p99=%.0f max=%.0f hits=%d changes=%d"),
            *Build.ToString(),Trials,Mean,FMath::Sqrt(Var),(Scores[511]+Scores[512])*.5,Scores[1013],Scores.Last(),Hits,Changed);
    }
    return !Failed;
}
#endif
