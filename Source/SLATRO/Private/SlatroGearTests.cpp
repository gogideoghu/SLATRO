#include "SlatroGameSubsystem.h"

#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"

bool USlatroGameSubsystem::CheckGears()
{
    using K=ESlatroGear;
    using P=ESlatroGamePhase;
    using B=ESlatroBossGimmick;
    using H=ESlatroHook;
    using E=FSlatroMachineEvent;
    using C=ESlatroCause;
    if (!bNoSave || GetWorld()) return false;
    int32 Checks=0,Errors=0;
    auto Check=[&](bool Ok,const TCHAR* Label)
    {
        ++Checks;
        if (!Ok) { ++Errors; UE_LOG(LogTemp,Error,TEXT("SLATRO gear failed %s"),Label); }
    };
    TArray<E> Events;
    const auto Handle=Machine.OnTrace.AddLambda([&](const E& Event,ESlatroTrace T,const FSlatroEffectSource&)
    {
        if (T==ESlatroTrace::Event) Events.Add(Event);
    });
    auto Previous=MoveTemp(Machine.Handlers);
    ON_SCOPE_EXIT { Machine.OnTrace.Remove(Handle); Machine.Handlers=MoveTemp(Previous); };
    auto Count=[&](H Type)
    {
        int32 N=0;
        for (const auto& Event:Events) N+=Event.Hook==Type;
        return N;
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
    auto Fit=[&](TArray<K> Types)
    {
        Gears=FSlatroGearTrain{};
        for (int32 I=0;I<Types.Num();++I)
        {
            Gears.Links[I].Kind=Types[I];
            if (Types[I]!=K::None) ++Gears.Earned[int32(Types[I])];
        }
    };
    auto Reset=[&]()
    {
        Dice.Initialize(401);
        BeginRun(); EnterNode(0); Spin();
        TargetScore=1.e9;
        ReelIndices={0,6,8,10,12};
        for (int32 R=0;R<5;++R)
        {
            ReelStrips[R].SetNum(5+2*R);
            for (auto& Face:ReelStrips[R]) Face.SymbolId="lemon";
        }
        Events.Reset();
    };
    auto Step=[&](int32 R,int32 Direction){ NextNudge=0; return NudgeReel(R,Direction); };
    auto Drain=[&]()
    {
        for (int32 I=0;I<Queue.Num()+3 && !bScoreCommitted;++I) AdvanceScore();
        FinishScore();
    };
    Reset();
    Fit({K::Sync,K::Reverse,K::Accelerate,K::Clutch});
    ReelStrips[2][8].bWild=true;
    AddCard("lemon_battery");
    if (!ChooseWild(2,"seven")) return false;
    const int32 Nudges=NudgesLeft, Previews=GearPreviews, Saves=GearSaveRequests;
    Events.Reset();
    if (!Step(2,1) || Events.IsEmpty()) return false;
    const uint64 Root=Events[0].Id;
    const TArray<int32> Expected={4,5,0,1,12};
    Check(ReelIndices==Expected && NudgesLeft==Nudges-1 && UsedNudges==1 && NudgesThisSpin==1 &&
        Count(H::NudgeUsed)==1 && Count(H::ReelMoved)==4 && Count(H::GearLinked)==3 &&
        GearPreviews==Previews+1 && GearSaveRequests==Saves+1 && Events[0].LinkedMask==7,
        TEXT("unequal strips, one nudge, preview and snapshot request"));
    uint64 Stops[5]={}, Links[4]={};
    for (const auto& Event:Events)
    {
        Check(Event.Root==Root,TEXT("shared transaction"));
        if (Event.Hook==H::GearLinked)
        {
            Check(Event.Link>=0 && Event.SourceReel>=0 && Event.Parent==Stops[Event.SourceReel] &&
                !Links[Event.Link],TEXT("unique link and source move"));
            if (Event.Link>=0) Links[Event.Link]=Event.Id;
        }
        if (Event.Hook==H::ReelMoved)
        {
            Check(!Stops[Event.Reel] && Event.To==Expected[Event.Reel] &&
                Event.Parent==(Event.Link<0?Root:Links[Event.Link]) &&
                Event.Direction==(Event.Reel==3?2:Event.Reel==2?1:-1),TEXT("unique destination and distance"));
            Stops[Event.Reel]=Event.Id;
            UE_LOG(LogTemp,Display,TEXT("SLATRO GEAR root=%llu move=%llu parent=%llu R%d from=%d to=%d steps=%d"),
                Root,Event.Id,Event.Parent,Event.Reel+1,Event.From,Event.To,Event.Direction);
        }
    }
    Check(Hand=="jackpot" && !Cell(2).bWild && WildSelections.FindRef(42)=="seven",TEXT("chosen WILD off row"));
    const auto Preview=Display;
    if (!Reload()) return false;
    Check(Hand=="jackpot" && Display.Chips==Preview.Chips && Display.Mult==Preview.Mult &&
        ReelIndices==Expected && WildSelections.Num()==1 && !Gears.Links[3].bEngaged && NudgesLeft==Nudges-1,
        TEXT("immediate reload retains preview, clutch, remaining nudge and WILD"));
    if (!Settle()) return false;
    Drain();
    const double Paid=RoundScore;
    Check(Paid==240.*37. && !Settle() && ScoredSpinsThisRound==1,TEXT("post-load settlement"));
    Reset(); Fit({K::Sync,K::Reverse,K::Accelerate,K::Clutch});
    AddCard("lemon_battery");
    ReelStrips[2][8].bWild=true; ChooseWild(2,"seven");
    Step(2,1); NextNudge=0;
    if (!Settle()) return false;
    Drain();
    Check(RoundScore==Paid,TEXT("uninterrupted score parity"));
    Reset(); Fit({K::Sync,K::Reverse,K::Accelerate,K::Clutch});
    Check(ToggleClutch(3) && Reload() && Gears.Links[3].bEngaged && Step(2,1) &&
        ReelIndices==TArray<int32>({4,5,0,1,0}) && Count(H::ReelMoved)==5,TEXT("all five, clutch closes"));
    Check(Step(2,-1) && ReelIndices==TArray<int32>({0,6,8,10,12}),TEXT("inverse direction wraps"));
    Phase=P::Ready;
    Check(!ToggleClutch(3) && Spin() && !Gears.Links[3].bEngaged,TEXT("clutch resets at spin"));
    Reset(); Fit({K::Sync,K::Reduce,K::Reverse,K::Sync});
    Check(Step(1,-1) && Gears.Links[1].bHalf && ReelIndices[2]==8 && Reload() &&
        Gears.Links[1].bHalf && Step(2,1) && ReelIndices[1]==6 && ReelIndices[0]==0 &&
        !Gears.Links[1].bHalf,TEXT("shared half-step persists and second direction wins"));
    Reset(); Fit({K::Sync,K::Reverse,K::Accelerate,K::Sync});
    Boss=B::LockedReel;
    Check(!Step(2,1) && Step(1,-1) && ReelIndices==TArray<int32>({4,5,8,10,12}) &&
        Count(H::ReelMoved)==2 && NudgesLeft==3,TEXT("locked reel splits both sides"));
    Check(Step(4,-1) && ReelIndices==TArray<int32>({4,5,8,9,11}),TEXT("lock blocks from right"));
    Fit({K::Replica,K::Replica,K::Replica,K::Replica});
    ReelIndices={4,0,2,10,0};
    CopyGearStops();
    Check(ReelIndices==TArray<int32>({4,5,2,10,11}),TEXT("locked replica stop"));
    Boss=B::None;
    CopyGearStops();
    Check(ReelIndices==TArray<int32>({4,5,6,7,8}),TEXT("proportional copy chain"));
    Check(Step(4,1) && ReelIndices==TArray<int32>({4,5,6,7,9}),TEXT("same target stops propagation"));
    Reset(); Fit({K::Replica,K::Replica,K::Replica,K::Replica});
    Phase=P::Ready;
    if (!Spin()) return false;
    Check(Count(H::GearLinked)==4 && Count(H::ReelMoved)==5,TEXT("copy spin emits five final stops"));
    for (int32 R=1;R<5;++R)
        Check(ReelIndices[R]==ReelIndices[R-1]*(5+2*R)/(3+2*R),TEXT("proportional final spin"));
    Reset(); Fit({K::Generator,K::Generator,K::Sync,K::Generator});
    AddCard("classic");
    int32 Credits=0;
    Machine.Bind(H::NudgeUsed,"classic",[&](const auto&,const E& Input,const auto&,FSlatroMachine& Bus)
    {
        Check(!Bus.MoveReel(4,1) && !NudgeReel(0,1) && !Settle(),TEXT("nested move, input and settle blocked"));
        int64 Amount=0;
        for (int32 I=0;I<4;++I) Amount+=(Input.GeneratorMask>>I)&1;
        for (int32 Try=0;Try<2;++Try)
            Bus.Transfer(H::PowerProduced,Amount,[&](){Credits+=int32(Amount);return true;});
    });
    Check(Step(0,1) && Events[0].GeneratorMask==11 && Credits==3 && Energy.Power==3 && Count(H::PowerProduced)==2 &&
        Count(H::ReelMoved)==5,TEXT("three real generator links and separate synthetic owner each credit once"));
    Machine.Handlers.Reset();
    Reset(); Fit({K::Resonance,K::Resonance,K::Resonance,K::Resonance});
    AddCard("lemon_battery"); AddCard("center_amp");
    BuildQueue();
    Check(Queue.Last().Chips==300 && Queue.Last().Mult==62 && Count(H::SymbolRetriggered)==5,
        TEXT("four resonance repeats plus center and battery"));
    Events.Reset(); Boss=B::StaticNoise; NoiseReel=2;
    BuildQueue();
    Check(Count(H::SymbolRetriggered)==2 && Queue.Last().Chips==252,TEXT("noise suppresses both neighboring links"));
    Events.Reset(); Boss=B::EdgeLock; ScoredSpinsThisRound=0;
    BuildQueue();
    Check(Count(H::SymbolRetriggered)==3,TEXT("edge lock suppresses exterior pairs"));
    Reset(); Fit({K::Resonance});
    ReelStrips[1][6].SymbolId="cherry"; ReelStrips[1][6].bWild=true;
    Check(ChooseWild(1,"lemon"),TEXT("select matching WILD"));
    BuildQueue();
    Check(Count(H::SymbolRetriggered)==1,TEXT("WILD resonance"));
    Reset(); Fit({K::Sync,K::Reverse,K::Accelerate,K::Generator});
    for (int32 Version=1;Version<=7;++Version)
    {
        const auto StopsBefore=ReelIndices;
        Check(Reload(Version) && !Gears.Installed() && ReelIndices==StopsBefore,TEXT("pre-gear migration"));
        Fit({K::Sync});
    }
    BeginRun();
    Check(!Gears.Installed() && Gears.Available(K::Sync)==0,TEXT("run reset"));
    auto Visit=[&](ESlatroMapNodeType Type)
    {
        for (int32 Seed=1;Seed<200;++Seed)
        {
            Route.Generate(Seed);
            const int32 Id=Route.Nodes.IndexOfByPredicate([&](const auto& N){return N.Type==Type;});
            if (Id<0) continue;
            Route.TraceTo(Id); Route.Path.Pop(); Route.Current=Route.Path.Last();
            Phase=P::MapSelect;
            return EnterNode(Id);
        }
        return false;
    };
    if (!Visit(ESlatroMapNodeType::Event)) return false;
    ActiveEventStations={"gear_forge","fusion_forge"};
    StockStations(Dice.GetCurrentSeed());
    const auto Offered=Gears.Offers;
    const int32 SeedBefore=Dice.GetCurrentSeed();
    if (Offered.Num()!=3 || !Reload()) return false;
    Check(Gears.Offers==Offered && Dice.GetCurrentSeed()==SeedBefore && ActiveEventStations.Num()==2 &&
        ClaimGear(1,2) && !ClaimGear(0,1) && !FitGear(2,K::None) && Reload() && !ClaimGear(1,2) &&
        Gears.Links[2].Kind==Offered[1] && Gold==6,TEXT("saved offer, one free claim, no reroll"));
    ContinueRun();
    if (!Visit(ESlatroMapNodeType::Workshop)) return false;
    Check(Gears.Offers.IsEmpty() && !Gears.bClaimed && !ClaimGear(0,1) && SwapGears(2,0) &&
        FitGear(0,K::None) && !FitGear(1,Offered[0]) && FitGear(3,Offered[1]) &&
        !FitGear(0,Offered[1]) && Reload() && Gears.Links[3].Kind==Offered[1] && Gold==6,
        TEXT("move, remove, remount, no fabrication, workshop reload"));
    // Cover every offer and mount, including full trains and same-kind refusals.
    for (int32 Offer=0;Offer<3;++Offer)
    for (int32 Link=0;Link<4;++Link)
    {
        BeginRun();
        if (!Visit(ESlatroMapNodeType::Event)) return false;
        ActiveEventStations={"gear_forge","fusion_forge"};
        StockStations(41+Link);
        if (Gears.Offers.Num()!=3) return false;
        const auto Kind=Gears.Offers[Offer], Old=Gears.Offers[(Offer+1)%3];
        const int32 Seed=Dice.GetCurrentSeed();
        const int32 Same=(Link+1)%4;
        Gears.Links[Same].Kind=Kind;
        ++Gears.Earned[int32(Kind)];
        if (Offer!=0)
            for (int32 I=0;I<4;++I)
                if (I!=Same) {Gears.Links[I].Kind=Old;++Gears.Earned[int32(Old)];}
        const auto Stock=Gears.Earned;
        FSlatroStationPlan Pick;
        Pick.Offer=Offer;
        Pick.Link=Same;
        Check(!ApplyStation("gear_forge",Pick) && !ClaimGear(Offer,Same) && !ClaimGear(-1,Link) &&
            !ClaimGear(3,Link) && !ClaimGear(Offer,-1) && !ClaimGear(Offer,4) &&
            Gears.Earned==Stock && !Gears.bClaimed && ResolvedChoices.IsEmpty(),TEXT("forge rejects invalid or redundant input"));
        Pick.Link=Link;
        Check(ApplyStation("gear_forge",Pick) && !ApplyStation("gear_forge",Pick) &&
            !ClaimGear((Offer+1)%3,Same) && Reload() && !ClaimGear(Offer,0) &&
            Gears.Links[Link].Kind==Kind && Gears.Links[Same].Kind==Kind &&
            Gears.Earned[int32(Kind)]==2 && !Gears.Available(Kind) &&
            Gears.Earned[int32(Old)]==Stock[int32(Old)] && Gears.Available(Old)==(Offer?1:0) &&
            ResolvedChoices.Contains("gear_forge") && Dice.GetCurrentSeed()==Seed && Gold==6,
            TEXT("one free installation at chosen link and recovery across save"));
    }
    SavedRun->Gears.Links.Pop();
    Check(!SavedRun->CanRestore(*this),TEXT("reject missing link"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO GEARS checks=%d failed=%d"),Checks,Errors);
    return Errors==0;
}

// One nudge budget, identical strips, positions and cartridge loadout.
// Only the displayed three rows are visible to the action selector.
bool USlatroGameSubsystem::MeasureGears()
{
    if (!bNoSave || GetWorld()) return false;
    using K=ESlatroGear;
    constexpr int32 Trials=2048;
    int32 Offered[9]={},First[9]={};
    for (int32 Seed=1;Seed<=4096;++Seed)
    {
        FSlatroGearTrain Draw;
        Draw.Draw(Seed);
        if (Draw.Offers.Num()!=3 || !Draw.Valid(true)) return false;
        for (K Kind:Draw.Offers) ++Offered[int32(Kind)];
        ++First[int32(Draw.Offers[0])];
    }
    for (int32 I=1;I<=8;++I)
    {
        if (!First[I] || !Offered[I]) return false;
        UE_LOG(LogTemp,Display,TEXT("SLATRO GEARS draw type=%d first=%d offered=%d/4096"),I,First[I],Offered[I]);
    }
    for (int32 Aligned=0;Aligned<=1;++Aligned) for (K Kind:{K::None,K::Sync,K::Resonance})
    {
        TArray<double> Gains;
        int32 Hits=0,Jackpots=0,Spent=0;
        for (int32 Seed=1;Seed<=Trials;++Seed)
        {
            Dice.Initialize(Seed);
            BeginRun(); EnterNode(0);
            AddCard("lucky_seven");
            if (!Spin()) return false;
            if (Kind!=K::None)
            {
                for (auto& Link:Gears.Links) Link.Kind=Kind;
                Gears.Earned[int32(Kind)]=4;
            }
            if (Aligned) for (int32 R=0;R<5;++R)
                ReelStrips[R][(ReelIndices[R]+1)%12].SymbolId="seven";
            const auto Initial=ReelIndices;
            int32 Best=-1,Pick=INDEX_NONE,Dir=0;
            for (int32 Action=-1;Action<(Kind==K::None?10:2);++Action)
            {
                const int32 D=Action<0?0:Action%2?1:-1;
                for (int32 R=0;R<5;++R)
                    ReelIndices[R]=(Initial[R]+12+(Kind!=K::None || R==Action/2?D:0))%12;
                int32 Rank=1000*(ComboOrder.Num()-ComboOrder.IndexOfByKey(EvaluatePayline()));
                for (int32 R=0;R<5;++R) Rank+=Symbol(Cell(R).SymbolId).BaseChips;
                if (Rank>Best) {Best=Rank; Pick=Action<0?INDEX_NONE:Action/2; Dir=D;}
            }
            ReelIndices=Initial;
            if (Pick>=0)
            {
                if (!NudgeReel(Pick,Dir)) return false;
                ++Spent;
            }
            BuildQueue();
            const auto& End=Queue.Last();
            const double Score=FMath::RoundToDouble(End.Chips*End.Mult);
            if (Score<=0 || !FMath::IsFinite(Score)) return false;
            Hits+=Score>=750;
            Jackpots+=Hand=="jackpot";
            Gains.Add(Score);
        }
        Gains.Sort();
        double Mean=0,Variance=0;
        for (double V:Gains) Mean+=V/Trials;
        for (double V:Gains) Variance+=FMath::Square(V-Mean)/Trials;
        UE_LOG(LogTemp,Display,TEXT("SLATRO GEARS matched aligned=%d type=%d n=%d mean=%.2f variance=%.2f median=%.1f p99=%.0f max=%.0f jackpots=%d clears=%d nudges=%d"),
            Aligned,int32(Kind),Trials,Mean,Variance,.5*(Gains[Trials/2]+Gains[Trials/2-1]),Gains[(Trials*99+99)/100-1],Gains.Last(),Jackpots,Hits,Spent);
        if (Aligned && Kind!=K::None && Jackpots!=Trials) return false;
    }
    return true;
}
#endif
