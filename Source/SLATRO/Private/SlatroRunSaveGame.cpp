#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "TimerManager.h"
#include "Engine/World.h"

using ERunPhase=ESlatroGamePhase;

void USlatroRunSaveGame::Capture(const USlatroGameSubsystem& G)
{
    Version=CurrentVersion;
    Machine=G.Machine.Snapshot();
    Gears=G.Gears;
    Drive=G.Drive;
    Energy=G.Energy;
    BossDeck=G.BossDeck;
    BossCycle=G.BossCycle;
    BossBase=G.BossBase;
    Circuit=G.Circuit;
    NoiseReel=G.NoiseReel;
    PendingSpinPenalty=G.PendingSpinPenalty;
    ResolvedChoices=G.ResolvedChoices;
    TargetScore=G.TargetScore;
    Seed=G.Dice.GetCurrentSeed();
    GamePhase=G.Phase;
    ReelStrips.Reset();
    for(const auto& Strip:G.ReelStrips) ReelStrips.AddDefaulted_GetRef().Cells=Strip;
    Ante=G.Ante;
    BlindIndex=G.BlindIndex;
    Gold=G.Gold;
    SpinsLeft=G.SpinsLeft;
    MaxSpins=G.MaxSpins;
    NudgesLeft=G.NudgesLeft;
    MaxNudges=G.MaxNudges;
    MaxBagSlots=G.MaxBagSlots;
    MaxStashSlots=G.MaxStashSlots;
    ScoredSpinsThisRound=G.ScoredSpinsThisRound;
    BlindReward=G.BlindReward;
    Payout=G.Payout;
    Cleared=G.Cleared;
    UsedNudges=G.UsedNudges;
    LastHandId=G.LastHandId;
    NudgesThisSpin=G.NudgesThisSpin;
    ExtraChips=G.ExtraChips;
    ExtraMult=G.ExtraMult;
    Boost=G.Boost;
    Route=G.Route;
    ReserveTickets=G.ReserveTickets;
    RewardChoices=G.RewardChoices;
    PurchasedMask=G.PurchasedMask;
    AltarUseCount=G.AltarUseCount;
    LuckMeter=G.LuckMeter;
    SampleCount=G.SampleCount;
    GambleUses=G.GambleUses;
    Interest=G.Interest;
    RunSpins=G.RunSpins;
    FreeAdds=G.FreeAdds;
    FreeCuts=G.FreeCuts;
    PaidReplacements=G.PaidReplacements;
    RoundScore=G.RoundScore;
    LastGain=G.LastGain;
    RunBest=G.RunBest;
    bOverkill=G.bOverkill;
    bDismantled=G.bDismantled;
    bLastAnvilCursed=G.bLastAnvilCursed;
    Hand=G.Hand;
    BossTicket=G.BossTicket;
    Boss=G.Boss;
    BlindName=G.BlindName;
    BossText=G.BossText;
    Display=G.Display;
    ReelIndices=G.ReelIndices;
    OwnedTickets=G.OwnedTickets;
    ActiveEventStations=G.ActiveEventStations;
    StationStock=G.StationStock;
    bLegacyGear=G.bLegacyGear;
    Offers=G.Offers;
    ComboOffers=G.ComboOffers;
    ModOffers=G.ModOffers;
    OwnedVouchers=G.OwnedVouchers;
    ComboLevels=G.ComboLevels;
    JokerUpgradePurchases=G.JokerUpgradePurchases;
    Copies=G.Copies;
    WildSelections=G.WildSelections;
    ActiveBag=G.ActiveBag;
    BaySlots=G.BaySlots;
    StashSlots=G.StashSlots;
    StorageStash=G.StorageStash;
}

