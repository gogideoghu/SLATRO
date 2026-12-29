#include "SlatroGameSubsystem.h"
#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"

bool USlatroGameSubsystem::CheckStations()
{
    if (GetWorld() || !bNoSave) return false;
    using P=ESlatroGamePhase;
    using Plan=FSlatroStationPlan;
    int32 Checks=0,Failed=0,Count=0;
    auto Test=[&](bool Pass,const FString& Case)
    {
        ++Checks;
        if (!Pass) {++Failed; UE_LOG(LogTemp,Error,TEXT("FACILITY fail %s"),*Case);}
    };
    auto Reload=[&](int32 Version=USlatroRunSaveGame::CurrentVersion)
    {
        auto* Save=NewObject<USlatroRunSaveGame>();
        Save->Capture(*this); Save->Version=Version;
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Save,Bytes)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        bAtMenu=true;
        return ResumeRun();
    };
    auto Visit=[&](FName Id)
    {
        Dice.Initialize(202612); BeginRun();
        for (int32 Seed=1;Seed<200;++Seed)
        {
            Route.Generate(Seed);
            const int32 At=Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Event;});
            if (At<0) continue;
            Route.TraceTo(At); Route.Path.Pop(); Route.Current=Route.Path.Last();
            if (!EnterNode(At)) return false;
            ActiveEventStations={Id,"fusion_forge"};
            StockStations(42);
            return true;
        }
        return false;
    };
    for (FName Id:EventStations->GetRowNames())
    {
        if (!Facility(Id)) continue;
        ++Count;
        const auto Case=Id.ToString();
        if (!Visit(Id)) return false;
        Plan Q;
        const auto Stock=StationOffers(Id);
        const auto GearStock=Gears.Offers;
        if (!Reload()) {Test(false,Case+TEXT(" arrival"));continue;}
        Test(Stock==StationOffers(Id) && GearStock==Gears.Offers && !ApplyStation(Id,Q),Case+TEXT(" untouched"));
        Test(!ChooseEvent(Id,0,FGuid{}),Case+TEXT(" no alternate claim"));
        Q.Offer=1;Q.Link=2;Q.Index=0;Q.Destination=2;Q.Enhancement="glass";
        Q.Inserts={"lemon","bell","seven"}; Q.Cuts={1,4,2};
        auto& Strip=ReelStrips[0];
        Strip[0].SymbolId=Strip[3].SymbolId="lemon";
        Strip[0].EnhancementId="gold"; Strip[3].bWild=true;
        ReelIndices[0]=5;
        Q.Symbol="crown";
        if (Id=="copy_factory") {Strip[0].bWild=true;ReelStrips[1][2].SymbolId="cherry";}
        if (Id=="reverse_lab" || Id=="machine_forge")
        {
            Q.Source=AddCard("dual_motor"); Q.Target=AddCard("classic");
            auto* A=FindCard(Q.Source); A->bIsCursed=true;
            if (Id=="reverse_lab")
            {
                A->Abilities.Add(CreateJokerInstance("compound_wizard").Abilities[0]);
                A->Abilities.Last().Level=9; A->Abilities.Last().StoredMult=12.25; Q.Ability=1;
            }
        }
        const int32 Seed=Dice.GetCurrentSeed();
        const auto V=PreviewStation(Id,Q);
        Test(V.Allowed() && !V.Before.IsEmpty() && !V.After.IsEmpty() && !V.Note.IsEmpty() &&
            Seed==Dice.GetCurrentSeed() && ResolvedChoices.IsEmpty(),Case+TEXT(" preview ")+V.Blocked);
        if (!ApplyStation(Id,Q)) {Test(false,Case+TEXT(" claim"));continue;}
        Test(Gold==6 && !ApplyStation(Id,Q) && ResolvedChoices.Num()==1,Case+TEXT(" consume once"));
        if (!Reload()) {Test(false,Case+TEXT(" resume"));continue;}
        Test(!ApplyStation(Id,Q) && StationOffers(Id)==Stock && Gold==6 && !PaidReplacements,Case+TEXT(" durable"));
        const auto& R=ReelStrips[0];
        bool Valid=false;
        if (Id=="gear_forge") Valid=Gears.bClaimed && Gears.Links[2].Kind==GearStock[1] && !ClaimGear(0,0);
        else if (Id=="special_mod") Valid=R[0].EnhancementId=="glass" && R[0].SymbolId=="lemon";
        else if (Id=="copy_factory") Valid=R[0].bWild && !ReelStrips[1][2].bWild && ReelStrips[1][2].SymbolId=="lemon" && ReelStrips[1][2].EnhancementId=="gold";
        else if (Id=="reel_expand") Valid=R.Num()==15 && R[3].SymbolId=="seven" && R[6].bWild && ReelIndices[0]==8;
        else if (Id=="reel_compress") Valid=R.Num()==9 && R[1].bWild && ReelIndices[0]==2;
        else if (Id=="transmutation") Valid=R[3].bWild && R[3].SymbolId=="crown" && R[0].EnhancementId=="gold" &&
            !R.ContainsByPredicate([](const auto& F){return F.SymbolId=="lemon";});
        else if (Q.Target.IsValid())
        {
            const auto* B=FindCard(Q.Target);
            const auto* A=FindCard(Q.Source);
            Valid=B && B->bIsCursed && B->Abilities.Num()==2 && (Id=="machine_forge"?
                !A && B->Abilities[1].JokerId=="dual_motor":
                A && A->Abilities.Num()==1 && B->Abilities[1].Level==9 && B->Abilities[1].StoredMult==12.25);
        }
        else Valid=Stock.Num()==3 && StationCard(Id,Stock[1]) && ActiveBag.Num()==1 && ActiveBag[0].Abilities[0].JokerId==Stock[1];
        Test(Valid,Case+TEXT(" effect"));
        const int32 Old=Route.Current;
        ContinueRun();
        Test(Phase==P::MapSelect && StationStock.IsEmpty() && Gears.Offers.IsEmpty() && !EnterNode(Old) && !ApplyStation(Id,Q) &&
            Reload() && !EnterNode(Old) && !ApplyStation(Id,Q),Case+TEXT(" no re-entry"));
    }
    Test(Count==12,TEXT("12 new stations"));
    if (!Visit("power_plant")) return false;
    Plan Choice;
    Choice.Source=AddCard("micro_gen"); Choice.bModify=true;
    auto* Card=FindCard(Choice.Source);
    Card->Abilities[0].Level=10;
    Test(!ApplyStation("power_plant",Choice),TEXT("level limit"));
    Card->Abilities[0].Level=9;
    Test(ApplyStation("power_plant",Choice) && Reload() && FindCard(Choice.Source)->Abilities[0].Level==10,TEXT("upgrade"));
    if (!Visit("hot_foundry")) return false;
    Choice.Source=AddCard("heat_gen");
    Test(!ApplyStation("hot_foundry",Choice),TEXT("no duplicate passive"));
    Choice.Source=AddCard("classic");
    Test(ApplyStation("hot_foundry",Choice) && Reload() && FindCard(Choice.Source)->Abilities.Last().JokerId=="heat_gen",TEXT("heat graft"));
    if (!Visit("circuit_lab")) return false;
    Plan Pick; Pick.Offer=0;
    for (int32 I=0;I<MaxBagSlots+MaxStashSlots;++I) AddCard("classic");
    Test(!ApplyStation("circuit_lab",Pick) && ResolvedChoices.IsEmpty(),TEXT("capacity"));
    StorageStash.Pop();
    Test(ApplyStation("circuit_lab",Pick) && Reload() && IsDriveId(StorageStash.Last().Abilities[0].JokerId),TEXT("stash receipt"));
    if (!Visit("reverse_lab")) return false;
    Plan Pair;Pair.Source=AddCard("classic");Pair.Target=AddCard("dual_motor");
    auto* B=FindCard(Pair.Target);
    B->Abilities.Add(CreateJokerInstance("heat_gen").Abilities[0]);B->Abilities.Add(CreateJokerInstance("micro_gen").Abilities[0]);
    Test(!ApplyStation("reverse_lab",Pair),TEXT("no fourth ability"));
    B->Abilities.Pop();
    Test(ApplyStation("reverse_lab",Pair) && !FindCard(Pair.Source) && FindCard(Pair.Target)->Abilities.Num()==3,TEXT("whole source"));
    if (!Visit("reel_compress")) return false;
    Plan Cut;Cut.Cuts={0,0};
    Test(!ApplyStation("reel_compress",Cut),TEXT("repeated cell"));
    Cut.Cuts={0};ReelStrips[0][0].bWild=true;
    Test(!ApplyStation("reel_compress",Cut),TEXT("wild protected"));
    ReelStrips[0].SetNum(5);Cut.Cuts={1};
    Test(!ApplyStation("reel_compress",Cut),TEXT("min size"));
    if (!Visit("reel_expand")) return false;
    Plan Grow;Grow.Index=1;Grow.Inserts.Init("seven",4);
    Test(!ApplyStation("reel_expand",Grow),TEXT("max batch"));
    ReelStrips[0].SetNum(19); Grow.Inserts.SetNum(2);
    Test(!ApplyStation("reel_expand",Grow),TEXT("max size"));
    if (!Visit("upgrade_altar")) return false;
    Gears.Draw(53);
    const auto OldStock=Gears.Offers;
    Gears.Links[0].Kind=OldStock[1];
    ++Gears.Earned[int32(OldStock[1])];
    Test(Reload(10) && bLegacyGear && Gears.Offers==OldStock && !ClaimGear(1,0) && !Gears.bClaimed &&
        ClaimGear(0,0) && Reload() && Gears.Available(OldStock[1])==1 && !ClaimGear(0,0),TEXT("v10 separate forge"));
    // Same source strips, stops and one conversion opportunity. No nudge,
    // luck selection, random breakage or further offers in this comparison.
    for (int32 Battery=0;Battery<2;++Battery)
    {
        for (int32 Converted=0;Converted<2;++Converted)
        {
            if (!Visit("transmutation")) return false;
            AddCard(Battery?"lemon_battery":"cherry_pop");
            Plan Change;
            Change.Index=ReelStrips[0].IndexOfByPredicate([](const auto& C){return C.SymbolId=="cherry";});
            Change.Symbol="lemon";
            if (Converted && !ApplyStation("transmutation",Change)) return false;
            StartBlind(0);
            FRandomStream Stops(35419);
            double Sum=0,Square=0;
            TArray<double> Gains;
            int32 Clears=0;
            for (int32 Trial=0;Trial<4096;++Trial)
            {
                for (int32 R=0;R<5;++R) ReelIndices[R]=Stops.RandRange(0,11);
                ScoredSpinsThisRound=0;
                BuildQueue();
                const auto& End=Queue.Last();
                const double Score=FMath::RoundToDouble(End.Chips*End.Mult);
                Gains.Add(Score);
                Sum+=Score; Square+=Score*Score;
                Clears+=Score>=750;
            }
            Gains.Sort();
            const double Mean=Sum/Gains.Num();
            UE_LOG(LogTemp,Display,TEXT("SLATRO MATCHED battery=%d convert=%d n=%d mean=%.2f variance=%.2f min=%.0f p50=%.0f p99=%.0f max=%.0f hit750=%d"),
                Battery,Converted,Gains.Num(),Mean,Square/Gains.Num()-Mean*Mean,Gains[0],Gains[2047],Gains[4054],Gains.Last(),Clears);
        }
    }
    // Exercise the actual ability on its next scoring queue and the rightmost-card lock.
    for (int32 Locked=0;Locked<2;++Locked)
    {
        if (!Visit("hot_foundry")) return false;
        AddCard("classic");
        Plan Thermal; Thermal.bModify=true; Thermal.Source=AddCard("lemon_battery");
        if (!ApplyStation("hot_foundry",Thermal) || !Reload()) return false;
        StartBlind(0);
        if (Locked) Boss=ESlatroBossGimmick::HighVoltage;
        BuildQueue();
        Test(Energy.Heat==(Locked?0:5),TEXT("graft, save and high voltage"));
    }
    if (!Visit("power_plant")) return false;
    ActiveEventStations={"power_plant","hot_foundry"}; StockStations(7);
    const auto Before=StationOffers("hot_foundry");
    Plan Grant; Grant.Offer=0;
    Test(ApplyStation("power_plant",Grant) && Reload(),TEXT("first offer"));
    GenerateHubOffers();
    Test(!ApplyStation("power_plant",Grant) && StationOffers("hot_foundry")==Before &&
        ApplyStation("hot_foundry",Grant) && Reload() && ResolvedChoices.Num()==2 && ActiveBag.Num()==2,TEXT("stable pair"));
    if (!SavedRun || SavedRun->StationStock.IsEmpty()) return false;
    SavedRun->StationStock[0].Cards[0]=SavedRun->StationStock[0].Cards[1];
    Test(!SavedRun->CanRestore(*this),TEXT("reject repeated stock"));
    int32 Wild=0;
    if (!Visit("special_mod")) return false;
    Dice.Initialize(245);
    Plan Modify; Modify.Index=0; Modify.Enhancement="foil";
    for (int32 I=0;I<4096;++I)
    {
        ResolvedChoices.Reset();
        auto& CellToTest=ReelStrips[0][0];
        CellToTest.bWild=false; CellToTest.EnhancementId=NAME_None;
        if (!ApplyStation("special_mod",Modify)) return false;
        Wild+=CellToTest.bWild;
    }
    Test(FMath::Abs(Wild/4096.0-.4)<.03,TEXT("WILD chance on eligible cells"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO STATIONS wild=%d/4096"),Wild);
    // Paired offers. Both builds receive the exact same group draws.
    BeginRun(); Phase=P::Event;
    constexpr int32 N=10000;
    for (int32 Tier=1;Tier<=3;++Tier)
    {
        Ante=Tier;
        TArray<bool> Groups;
        int32 NewCount[2]={},PowerCount[2]={},PairCount[2]={};
        for (int32 Build=0;Build<2;++Build)
        {
            ActiveBag.Reset();
            if (Build) AddCard("micro_gen");
            TMap<FName,int32> Counts;
            Dice.Initialize(3498+Tier);
            bool Good=true;
            for (int32 I=0;I<N;++I)
            {
                DrawStations();
                if (ActiveEventStations.Num()!=2 || ActiveEventStations[0]==ActiveEventStations[1]) return false;
                int32 Both=0;
                for (FName Id:ActiveEventStations)
                {
                    const bool IsNew=Facility(Id);
                    if (!Build) Groups.Add(IsNew);
                    else Good&=Groups[2*I+Both]==IsNew;
                    ++Both;
                    NewCount[Build]+=IsNew;
                    PowerCount[Build]+=Id=="power_plant";
                    ++Counts.FindOrAdd(Id);
                    for (FName Item:StationOffers(Id)) Good&=StationCard(Id,Item);
                }
                PairCount[Build]+=Facility(ActiveEventStations[0]) && Facility(ActiveEventStations[1]);
            }
            const int32 Target=Tier==1?40:Tier==2?55:70;
            Test(Good && Counts.Num()==19 && FMath::Abs(NewCount[Build]*50.0/N-Target)<1.5,TEXT("groups and all facilities"));
        }
        Test(PowerCount[1]>PowerCount[0],TEXT("power affinity inside group"));
        UE_LOG(LogTemp,Display,TEXT("SLATRO STATIONS ante=%d slots=%d new=%d/%d both=%d/%d plant=%d/%d"),
            Tier,2*N,NewCount[0],NewCount[1],PairCount[0],PairCount[1],PowerCount[0],PowerCount[1]);
    }
    BeginRun();
    UE_LOG(LogTemp,Display,TEXT("SLATRO STATIONS checks=%d failures=%d sites=%d"),Checks,Failed,Count);
    return !Failed;
}
#endif
