#include "SlatroGameSubsystem.h"

namespace
{
    using Node=ESlatroMapNodeType;
    using State=ESlatroGamePhase;
    bool Service(Node Type)
    {
        return Type==Node::Shop || Type==Node::Workshop || Type==Node::Event;
    }
}

void FSlatroRoute::Generate(int32 Seed)
{
    Nodes.Reset(); Path.Reset(); Current=INDEX_NONE;
    FRandomStream Stream(Seed);
    int32 Prev=0, Width=0;
    for (int32 Floor=1;Floor<=6;++Floor)
    {
        const int32 Start=Nodes.Num();
        const int32 Count=(Floor==1 || Floor==6)?1:Stream.RandRange(2,3);
        Nodes.AddDefaulted(Count);
        // Join adjacent rows monotonically. Every port has an input and an output.
        for (int32 i=0;i<Width;++i)
        {
            auto& Links=Nodes[Prev+i].Next;
            // Every overlapping lane, including the middle outlet of a 1 -> 3 fork.
            const int32 First=i*Count/Width, Last=((i+1)*Count-1)/Width;
            for (int32 Lane=First;Lane<=Last;++Lane) Links.Add(Start+Lane);
        }
        if (Width>1 && Width==Count)
        {
            const int32 At=Stream.RandRange(0,Width-2);
            const int32 Side=Stream.RandRange(0,1);
            Nodes[Prev+At+Side].Next.AddUnique(Start+At+1-Side);
        }
        TArray<Node> Used;
        for (int32 i=0;i<Count;++i)
        {
            auto& N=Nodes[Start+i];
            N.Floor=Floor;
            if (Floor==1) { N.Type=Node::Battle; continue; }
            if (Floor==6) { N.Type=Node::Boss; continue; }
            TArray<Node> Types={Node::Battle,Node::Elite,Node::Shop,Node::Workshop,Node::Event};
            for (int32 j=0;j<Width;++j)
            {
                const auto& From=Nodes[Prev+j];
                if (From.Type!=Node::Battle && From.Next.Contains(Start+i)) Types.Remove(From.Type);
            }
            if (Floor==5 && i==0) Types.RemoveAll([](Node T){return !Service(T);});
            auto Fresh=Types.FilterByPredicate([&](Node T){return !Used.Contains(T);});
            const auto& Pool=Fresh.IsEmpty()?Types:Fresh;
            N.Type=Pool[Stream.RandRange(0,Pool.Num()-1)];
            Used.Add(N.Type);
        }
        Prev=Start; Width=Count;
    }
}

bool FSlatroRoute::Valid() const
{
    // V3–5 saves may already contain a two- or three-start topology. Never
    // collapse those IDs on load, even if the player has yet to pick a start.
    if (Nodes.Num()<10 || Nodes.Num()>16 || Path.Num()>6) return false;
    int32 Width[7]={};
    bool Stop=false;
    TSet<int32> Incoming;
    for (int32 i=0;i<Nodes.Num();++i)
    {
        const auto& N=Nodes[i];
        if (N.Floor<1 || N.Floor>6 || N.Type>Node::Boss ||
            (i && Nodes[i-1].Floor>N.Floor) || (N.Floor==1 && N.Type!=Node::Battle) ||
            (N.Floor>1 && !Incoming.Contains(i)) || (N.Floor==6)!=(N.Type==Node::Boss) ||
            (N.Floor==6)!=N.Next.IsEmpty()) return false;
        if (N.Floor==5 && Service(N.Type)) Stop=true;
        ++Width[N.Floor];
        if (N.Next.Num()>3) return false;
        for (int32 Port=0;Port<N.Next.Num();++Port)
        {
            const int32 Id=N.Next[Port];
            if (N.Next.IndexOfByKey(Id)!=Port || !Nodes.IsValidIndex(Id) || Nodes[Id].Floor!=N.Floor+1 ||
                (N.Type!=Node::Battle && Nodes[Id].Type==N.Type)) return false;
            Incoming.Add(Id);
        }
    }
    if (Width[1]<1 || Width[1]>3 || (Width[1]==1 && Nodes[0].Next.Num()!=Width[2])) return false;
    for (int32 F=2;F<=5;++F) if (Width[F]<2 || Width[F]>3) return false;
    for (int32 i=0;i<Path.Num();++i)
        if (!Nodes.IsValidIndex(Path[i]) || Nodes[Path[i]].Floor!=i+1 ||
            (i && !Nodes[Path[i-1]].Next.Contains(Path[i]))) return false;
    return Stop && Width[6]==1 && Current==(Path.IsEmpty()?INDEX_NONE:Path.Last());
}