bool USlatroRunSaveGame::CanRestore(const USlatroGameSubsystem& G) const
{
    for(double Value:{TargetScore,RoundScore,LastGain,RunBest,Display.Chips,Display.Mult})
        if(!FMath::IsFinite(Value) || Value<0) return false;
    if (Version>=6 && !Machine.Valid()) return false;
    if (Version>=15 && PaidReplacements<0) return false;
    if((Version<1 || Version>CurrentVersion) || Ante<1 || BlindIndex<0 || Ante!=BlindIndex/3+1 || TargetScore<=0 ||
       ReelStrips.Num()!=5 || ReelIndices.Num()!=5 || RoundScore<0 || SpinsLeft<0 || NudgesLeft<0 ||
       MaxBagSlots<1 || ActiveBag.Num()>MaxBagSlots || StorageStash.Num()>MaxStashSlots || OwnedTickets.Num()>2 ||
       (!Hand.IsNone() && !G.Combos->GetRowMap().Contains(Hand)) ||
       (!BossTicket.IsNone() && !G.Tickets->GetRowMap().Contains(BossTicket))) return false;
    if (Version>=5 && (NudgesThisSpin<0 || NudgesThisSpin>UsedNudges ||
        (!LastHandId.IsNone() && !G.Combos->GetRowMap().Contains(LastHandId)))) return false;
    using Node=ESlatroMapNodeType;
    const bool Hub=GamePhase==ERunPhase::HubShopAndEvents;
    const bool Win=GamePhase==ERunPhase::VictoryEndlessPrompt;
    const bool Playing=GamePhase==ERunPhase::Ready || GamePhase==ERunPhase::Nudging;
    const bool Shop=GamePhase==ERunPhase::Shop;
    const bool Event=GamePhase==ERunPhase::Event;
    const bool Workshop=GamePhase==ERunPhase::Workshop;
    if (Version>=8 && !Gears.Valid(Event)) return false;
    const bool Reward=GamePhase==ERunPhase::Reward;
    if (Boss>ESlatroBossGimmick::Overdrive || (Version<4 && Boss>ESlatroBossGimmick::EdgeLock)) return false;
    if (Version>=4)
    {
        const int32 Size=Version<12 && BossDeck.Num()==9?9:G.BossCount;
        const int32 Base=Version>=12?BossBase:0;
        if (Base<0 || Base>=Ante || BossCycle!=(Ante-1-Base)/Size || BossDeck.Num()!=Size ||
            PendingSpinPenalty<0 || PendingSpinPenalty>2 || ResolvedChoices.Num()>2) return false;
        for (int32 i=1;i<=Size;++i)
            if (!BossDeck.Contains(ESlatroBossGimmick(i))) return false;
        if (Playing && BlindIndex%3==2 && Boss!=BossDeck[(Ante-1-Base)%Size]) return false;
        if (NoiseReel!=INDEX_NONE && (Boss!=ESlatroBossGimmick::StaticNoise || NoiseReel<0 || NoiseReel>=5)) return false;
        if (Boss==ESlatroBossGimmick::StaticNoise && GamePhase==ERunPhase::Nudging && NoiseReel==INDEX_NONE) return false;
        for (FName Id:ResolvedChoices)
            if ((!G.IsChoice(Id) && !G.Facility(Id)) || !ActiveEventStations.Contains(Id)) return false;
    }
    if (Version<3)
    {
        if (!Playing && !Hub && !Win) return false;
    }
    else
    {
        if (!Route.Valid() || PurchasedMask<0 || PurchasedMask>255) return false;
        if (GamePhase!=ERunPhase::MapSelect)
        {
            if (!Route.Nodes.IsValidIndex(Route.Current)) return false;
            const Node Type=Route.Nodes[Route.Current].Type;
            if (Playing || Reward)
            {
                const Node Required[]={Node::Battle,Node::Elite,Node::Boss};
                if (Type!=Required[BlindIndex%3] || (Reward && Type==Node::Boss)) return false;
            }
            else if (!Hub && !(Win && Type==Node::Boss) && !(Shop && Type==Node::Shop) &&
                     !(Workshop && Type==Node::Workshop) && !(Event && Type==Node::Event)) return false;
        }
        else if (Route.Path.Num()==6) return false;
        if (RewardChoices.Num()!=(Reward?3:0)) return false;
        for (int32 i=0;i<RewardChoices.Num();++i)
        {
            const FName Id=RewardChoices[i];
            if (!G.Jokers->GetRowMap().Contains(Id) || RewardChoices.IndexOfByKey(Id)!=i ||
                (BlindIndex%3==1 && G.Joker(Id).Tier()==ESlatroRarity::Common)) return false;
        }
        for (FName Id:ReserveTickets) if (!G.Tickets->GetRowMap().Contains(Id)) return false;
    }
    auto Valid=[&](const FReelCell& Cell)
    {
        return G.Symbols->GetRowMap().Contains(Cell.SymbolId) &&
            (Cell.EnhancementId.IsNone() || G.Enhancements->GetRowMap().Contains(Cell.EnhancementId));
    };
    for(int i=0;i<5;++i)
    {
        const auto& Cells=ReelStrips[i].Cells;
        if(Cells.Num()<5 || Cells.Num()>20 || !Cells.IsValidIndex(ReelIndices[i])) return false;
        for(const auto& Cell:Cells) if(!Valid(Cell)) return false;
    }
    if (Version>=12)
    {
        const auto& C=Circuit;
        if (C.Turn<0 || C.Turn>=MAX_int32 || C.Link< -1 || C.Link>=4 || C.PendingEcho< -1 || C.PendingEcho>=5 ||
            C.EchoReel< -1 || C.EchoReel>=5 || (!C.Mark.IsNone() && !G.Symbols->GetRowMap().Contains(C.Mark))) return false;
        if (C.EchoReel>=0 && (!ReelStrips[C.EchoReel].Cells.IsValidIndex(C.EchoAt) ||
            !G.Symbols->GetRowMap().Contains(C.EchoSymbol))) return false;
    }
    if (Version>=10 && !Energy.Valid()) return false;
    if (Version>=9)
    {
        if (Drive.Rows.Num()!=5 || Drive.Held<0 || Drive.Held>31 || Drive.Bypass<0 || Drive.Bypass>15 ||
            (Drive.Auxiliary!=1 && Drive.Auxiliary!=-1) || Drive.Refunds<0 ||
            (Drive.Refunds>SpinsLeft && !(GamePhase==ERunPhase::MapSelect && Route.Path.IsEmpty())) ||
            Drive.Linked<0 || Drive.Reversed<0 || Drive.Reversed>Drive.Linked || Drive.Restores<0 ||
            Drive.LastDirection< -1 || Drive.LastDirection>1 || Drive.Streak<0 ||
            (!Drive.Previous.IsEmpty() && Drive.Previous.Num()!=5)) return false;
        if (Drive.GeneratorMoves<0 || Drive.GeneratorMoves>Drive.Linked) return false;
        for (int32 Key:Drive.Converted) if (Key<0 || Key>=100) return false;
        for (int32 Row:Drive.Rows) if (Row< -1 || Row>1) return false;
        for (const auto& F:Drive.Previous) if (!Valid(F) || F.bWild) return false;
        for (const auto& X:Drive.Spent) if (X.Value<0 || !G.Jokers->GetRowMap().Contains(X.Key)) return false;
        for (const auto& X:Drive.TempEnhancements)
            if (!ReelIndices.IsValidIndex(X.Key) || !G.Enhancements->GetRowMap().Contains(X.Value)) return false;
    }
    for(const auto& It:Copies) if(!ReelIndices.IsValidIndex(It.Key) || !Valid(It.Value)) return false;
    if (Version>=7)
    {
        if (!Playing && !WildSelections.IsEmpty()) return false;
        for (const auto& Pair:WildSelections)
        {
            if (Pair.Key<0 || !G.Symbols->GetRowMap().Contains(Pair.Value)) return false;
            const auto& Cells=ReelStrips[Pair.Key%5].Cells;
            if (!Cells.IsValidIndex(Pair.Key/5) || !Cells[Pair.Key/5].bWild) return false;
        }
        for (const auto& Pair:Copies) if (Pair.Value.bWild) return false;
    }
    auto ValidLayout=[](const TArray<int32>& Positions,int32 Count,int32 Capacity)
    {
        if (Positions.IsEmpty()) return true;
        if (Positions.Num()!=Count) return false;
        int32 Previous=INDEX_NONE;
        for (int32 Slot:Positions)
        {
            if (Slot<=Previous || Slot>=Capacity) return false;
            Previous=Slot;
        }
        return true;
    };
    if (Version>=13 && !ValidLayout(BaySlots,ActiveBag.Num(),MaxBagSlots)) return false;
    if (Version>=14 && !ValidLayout(StashSlots,StorageStash.Num(),MaxStashSlots)) return false;
    TSet<FGuid> Ids;
    for(const auto* List:{&ActiveBag,&StorageStash}) for(const auto& Card:*List)
    {
        if(!Card.InstanceUid.IsValid() || Ids.Contains(Card.InstanceUid) ||
           Card.Abilities.IsEmpty() || Card.Abilities.Num()>3) return false;
        Ids.Add(Card.InstanceUid);
        for (const auto& Ability:Card.Abilities)
            for (FName Id:Ability.Learned) if (!G.Combos->GetRowMap().Contains(Id)) return false;
        for(const auto& A:Card.Abilities)
            if(!G.Jokers->GetRowMap().Contains(A.JokerId) || A.Level<1 || A.Level>10 || !FMath::IsFinite(A.StoredMult)) return false;
    }
    for(FName Id:G.ComboOrder) if(ComboLevels.FindRef(Id)<1) return false;
    for(FName Id:OwnedTickets) if(!G.Tickets->GetRowMap().Contains(Id)) return false;
    for(FName Id:OwnedVouchers) if(!G.Vouchers->GetRowMap().Contains(Id)) return false;
    const bool Combined=Hub || (Win && (Version<3 || !Offers.IsEmpty()));
    const int32 Cards=Version<3?4:5;
    if ((Combined || Shop) && (Offers.Num()!=Cards+3 || ComboOffers.Num()!=2)) return false;
    if ((Combined || Event) && (ActiveEventStations.Num()!=2 || ActiveEventStations[0]==ActiveEventStations[1])) return false;
    if (Version>=11)
    {
        TSet<FName> Stocks;
        for (const auto& Stock:StationStock)
        {
            if (!Event || !ActiveEventStations.Contains(Stock.Id) || Stocks.Contains(Stock.Id) || Stock.Cards.Num()!=3) return false;
            Stocks.Add(Stock.Id);
            for (int32 I=0;I<3;++I)
                if (!G.StationCard(Stock.Id,Stock.Cards[I]) || Stock.Cards.IndexOfByKey(Stock.Cards[I])!=I) return false;
        }
        for (FName Id:ActiveEventStations)
        {
            if (G.Facility(Id) && !Event) return false;
            if ((Id=="power_plant" || Id=="hot_foundry" || Id=="circuit_lab" || Id=="tech_supply") && !Stocks.Contains(Id)) return false;
        }
        const bool Forge=ActiveEventStations.Contains("gear_forge");
        if (Forge && (bLegacyGear || Gears.Offers.Num()!=3 || Gears.bClaimed!=ResolvedChoices.Contains("gear_forge"))) return false;
        if (!Forge && (bLegacyGear!=!Gears.Offers.IsEmpty())) return false;
    }
    if ((Combined || Workshop) && ModOffers.Num()!=2) return false;
    if (Version>=3 && !Combined && !Shop && (!Offers.IsEmpty() || PurchasedMask)) return false;
    for (int32 i=0;i<Offers.Num();++i)
        if (!Offers[i].IsNone() && !(i<Cards?G.Jokers:i<Cards+2?G.Tickets:G.Vouchers)->GetRowMap().Contains(Offers[i])) return false;
    for(FName Id:ActiveEventStations) if(!G.EventStations->GetRowMap().Contains(Id)) return false;
    for(FName Id:ComboOffers) if(!Id.IsNone() && !G.Combos->GetRowMap().Contains(Id)) return false;
    for(FName Id:ModOffers) if(!Id.IsNone() && Id!="inject" && Id!="compress" && Id!="diamond_pack" &&
        !G.Enhancements->GetRowMap().Contains(Id)) return false;
    return true;
}

