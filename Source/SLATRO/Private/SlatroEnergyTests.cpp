#include "SlatroGameSubsystem.h"
#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"

bool USlatroGameSubsystem::CheckEnergy()
{
    if (GetWorld() || !bNoSave) return false;
    using P=ESlatroGamePhase;
    using H=ESlatroHook;
    using B=ESlatroBossGimmick;
    using K=ESlatroGear;
    int32 Checks=0,Failed=0,Matrix=0,Restored=0,Ids=0;
    auto Expect=[&](bool Ok,const FString& Name)
    {
        ++Checks;
        if (!Ok)
        {
            ++Failed;
            if (Failed<=32) UE_LOG(LogTemp,Error,TEXT("ENERGY fail %s power=%lld heat=%lld gain=%.3f"),*Name,Energy.Power,Energy.Heat,LastGain);
        }
    };
    auto Reload=[&](int32 Version=USlatroRunSaveGame::CurrentVersion)
    {
        auto* Save=NewObject<USlatroRunSaveGame>();
        Save->Capture(*this);
        Save->Version=Version;
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Save,Bytes)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        bAtMenu=true;
        return ResumeRun();
    };
    auto Ready=[&](FName Id,int32 Level=1,int32 Mode=0)
    {
        Dice.Initialize(202612);
        BeginRun();
        MaxBagSlots=8;
        if (Mode==2) AddCard("blueprint");
        if (!Id.IsNone())
        {
            AddCard(Id);
            auto& List=ActiveBag.Last().Abilities;
            List[0].Level=Level;
            if (Mode) List.Add(CreateJokerInstance("cherry_chip").Abilities[0]);
        }
        EnterNode(0);
        for (auto& Strip:ReelStrips) for (auto& F:Strip) F.SymbolId="lemon";
        TargetScore=1.e80;
        LuckMeter=0;
    };
    auto Fit=[&](int32 Link,K Kind)
    {
        Gears.Links[Link].Kind=Kind;
        ++Gears.Earned[int32(Kind)];
    };
    auto Pay=[&]()
    {
        NextNudge=0;
        if (!Settle() || Settle()) return false;
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        if (!bScoreCommitted || Settle()) return false;
        FinishScore();
        return true;
    };
    const int32 Single[]={1,1,1,2,2,2,3,3,3,4},Pair[]={2,2,2,3,3,4,4,5,5,6};
    const int32 Five[]={5,6,7,8,9,10,12,14,16,20},Ten[]={10,12,14,16,18,21,24,28,32,40};
    const int32 Scarce[]={1,1,1,1,2,2,2,2,2,3};
    auto Close=[](double A,double X){return FMath::Abs(A-X)<.00001*FMath::Max(1.,X);};
    auto Round=[](double X){return FMath::RoundToDouble(X*100.)/100.;};
    for (FName Id:Jokers->GetRowNames())
    {
        if (!FSlatroEnergy::Owns(Id)) continue;
        ++Ids;
        for (int32 L=1;L<=10;++L)
        for (int32 Mode=0;Mode<3;++Mode)
        {
            Ready(Id,L,Mode);
            const int32 M=Mode==2?2:1,I=L-1;
            const double V=EffectiveLevel(L);
            const FString Label=FString::Printf(TEXT("%s L%d M%d"),*Id.ToString(),L,Mode);
            Expect(EnergyVisible() && !Describe(Id,L).Contains(TEXT("{")),Label+TEXT(" description"));
            if (Mode==2)
            {
                Boss=B::HighVoltage;
                Expect(!HasDrive(Id),Label+TEXT(" blocked"));
                Boss=B::None;
            }
            if (Id=="friction_gear") {Fit(0,K::Sync); Fit(1,K::Reverse); Fit(2,K::Accelerate);}
            if (Id=="power_bank" || Id=="heat_bank" || Id=="super_bank")
            {
                Energy.Power=Energy.Heat=101;
                TargetScore=1;
            }
            if (Id=="power_amp" || Id=="power_chip" || Id=="discharge") Energy.Power=4;
            if (Id=="electric_motor") Energy.Power=10*M;
            if (Id=="electric_control") Energy.Power=5*M;
            if (Id=="overvoltage" || Id=="compound_plant") {AddCard("electric_control"); Energy.Power=5;}
            if (Id=="cooling_turbine" || Id=="immortal_engine") {AddCard("cooling_fan"); Energy.Heat=10;}
            if (Id=="heat_amp") Energy.Heat=29;
            if (Id=="thermo_gen") Energy.Heat=14;
            if (Id=="cooling_fan") Energy.Heat=10*M;
            if (Id=="overclock") Energy.Heat=20*M;
            if (Id=="runaway") Energy.Heat=50;
            if (Id=="critical_mass") Energy.Heat=101;
            if (!Spin()) return false;
            if (Id=="nudge_gen" || Id=="friction_gear")
            {
                NextNudge=0;
                if (!NudgeReel(2,1)) return false;
            }
            if (!Pay()) return false;
            auto& Owner=ActiveBag[Mode==2?1:0];
            bool Ok=false;
            if (Id=="micro_gen" || Id=="nudge_gen") Ok=Energy.Power==Pair[I]*M;
            if (Id=="reel_gen") Ok=Energy.Power==5*Single[I]*M;
            if (Id=="jackpot_gen") Ok=Energy.Power==Ten[I]*M;
            if (Id=="power_bank") Ok=Energy.Power==101*(50+5*I)/100 && !Energy.Heat;
            if (Id=="heat_bank") Ok=Energy.Heat==101*(50+5*I)/100 && !Energy.Power;
            if (Id=="super_bank") Ok=Energy.Power==101 && !Energy.Heat && Close(Display.Chips,240+10*(V-1)*M) && Close(LastGain,FMath::RoundToDouble((240+10*(V-1)*M)*12));
            if (Id=="power_amp") Ok=Close(Display.Mult,12+8*V*M) && Energy.Power==4;
            if (Id=="power_chip") Ok=Close(Display.Chips,240+60*V*M) && Energy.Power==4;
            if (Id=="electric_motor") Ok=SpinsLeft==3+Scarce[I]*M && Drive.Refunds==Scarce[I]*M && !Energy.Power;
            if (Id=="electric_control") Ok=NudgesLeft==4+Pair[I]*M && !Energy.Power;
            if (Id=="discharge") Ok=!Energy.Power && Energy.Spent==4 &&
                Close(Display.Mult,12.*FMath::Pow(1.+Round(.08*V),double(4*M)));
            if (Id=="compound_plant") Ok=Owner.Abilities[0].StoredMult==Single[I] && !Energy.Power;
            if (Id=="heat_gen") Ok=Energy.Heat==Five[I]*M;
            if (Id=="friction_gear") Ok=Energy.Heat==3*Pair[I]*M && UsedNudges==1;
            if (Id=="overvoltage") Ok=Energy.Heat==5*Single[I]*M && !Energy.Power;
            if (Id=="heat_amp") Ok=Close(Display.Mult,12.*FMath::Pow(1.+Round(.1*V),double(2*M)));
            if (Id=="thermo_gen") Ok=Energy.Power==2*Single[I]*M && Energy.Heat==14;
            if (Id=="cooling_fan") Ok=!Energy.Heat && Close(Display.Chips,240+100*V*M);
            if (Id=="cooling_turbine") Ok=!Energy.Heat && Energy.Power==10*Single[I]*M;
            if (Id=="overclock") Ok=!Energy.Heat && Display.Chips==240+60*Scarce[I]*M;
            if (Id=="runaway") Ok=Close(Display.Mult,12.*FMath::Pow(1.+Round(.25*V),double(5*M)));
            if (Id=="immortal_engine") Ok=Close(Display.Mult,12.*FMath::Pow(1.+.1*V,double(M)));
            if (Id=="critical_mass") Ok=!Energy.Heat && Close(Display.Mult,12.*FMath::Pow(1.+Round(2*V),double(M)));
            Expect(Ok,Label+TEXT(" payout")); Matrix+=Ok;
            const auto SavedEnergy=Energy;
            const auto Ability=Owner.Abilities[0];
            const int32 Before=SpinsLeft;
            const bool Resumed=Reload() && SavedEnergy.Power==Energy.Power && SavedEnergy.Heat==Energy.Heat &&
                SpinsLeft==Before && !Settle() && ActiveBag[Mode==2?1:0].IsFused()==(Mode!=0) &&
                ActiveBag[Mode==2?1:0].Abilities[0].Level==L &&
                ActiveBag[Mode==2?1:0].Abilities[0].StoredMult==Ability.StoredMult;
            Restored+=Resumed;
            Expect(Resumed,Label+TEXT(" reload"));
            if (Id=="compound_plant") Expect(Spin() && Energy.Power==Single[I]*M,Label+TEXT(" next spin"));
        }
    }
    Expect(Ids==24 && Matrix==720 && Restored==720,TEXT("all ids"));
    Ready("electric_motor",10,2);
    AddCard("jackpot_gen"); AddCard("parallel_cpu"); AddCard("overclock");
    ActiveBag[2].Abilities[0].Level=10;
    int32 Count=0;
    while (Phase==P::Ready && Count<40)
    {
        ++Count;
        if (!Spin() || !Pay() || (SpinsLeft>0 && !Reload())) return false;
    }
    Expect(Count==28 && !SpinsLeft && !Drive.Refunds,TEXT("infinite fuel does not chain refunded spins"));
    Ready(NAME_None);
    Expect(!EnergyVisible() && Spin() && Pay() && LastGain==2880,TEXT("no-resource default"));
    Ready("electric_control");
    AddCard("overvoltage");AddCard("cooling_fan"); AddCard("cooling_turbine"); AddCard("thermo_gen");
    Energy.Power=5;Energy.Heat=5;
    Expect(Spin() && Pay() && Energy.Power==12 && Energy.Heat==0 && Energy.Spent==5 &&
        Energy.Cooled==10 && NudgesLeft==6 && ScoredSpinsThisRound==1,TEXT("one conversion wave"));
    Expect(Spin() && ToggleEnergy("electric_control") && Reload() &&
        Energy.Paused.Contains("electric_control") && Pay() && Energy.Power==12 && !Energy.Spent &&
        !ToggleEnergy("micro_gen"),TEXT("opt out survives reload"));
    Ready("critical_mass");
    AddCard("runaway"); AddCard("cooling_fan");
    Energy.Heat=99;
    Expect(Spin() && ToggleEnergy("cooling_fan") && Pay() && Energy.Heat==99,TEXT("below critical"));
    Energy.Heat=100;
    Expect(Spin() && Pay() && Energy.Cooled==100 && !Energy.Heat,TEXT("exact threshold"));
    Ready("electric_control"); AddCard("discharge"); Energy.Power=8;
    Expect(Spin() && Pay() && Energy.Spent==8 && NudgesLeft==6 &&
        Close(Display.Mult,12.*FMath::Pow(1.08,3.)),TEXT("partial debit before discharge"));
    Ready("discharge"); AddCard("electric_control"); Energy.Power=8;
    Expect(Spin() && Pay() && Energy.Spent==8 && NudgesLeft==4 &&
        Close(Display.Mult,12.*FMath::Pow(1.08,8.)),TEXT("early discharge empties controller"));
    Ready("cooling_fan"); AddCard("critical_mass"); AddCard("cooling_turbine"); Energy.Heat=110;
    Expect(Spin() && Pay() && Energy.Cooled==110 && Energy.Power==110 && LastGain==8640,
        TEXT("critical release before partial coolers, single turbine payout"));
    Ready("reel_gen"); AddCard("overclock"); AddCard("heat_gen"); Energy.Heat=15;
    Expect(Spin() && Pay() && Energy.Power==5 && Energy.Heated==5 && Energy.Cooled==20 &&
        !Energy.Heat && LastGain==3600,TEXT("extra reads pay chips without recharging"));
    Ready("electric_motor"); Energy.Power=9;
    Expect(Spin() && Pay() && SpinsLeft==3 && Energy.Power==9,TEXT("insufficient power costs nothing"));
    Ready("heat_amp"); Energy.Heat=200; Energy.Power=30; TargetScore=1;
    Expect(Spin() && Pay() && !Energy.Heat && !Energy.Power,TEXT("no retention by default"));
    Ready("reel_gen");AddCard("chain_reactor");AddCard("parallel_cpu");
    Boss=B::EdgeLock;
    Expect(Spin() && Pay() && Energy.Power==3,TEXT("one payout per scoring reel, not per repeated face"));
    Ready("reel_gen"); Boss=B::StaticNoise;
    Expect(Spin() && Pay() && Energy.Power==4,TEXT("noise not paid"));
    Ready("classic");AddCard("micro_gen");Boss=B::HighVoltage;
    Expect(Spin() && !Energy.Power,TEXT("unpowered last owner"));
    Ready("conversion_dynamo",1,2);
    for (int32 R:{0,2}) for (auto& F:ReelStrips[R]) F.bWild=true;
    Expect(Spin() && ChooseWild(0,"seven") && ChooseWild(0,"bell") && ChooseWild(2,"diamond") &&
        ChooseWild(2,NAME_None) && ChooseWild(2,"seven") && !Energy.Power && Reload() && !Energy.Power &&
        Pay() && Energy.Power==12 && Reload() && Energy.Power==12,TEXT("two final WILD cells times two owners"));
    Ready("gear_dynamo",1,2);
    AddCard("friction_gear"); AddCard("nudge_gen");
    Fit(0,K::Generator); Fit(1,K::Reverse); Fit(2,K::Accelerate); Fit(3,K::Clutch);
    int32 RootCount=0,Payments=0;
    uint64 Root=0;
    const auto Trace=Machine.OnTrace.AddLambda([&](const FSlatroMachineEvent& Event,ESlatroTrace Kind,const FSlatroEffectSource&)
    {
        if (Kind!=ESlatroTrace::Event) return;
        if (Event.Hook==H::NudgeUsed) {++RootCount;Root=Event.Root;}
        if (Event.Hook==H::PowerProduced || Event.Hook==H::HeatGenerated)
        {
            ++Payments;
            Expect(Root && Event.Root==Root && Event.Parent==Root && Event.Amount>0,TEXT("ledger provenance"));
        }
    });
    const bool Moved=Spin() && NudgeReel(2,1);
    Machine.OnTrace.Remove(Trace);
    Expect(Moved && RootCount==1 && Payments==4 && Energy.Power==9 && Energy.Heat==6 &&
        Drive.Linked==3 && NudgesLeft==3 && Reload() && Energy.Power==9 && Energy.Heat==6,TEXT("one cause and three links"));
    Expect(Reload(9) && !Energy.Power && !Energy.Heat && Drive.Linked==3,TEXT("v9 preserves existing registers only"));
    Ready("gear_dynamo");AddCard("friction_gear");
    Fit(0,K::Replica);Fit(1,K::Replica);
    Expect(Spin() && Energy.Power==2 && Energy.Heat==4,TEXT("two linked replica stops"));
    Ready("heat_gen"); AddCard("heat_amp"); Energy.Heat=11;
    Expect(Spin() && Pay() && Energy.Heat==16 && Reload() && Energy.Heat==16,TEXT("non-consuming heat remains"));
    for (FName Id:{FName("heat_amp"),FName("discharge")})
    {
        Ready(Id);
        const int64 Amount=Id=="heat_amp"?100000:10000;
        (Id=="heat_amp"?Energy.Heat:Energy.Power)=Amount;
        if (!Spin()) return false;
        const FString Tip=CircuitPreview(ActiveBag[0].Abilities[0],0);
        const double Factor=ResourceEffect(Id,1,Amount);
        UE_LOG(LogTemp,Display,TEXT("SLATRO extreme %s finite=%d tip=%s"),*Id.ToString(),FMath::IsFinite(Factor),*Tip);
        Expect(FMath::IsFinite(Factor) && !Tip.IsEmpty() && !Tip.Contains(TEXT("inf")) && !Tip.Contains(TEXT("nan")),
            TEXT("finite extreme resource preview"));
        Expect(Pay() && LastGain==TNumericLimits<double>::Max() && FMath::IsFinite(Display.AppliedFactor) &&
            !Queue.ContainsByPredicate([](const auto& Step){return !FMath::IsFinite(Step.AppliedFactor);}) && Reload() &&
            RoundScore==LastGain,TEXT("extreme factor, playback and saved payout"));
    }
    BeginRun();
    Expect(!Energy.Power && !Energy.Heat && Energy.Paused.IsEmpty(),TEXT("new run"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO ENERGY ids=%d effects=%d/720 restored=%d/720 checks=%d failed=%d finite=%d"),
        Ids,Matrix,Restored,Checks,Failed,Count);

    // Three equal-time spins per build. Fixed native stops and equal budgets,
    // no shop, no nudge, no scoring target reached. Observe build-up by spin.
    struct FSample {const TCHAR* Name;TArray<FName> Cards;};
    const TArray<FSample> Samples={
        {TEXT("empty"),{}},
        {TEXT("power"),{"micro_gen","power_amp"}},
        {TEXT("heat"),{"heat_gen","heat_amp"}},
        {TEXT("conversion"),{"heat_gen","cooling_fan","cooling_turbine","power_chip"}},
        {TEXT("discharge"),{"micro_gen","reel_gen","discharge"}},
        {TEXT("cycle"),{"micro_gen","reel_gen","electric_control","overvoltage","cooling_fan","cooling_turbine","power_chip"}}};
    TArray<TArray<int32>> Baseline;
    for (const FSample& Sample:Samples)
    {
        TArray<double> Scores;
        double Means[3]={};
        int32 Hits=0,Index=0;
        for (int32 Seed=1;Seed<=512;++Seed)
        {
            Dice.Initialize(Seed); BeginRun();MaxBagSlots=8;
            for (FName Id:Sample.Cards) AddCard(Id);
            EnterNode(0); TargetScore=1.e30;
            double Gain=0;
            for (int32 R=0;R<3;++R)
            {
                if (!Spin()) return false;
                if (Sample.Cards.IsEmpty()) Baseline.Add(ReelIndices);
                else if (ReelIndices!=Baseline[Index]) return false;
                ++Index;
                if (!Pay()) return false;
                Gain+=LastGain;Means[R]+=LastGain/512.;
            }
            Hits+=Gain>=3000;
            Scores.Add(Gain);
        }
        Scores.Sort();
        const double Mean=Means[0]+Means[1]+Means[2];
        double Var=0;
        for (double X:Scores) Var+=FMath::Square(X-Mean)/512.;
        UE_LOG(LogTemp,Display,TEXT("SLATRO ENERGY matched %s n=512 mean=%.2f variance=%.2f median=%.1f p99=%.0f max=%.0f hits=%d growth=%.2f/%.2f/%.2f"),
            Sample.Name,Mean,Var,(Scores[255]+Scores[256])*.5,Scores[506],Scores.Last(),Hits,Means[0],Means[1],Means[2]);
    }
    return !Failed;
}
#endif