bool FSlatroRoute::SameAs(const FSlatroRoute& Other) const
{
    if (Current!=Other.Current || Path!=Other.Path || Nodes.Num()!=Other.Nodes.Num()) return false;
    for (int32 i=0;i<Nodes.Num();++i)
        if (Nodes[i].Type!=Other.Nodes[i].Type || Nodes[i].Floor!=Other.Nodes[i].Floor ||
            Nodes[i].Next!=Other.Nodes[i].Next) return false;
    return true;
}

bool FSlatroRoute::HasSingleStart() const
{
    return Nodes.Num()>=2 && Nodes[0].Floor==1 && Nodes[1].Floor==2;
}

bool FSlatroRoute::CanEnter(int32 Id) const
{
    if (!Nodes.IsValidIndex(Id) || Path.Contains(Id)) return false;
    if (Current==INDEX_NONE) return Path.IsEmpty() && Nodes[Id].Floor==1;
    return Nodes.IsValidIndex(Current) && !Path.IsEmpty() && Path.Last()==Current &&
        Nodes[Id].Floor==Nodes[Current].Floor+1 && Nodes[Current].Next.Contains(Id);
}

void FSlatroRoute::TraceTo(int32 Id)
{
    Path.Reset(); Current=Id;
    while (Nodes.IsValidIndex(Id))
    {
        Path.Insert(Id,0);
        Id=Nodes.IndexOfByPredicate([Id](const FSlatroMapNode& N){return N.Next.Contains(Id);});
    }
}

bool USlatroGameSubsystem::IsService() const
{
    return Phase==State::Shop || Phase==State::Workshop || Phase==State::Event || Phase==State::HubShopAndEvents;
}

bool USlatroGameSubsystem::AtService(ESlatroGamePhase Kind) const
{
    return Phase==Kind || Phase==State::HubShopAndEvents;
}

// Shuffle independently of combat and shop draws. Never redraw a preview on entry.
void USlatroGameSubsystem::PrepareBossDeck(int32 Seed,bool bLegacy)
{
    using Kind=ESlatroBossGimmick;
    const int32 Cycle=(Ante-1-BossBase)/BossCount;
    if (!bLegacy && Cycle==BossCycle && BossDeck.Num()==BossCount) return;
    const Kind Previous=BossDeck.IsEmpty()?Kind::None:BossDeck.Last();
    FRandomStream Stream(Seed ^ int32(uint32(Cycle)*7919u));
    BossCycle=Cycle;
    BossDeck.Reset();
    for (int32 i=1;i<=BossCount;++i) BossDeck.Add(Kind(i));
    for (int32 i=BossCount-1;i>0;--i) BossDeck.Swap(i,Stream.RandRange(0,i));
    if (BossDeck[0]==Previous) BossDeck.Swap(0,Stream.RandRange(1,BossCount-1));
    if (bLegacy)
    {
        // Preserve the old first three appointments and any active endless boss.
        const Kind Endless[]={Kind::TaxMan,Kind::EdgeLock,Kind::HeavyLever,Kind::NoCherry};
        const int32 Index=(Ante-1-BossBase)%BossCount;
        const Kind Current=Boss!=Kind::None?Boss:Ante<=3?Kind(Ante):Endless[(Ante-4)%4];
        BossDeck.Swap(Index,BossDeck.IndexOfByKey(Current));
        if (!Cycle)
            for (int32 i=0;i<FMath::Min(Index,3);++i)
                if (Kind(i+1)!=Current) BossDeck.Swap(i,BossDeck.IndexOfByKey(Kind(i+1)));
    }
}

ESlatroBossGimmick USlatroGameSubsystem::UpcomingBoss() const
{
    return BossDeck[(Ante-1-BossBase)%BossCount];
}

void USlatroGameSubsystem::OpenMap(int32 NewAnte)
{
    PaidReplacements=0;
    WildSelections.Reset();
    Gears.Leave(); StationStock.Reset(); bLegacyGear=false;
    Circuit={};
    Ante=NewAnte;
    PrepareBossDeck(Dice.GetCurrentSeed());
    NoiseReel=INDEX_NONE; ResolvedChoices.Reset();
    BlindIndex=(Ante-1)*3;
    Route.Generate(Dice.RandRange(1,MAX_int32/2));
    Offers.Reset(); ComboOffers.Reset(); ModOffers.Reset(); ActiveEventStations.Reset();
    PurchasedMask=0; RewardChoices.Reset();
    BlindName=TEXT("경로 선택");
    Boss=ESlatroBossGimmick::None;
    BossText.Reset();
    RoundScore=0;
    TargetScore=ComputeTargetScore(Ante,0);
    BlindReward=ComputeBlindReward(Ante,0);
    SpinsLeft=MaxSpins; NudgesLeft=MaxNudges;
    // A winning boss spin can earn more refunds than the next map's entire stock.
    Drive.Refunds=0;
    Drive.bBonusSpin=false;
    LastHandId=NAME_None; NudgesThisSpin=0;
    Hand=NAME_None; Copies.Reset(); Display=FScoringStep();
    ResetPlayback();
    ChangePhase(State::MapSelect);
    UpdateRecords();
}