void USlatroRunSaveGame::Restore(USlatroGameSubsystem& G) const
{
    G.ResetPlayback();
    G.Drive=Version>=9?Drive:FSlatroDrive{};
    // Older saves captured the previous boss's refunds before the first node.
    if (GamePhase==ERunPhase::MapSelect && Route.Path.IsEmpty())
    {
        G.Drive.Refunds=0;
        G.Drive.bBonusSpin=false;
    }
    G.Energy=Version>=10?Energy:FSlatroEnergy{};
    G.Energy.Paid.Reset();
    G.Energy.LastRoot=0;
    G.Energy.ChangedAt=-1.;
    G.HeldThisSpin=0;
    G.Gears=Version>=8?Gears:FSlatroGearTrain{};
    G.Machine.State=Version>=6?Machine:FSlatroMachineState{};
    G.TargetScore=Version==1 && TargetScore>=double(MAX_int64)
        ? G.ComputeTargetScore(Ante,BlindIndex%3) : TargetScore;
    G.Dice.Initialize(Seed);
    G.ReelStrips.Reset();
    for(const auto& Strip:ReelStrips) G.ReelStrips.Add(Strip.Cells);
    G.Ante=Ante;
    G.BlindIndex=BlindIndex;
    G.Gold=Gold;
    G.SpinsLeft=SpinsLeft;
    G.MaxSpins=MaxSpins;
    G.NudgesLeft=NudgesLeft;
    G.MaxNudges=MaxNudges;
    G.MaxBagSlots=MaxBagSlots;
    G.MaxStashSlots=MaxStashSlots;
    G.ScoredSpinsThisRound=ScoredSpinsThisRound;
    G.BlindReward=BlindReward;
    G.Payout=Payout;
    G.Cleared=Cleared;
    G.UsedNudges=UsedNudges;
    G.LastHandId=Version>=5?LastHandId:NAME_None;
    G.NudgesThisSpin=Version>=5?NudgesThisSpin:0;
    G.ExtraChips=ExtraChips;
    G.ExtraMult=ExtraMult;
    G.Boost=Boost;
    G.Route=Route;
    G.PurchasedMask=PurchasedMask;
    G.RewardChoices=RewardChoices;
    G.ReserveTickets=ReserveTickets;
    G.AltarUseCount=AltarUseCount;
    G.LuckMeter=LuckMeter;
    G.SampleCount=SampleCount;
    G.GambleUses=GambleUses;
    G.Interest=Interest;
    G.RunSpins=RunSpins;
    G.FreeAdds=FreeAdds;
    G.FreeCuts=FreeCuts;
    G.PaidReplacements=Version>=15?PaidReplacements:0;
    G.RoundScore=RoundScore;
    G.LastGain=LastGain;
    G.RunBest=RunBest;
    G.bOverkill=bOverkill;
    G.bDismantled=bDismantled;
    G.bLastAnvilCursed=bLastAnvilCursed;
    G.Hand=Hand;
    G.BossTicket=BossTicket;
    G.Boss=Boss;
    G.BlindName=BlindName;
    G.BossText=BossText;
    G.BossDeck=BossDeck;
    G.BossCycle=BossCycle;
    G.BossBase=Version>=12?BossBase:0;
    G.Circuit=Version>=12?Circuit:FSlatroBossState{};
    if (Version>=4 && Version<12 && G.BossDeck.Num()==9)
    {
        // Extend the current block in place. The preview is a promise, even on the map.
        G.BossBase=BossCycle*9;
        G.BossCycle=0;
        const int32 FirstFree=Ante-G.BossBase;
        FRandomStream Shuffle(Seed^0x713);
        for (int32 I=10;I<=G.BossCount;++I) G.BossDeck.Add(ESlatroBossGimmick(I));
        for (int32 I=G.BossCount-1;I>FirstFree;--I) G.BossDeck.Swap(I,Shuffle.RandRange(FirstFree,I));
    }
    G.NoiseReel=NoiseReel;
    G.PendingSpinPenalty=PendingSpinPenalty;
    G.ResolvedChoices=ResolvedChoices;
    if (Version<4) G.PrepareBossDeck(Seed,true);
    G.Display=Display;
    G.ReelIndices=ReelIndices;
    G.OwnedTickets=OwnedTickets;
    G.ActiveEventStations=ActiveEventStations;
    G.StationStock=Version>=11?StationStock:TArray<FSlatroStationStock>();
    G.bLegacyGear=Version>=11?bLegacyGear:(GamePhase==ERunPhase::Event && !G.Gears.Offers.IsEmpty());
    G.Offers=Offers;
    G.ComboOffers=ComboOffers;
    G.ModOffers=ModOffers;
    G.OwnedVouchers=OwnedVouchers;
    G.ComboLevels=ComboLevels;
    G.JokerUpgradePurchases=JokerUpgradePurchases;
    G.Copies=Copies;
    G.WildSelections.Reset();
    if (Version>=7) G.WildSelections=WildSelections;
    else for (auto& Strip:G.ReelStrips) for (auto& Cell:Strip) Cell.bWild=false;
    G.ActiveBag=ActiveBag;
    G.BaySlots=Version>=13?BaySlots:TArray<int32>{};
    G.StashSlots=Version>=14?StashSlots:TArray<int32>{};
    G.StorageStash=StorageStash;
    if (Version<3)
    {
        if (GamePhase==ERunPhase::Ready || GamePhase==ERunPhase::Nudging)
        {
            G.Offers.Reset(); G.ComboOffers.Reset(); G.ModOffers.Reset(); G.ActiveEventStations.Reset();
        }
        G.MigrateRoute(Seed);
    }
}

