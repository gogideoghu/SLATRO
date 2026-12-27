#include "SlatroGameSubsystem.h"

#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"

// Synthetic bindings exist only for the lifetime of this worldless test.
// Exercise real inputs, the score queue and SaveGame serialization.
bool USlatroGameSubsystem::CheckMachine()
{
    using H=ESlatroHook;
    using C=ESlatroCause;
    using E=FSlatroMachineEvent;
    using S=FSlatroEffectSource;
    using M=FSlatroMachine;
    using P=ESlatroGamePhase;
    if (!bNoSave || GetWorld()) return false;
    int32 Checks=0,Failures=0;
    auto Expect=[&](bool Ok,const TCHAR* Label)
    {
        ++Checks;
        if (!Ok) {++Failures; UE_LOG(LogTemp,Error,TEXT("SLATRO machine FAIL %s"),Label);}
    };
    TArray<E> Events;
    TArray<S> Activations,Bonuses;
    int32 Cycles=0,Duplicates=0;
    const auto Trace=Machine.OnTrace.AddLambda([&](const E& Event,ESlatroTrace Kind,const S& Source)
    {
        if (Kind==ESlatroTrace::Event) Events.Add(Event);
        if (Kind==ESlatroTrace::CycleBlocked) ++Cycles;
        if (Kind==ESlatroTrace::DuplicateBlocked) ++Duplicates;
        if (Kind==ESlatroTrace::ScoreEffect && Event.Hook==H::ClearBonuses) Bonuses.Add(Source);
        if (Kind==ESlatroTrace::MachineEffect && Event.Hook==H::BeforeSpin) Activations.Add(Source);
    });
    auto Previous=MoveTemp(Machine.Handlers);
    ON_SCOPE_EXIT
    {
        Machine.OnTrace.Remove(Trace);
        Machine.Handlers=MoveTemp(Previous);
    };
    auto Count=[&](H Hook)
    {
        int32 N=0;
        for (const E& Event:Events) N+=Event.Hook==Hook;
        return N;
    };
    auto First=[&](H Hook){return Events.IndexOfByPredicate([&](const E& Event){return Event.Hook==Hook;});};
    auto Save=[&]()
    {
        auto* Data=NewObject<USlatroRunSaveGame>();
        Data->Capture(*this);
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Data,Bytes)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        bAtMenu=true;
        return ResumeRun();
    };
    auto Drain=[&]()
    {
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        Expect(bScoreCommitted,TEXT("score commits"));
    };

    int32 Productions=0,Subscriptions=0,ChildMoves=0,Heat=0,NudgeCharges=0;
    auto CountNudgeCharge=[&](const USlatroGameSubsystem&,const E& Event,const S&,M& Bus)
    {
        if (Event.Cause==C::Nudge)
            Bus.Transfer(H::HeatGenerated,1,[&](){++NudgeCharges;return true;});
    };
    for (H Hook:{H::NudgeUsed,H::ReelMoved,H::SymbolCommitted}) Machine.Bind(Hook,"piggy_bank",CountNudgeCharge);
    auto Producer=[&](const USlatroGameSubsystem& G,const E&,const S& Source,M& Bus)
    {
        Expect(G.SpinsLeft==4 && !Spin(),TEXT("before spin precedes debit and rejects reentry"));
        Bus.Transfer(H::PowerProduced,Source.Level,[&]()
        {
            ++Productions;
            return Bus.SetRegister("test",Source.Level);
        });
        Expect(!Bus.Transfer(H::PowerProduced,1,[&](){++Productions;return true;}),TEXT("no double payment"));
    };
    Expect(Machine.Bind(H::BeforeSpin,"classic",Producer) && !Machine.Bind(H::BeforeSpin,"classic",Producer),
        TEXT("one registration per ability per hook"));
    Machine.Bind(H::PowerProduced,"piggy_bank",[&](const auto&,const E& Event,const S&,M& Bus)
    {
        Expect(Event.Amount==2 && Event.Origin.Id=="classic",TEXT("preserve source and level"));
        Bus.Transfer(H::HeatGenerated,1,[&](){++Heat;return true;});
    });
    Machine.Bind(H::HeatGenerated,"classic",[&](const auto&,const E&,const S&,M&){++Subscriptions;});
    Machine.Bind(H::NudgeUsed,"center_amp",[](const auto&,const E& Event,const S&,M& Bus)
    {
        Bus.SignalGear(2,Event.Direction);
    });
    Machine.Bind(H::GearLinked,"lemon_battery",[&](const auto&,const E& Event,const S&,M& Bus)
    {
        Expect(!Bus.Transfer(H::HeatConsumed,1,[](){return false;}),TEXT("failed mutation does not publish"));
        Bus.Transfer(H::PowerConsumed,1,[](){return true;});
        Bus.Transfer(H::HeatConsumed,1,[&]()
        {
            if (!Bus.MoveReel(Event.Reel,Event.Direction)) return false;
            ++ChildMoves;
            return true;
        });
    });
    auto PerFace=[&](const USlatroGameSubsystem&,const E&,const S&,M& Bus)
    {
        Expect(!Bus.MoveReel(0,1) && !Settle(),TEXT("score plan rejects movement and recursive settlement"));
        Bus.Transfer(H::PowerProduced,1,[&](){++Productions;return true;});
    };
    Machine.Bind(H::SymbolScored,"center_amp",PerFace);
    Machine.Bind(H::SymbolRetriggered,"center_amp",PerFace);

    Dice.Initialize(701);
    BeginRun();
    AddCard("blueprint");
    ActiveBag[0].Abilities[0].Level=2;
    const FGuid Owner=AddCard("classic");
    auto& Circuits=ActiveBag[1].Abilities;
    Circuits[0].Level=2;
    for (FName Id:{"lemon_battery","piggy_bank"}) Circuits.Add(CreateJokerInstance(Id).Abilities[0]);
    AddCard("center_amp");
    for (auto& Strip:ReelStrips) for (auto& Face:Strip) Face.SymbolId="lemon";
    if (!EnterNode(0) || !Spin()) return false;
    FinishSpin();
    Expect(Count(H::BlindStarted)==1 && First(H::BlindStarted)==0 && First(H::BeforeSpin)==1 &&
        Count(H::BeforeSpin)==1 && Count(H::ReelMoved)==5 && Count(H::SpinEnded)==1 &&
        First(H::ReelMoved)<First(H::SpinEnded) && Count(H::SymbolCommitted)==0,TEXT("one stop per reel, unchanged faces"));
    Expect(Activations.Num()==3 && Activations[0].Card==Owner && Activations[0].Copied() &&
        Activations[0].Slot==0 && Activations[1].Visit>Activations[0].Visit && !Activations[2].Copied() &&
        Activations[2].AbilityIndex==0 && Activations[2].Level==2,TEXT("copy provenance in bag order"));
    Expect(Productions==1 && Heat==1 && Subscriptions==0 && Cycles>0 && Duplicates>0 &&
        Count(H::PowerProduced)==1 && Count(H::HeatGenerated)==1,TEXT("A to B to A stops, fused B is distinct"));
    const int32 Center=ReelIndices[2];
    ReelStrips[0][(ReelIndices[0]+1)%12].SymbolId="bell";
    Expect(!NudgeReel(-1,1) && NudgeReel(0,1),TEXT("accepted nudge only"));
    Expect(NudgeCharges==1 && ChildMoves==1 && ReelIndices[2]==(Center+1)%12 && NudgesThisSpin==1 && NudgesLeft==3 &&
        Count(H::NudgeUsed)==1 && Count(H::GearLinked)==1 && Count(H::ReelMoved)==7 &&
        Count(H::PowerConsumed)==1 && Count(H::HeatConsumed)==1 && Count(H::SymbolCommitted)==1,
        TEXT("one linked move, one payment, unchanged input cost"));
    OwnedTickets.Add("poly_beam");
    Expect(UseTicket(0) && Events.Last().Cause==C::Ticket && Events.Last().Detail=="poly_beam",
        TEXT("ticket commits enhancement"));
    for (int32 R=0;R<5;++R)
    {
        auto& Face=ReelStrips[R][ReelIndices[R]];
        Face.SymbolId="lemon"; Face.EnhancementId=NAME_None;
    }
    ShowPreview();
    NextNudge=0;
    const auto Prior=Machine.Snapshot();
    const int32 Seen=Events.Num();
    if (!Save()) return false;
    Expect(Phase==P::Nudging && Events.Num()==Seen && Prior.Sequence==Machine.Snapshot().Sequence &&
        Machine.Snapshot().SpinId==Prior.SpinId && Machine.Snapshot().Registers.FindRef("test")==2 &&
        NudgesThisSpin==1 && ActiveBag[1].InstanceUid==Owner,TEXT("pending v6 spin resumes without hook replay"));
    SavedRun->Machine.SpinId=Prior.Sequence+1;
    Expect(!SavedRun->CanRestore(*this),TEXT("reject impossible causal parent"));

    // No synthetic generation on the nested fixture during score repeats.
    Machine.Handlers.Remove(H::PowerProduced);
    if (!Settle()) return false;
    FinishScore();
    Expect(Phase==P::Scoring && !Settle(),TEXT("early finish rejected"));
    Drain();
    const uint64 Sequence=Machine.Snapshot().Sequence;
    AdvanceScore();
    BuildQueue();
    // Jackpot + 6 lemon faces, three activations of +5 per face and three Lv2 classics.
    Expect(LastGain==32810 && RoundScore==LastGain && ScoredSpinsThisRound==1 &&
        Machine.Snapshot().Sequence==Sequence,TEXT("duplicate advance does not award twice"));
    FinishScore();
    const int32 Wallet=Gold;
    FinishScore();
    Expect(Phase==P::Reward && Wallet==25 && Gold==Wallet && Cleared==1 && Bonuses.Num()==3 &&
        Bonuses[0].Card==Owner && Bonuses[0].AbilityIndex==2,TEXT("intentional copies pay once each"));
    Expect(Count(H::SymbolScored)==5 && Count(H::SymbolRetriggered)==1 && Productions==7 &&
        Count(H::ScoreStarted)==1 && Count(H::EndModifiers)==1 && Count(H::ScoreEnded)==1 &&
        First(H::ScoreStarted)<First(H::SymbolScored) && First(H::SymbolScored)<First(H::SymbolRetriggered) &&
        First(H::SymbolRetriggered)<First(H::EndModifiers) && First(H::EndModifiers)<First(H::ClearBonuses) &&
        First(H::ClearBonuses)<First(H::ScoreEnded) && First(H::ScoreEnded)<First(H::BlindEnded) &&
        Count(H::BlindEnded)==1 && Events.Last().bWon,TEXT("ordered score and separate repeat roots"));
    uint64 Last=0;
    for (const auto& Event:Events)
    {
        Expect(Event.Id>Last && Event.Parent<Event.Id && Event.Root<=Event.Id &&
            (!Event.Parent || Events.ContainsByPredicate([&](const E& Item){return Item.Id==Event.Parent;})),
            TEXT("strict order and known parent"));
        if (Event.Hook==H::SymbolRetriggered)
            Expect(Event.Reel==2 && Event.Origin.Id=="center_amp" && Event.Repeat==1,TEXT("repeat origin"));
        Last=Event.Id;
    }

    Events.Reset();
    BeginRun();
    Expect(!Machine.Snapshot().Sequence && Machine.Snapshot().Registers.IsEmpty(),TEXT("new run clears machine"));
    EnterNode(0);
    AddCard("chip_starter");
    AddCard("classic");
    Boss=ESlatroBossGimmick::HighVoltage;
    Spin();
    Expect(Productions==7 && Count(H::BeforeSpin)==1,TEXT("disabled last cartridge has no machine effects"));
    Boss=ESlatroBossGimmick::None;
    SavedRun=NewObject<USlatroRunSaveGame>();
    SavedRun->Capture(*this);
    SavedRun->Version=5;
    SavedRun->Machine.Registers.Add("test",99);
    bAtMenu=true;
    Expect(ResumeRun() && Phase==P::Nudging && !Machine.Snapshot().Sequence &&
        Machine.Snapshot().Registers.IsEmpty(),TEXT("v5 pending spin defaults safely"));
    TargetScore=1e12;
    SpinsLeft=0;
    if (!Settle()) return false;
    Drain();
    FinishScore();
    Expect(Phase==P::GameOver && Count(H::BlindEnded)==1 && !Events.Last().bWon,TEXT("loss closes blind once"));

    Events.Reset();
    BeginRun();
    Phase=P::Workshop;
    Gold=50;
    Expect(EditReel(0,0,"replace","lemon") && !EditReel(0,0,"replace","lemon") &&
        EditReel(0,1,"add","bell") && EditReel(0,2,"cut",NAME_None) && Count(H::SymbolCommitted)==3 &&
        Events.Last().After.SymbolId.IsNone(),TEXT("workshop only publishes committed changes"));
    Phase=P::Event;
    ActiveEventStations={"overclock_bench"};
    Expect(ChooseEvent("overclock_bench",1,{}) && Count(H::SymbolCommitted)==5 && Events.Last().Cause==C::Station,
        TEXT("two station upgrades"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO machine checks=%d failed=%d blocked cycles=%d duplicates=%d"),
        Checks,Failures,Cycles,Duplicates);
    return !Failures;
}
#endif