bool USlatroGameSubsystem::EnterNode(int32 Id)
{
    if (Phase!=State::MapSelect || !Route.CanEnter(Id)) return false;
    Route.Current=Id; Route.Path.Add(Id);
    Notice.Reset();
    const Node Type=Route.Nodes[Id].Type;
    if (!Service(Type))
    {
        StartBlind((Ante-1)*3+(Type==Node::Boss?2:Type==Node::Elite?1:0));
        return true;
    }
    Phase=Type==Node::Shop?State::Shop:Type==Node::Workshop?State::Workshop:State::Event;
    if (Type==Node::Shop || Type==Node::Workshop) PaidReplacements=0;
    GenerateHubOffers();
    ChangePhase(Phase);
    return true;
}

void USlatroGameSubsystem::CompleteNode()
{
    if (BlindIndex%3==2)
    {
        if (Ante==3) ChangePhase(State::VictoryEndlessPrompt);
        else OpenMap(Ante+1);
        return;
    }
    const bool Elite=BlindIndex%3==1;
    RewardChoices=DrawCartridges(3,Elite);
    if (Elite)
    {
        const auto Pool=Tickets->GetRowNames();
        BossTicket=Pool[Dice.RandRange(0,Pool.Num()-1)];
        if (OwnedTickets.Num()<2) OwnedTickets.Add(BossTicket);
        else ReserveTickets.Add(BossTicket);
    }
    ChangePhase(State::Reward);
}

bool USlatroGameSubsystem::ClaimReward(int32 Index)
{
    if (Phase!=State::Reward) return false;
    if (Index==INDEX_NONE) Gold+=3;
    else
    {
        if (!RewardChoices.IsValidIndex(Index)) return false;
        if (!AddCard(RewardChoices[Index]).IsValid()) return Tell(TEXT("슬롯이 가득 찼습니다. 카트리지를 판매하거나 건너뛰세요"));
    }
    RewardChoices.Reset();
    ChangePhase(State::MapSelect);
    return true;
}

void USlatroGameSubsystem::ContinueRun()
{
    if (!IsService() && Phase!=State::VictoryEndlessPrompt) return;
    if (Phase==State::VictoryEndlessPrompt && !Offers.IsEmpty())
    {
        ChangePhase(State::HubShopAndEvents); // Legacy endless prompt with unspent purchases.
        return;
    }
    Gears.Leave(); StationStock.Reset(); bLegacyGear=false;
    Offers.Reset(); ComboOffers.Reset(); ActiveEventStations.Reset(); ModOffers.Reset();
    PurchasedMask=0; Notice.Reset(); ResolvedChoices.Reset();
    if (Route.Current!=INDEX_NONE && Route.Nodes[Route.Current].Type==Node::Boss) OpenMap(Ante+1);
    else ChangePhase(State::MapSelect);
}

void USlatroGameSubsystem::MigrateRoute(int32 Seed)
{
    // A local stream keeps both the legacy RNG and all existing purchases intact.
    Route.Generate(Seed);
    int32 Id=0;
    if (BlindIndex%3==1)
    {
        Id=Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Floor==2;});
        Route.Nodes[Id].Type=Node::Elite;
        for (int32 To:Route.Nodes[Id].Next)
            if (Route.Nodes[To].Type==Node::Elite) Route.Nodes[To].Type=Node::Battle;
    }
    if (BlindIndex%3==2) Id=Route.Nodes.Num()-1;
    Route.TraceTo(Id);
    if (Offers.Num()==7)
    {
        auto Candidates=Jokers->GetRowNames();
        Candidates.RemoveAll([&](FName Key){return Offers.Contains(Key) || UpgradeLevel(Key)>=10;});
        Candidates.Sort(FNameLexicalLess());
        Offers.Insert(Candidates.IsEmpty()?NAME_None:Candidates[uint32(Seed)%Candidates.Num()],4);
        for (int32 i=0;i<8;++i) if (Offers[i].IsNone()) PurchasedMask|=1<<i;
    }
}