FString USlatroGameSubsystem::Slot(const TCHAR* Name) const
{
    return FString(bSessionQA?TEXT("SLATRO_SessionQA2_"):TEXT("SLATRO_"))+Name;
}

void USlatroGameSubsystem::ReloadSlot()
{
    const FString Name=Slot(TEXT("ActiveRun"));
    bHasSlot=UGameplayStatics::DoesSaveGameExist(Name,0);
    SavedRun=bHasSlot?Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromSlot(Name,0)):nullptr;
    if(SavedRun && !SavedRun->CanRestore(*this)) SavedRun=nullptr;
}

void USlatroGameSubsystem::LoadProfile()
{
    if(!bNoSave)
    {
        const FString High=Slot(TEXT("HighScore")), User=Slot(TEXT("UserSettings"));
        if(UGameplayStatics::DoesSaveGameExist(High,0))
            if(auto* Data=Cast<USlatroSaveGame>(UGameplayStatics::LoadGameFromSlot(High,0)))
            {
                Records=Data->ReadRecords();
            }
        if(UGameplayStatics::DoesSaveGameExist(User,0))
            Settings=Cast<USlatroUserSettings>(UGameplayStatics::LoadGameFromSlot(User,0));
        ReloadSlot();
    }
    if(!Settings)
    {
        Settings=NewObject<USlatroUserSettings>();
        if(!bNoSave && !bSessionQA) GConfig->GetBool(TEXT("SLATRO.Display"),TEXT("ReduceMotion"),Settings->bReduced,GGameUserSettingsIni);
    }
    for(int32* V:{&Settings->Master,&Settings->Machine,&Settings->Scoring}) *V=FMath::Clamp(*V,0,100);
    Speed=Settings->Speed==2 || Settings->Speed==4?Settings->Speed:1;
}

void USlatroGameSubsystem::SaveSettings()
{
    Settings->Speed=int32(Speed);
    if(!bNoSave && !UGameplayStatics::SaveGameToSlot(Settings,Slot(TEXT("UserSettings")),0))
        Tell(TEXT("설정을 저장할 수 없습니다"));
}

bool USlatroGameSubsystem::ResumeRun()
{
    if(!bAtMenu || Busy() || !SavedRun || !SavedRun->CanRestore(*this)) return false;
    if(GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Flow);
    NextNudge=0;
    SavedRun->Restore(*this);
    Notice.Reset();
    bAtMenu=false;
    Phase=SavedRun->GamePhase;
    if (SavedRun->Version<USlatroRunSaveGame::CurrentVersion) SaveRun();
    OnPhaseChanged.Broadcast(Phase);
    OnStateChanged.Broadcast();
    return true;
}

void USlatroGameSubsystem::BeginRun()
{
    if(Busy()) return;
    ++RunEpoch;
    NextRun=nullptr;
    bManualPending=false;
    bAtMenu=false;
    StartNewRun();
}

void USlatroGameSubsystem::SaveRun(bool bManual,bool bReturn)
{
#if WITH_EDITOR
    if (bLinking) ++GearSaveRequests;
#endif
    if(bNoSave || bAtMenu || bDeleting || Phase==ERunPhase::GameOver) return;
    bReturnPending|=bReturn;
    bManualPending|=bManual;
    // Wait for FinishSpin or FinishScore. The scoring queue has already applied growth.
    if(Machine.IsDispatching() || Phase==ERunPhase::Spinning || Phase==ERunPhase::Scoring) return;
    NextRun=NewObject<USlatroRunSaveGame>();
    NextRun->Capture(*this);
    PumpRun();
}

void USlatroGameSubsystem::DeleteRun()
{
    if(bNoSave || bDeleting) return;
    ++RunEpoch;
    bDeleting=true;
    NextRun=nullptr;
    bManualPending=false;
    PumpRun();
}

void USlatroGameSubsystem::PumpRun()
{
    if(bWritingRun) return;
    const FString Name=Slot(TEXT("ActiveRun"));
    if(bDeleting)
    {
        const bool Ok=!UGameplayStatics::DoesSaveGameExist(Name,0) || UGameplayStatics::DeleteGameInSlot(Name,0);
        bDeleting=false;
        if(Ok)
        {
            bHasSlot=false;
            SavedRun=nullptr;
            if(Phase!=ERunPhase::GameOver || bReturnPending) bAtMenu=true;
            Notice.Reset();
        }
        else Tell(TEXT("진행 데이터를 삭제하지 못했습니다. 다시 시도하세요."));
        bReturnPending=false;
        OnStateChanged.Broadcast();
        return;
    }
    if(!NextRun) return;
    WritingRun=NextRun;
    NextRun=nullptr;
    bWritingRun=true;
    const uint64 Epoch=RunEpoch;
    FAsyncSaveGameToSlotDelegate Done;
    Done.BindWeakLambda(this,[this,Epoch](const FString&,int32,bool Ok)
    {
        bWritingRun=false;
        if(Epoch==RunEpoch && Ok) { SavedRun=WritingRun; bHasSlot=true; }
        WritingRun=nullptr;
        if(NextRun || bDeleting) { PumpRun(); return; }
        if(Epoch!=RunEpoch) return;
        if(!Ok) Tell(TEXT("진행 저장 실패 · 다시 시도하세요"));
        else if(bReturnPending) { bAtMenu=true; Notice.Reset(); }
        else if(bManualPending) Tell(TEXT("진행 상태를 저장했습니다"));
        bReturnPending=bManualPending=false;
        OnStateChanged.Broadcast();
    });
    UGameplayStatics::AsyncSaveGameToSlot(WritingRun,Name,0,Done);
}
