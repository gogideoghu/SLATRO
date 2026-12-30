#include "SlatroGameSubsystem.h"

namespace
{
    bool Single(const FJokerCardInstance& J, FName Id)
    {
        return J.Abilities.Num()==1 && J.Abilities[0].JokerId==Id && !J.bIsCursed;
    }

    int64 Charge(int64 Base,bool VIP)
    {
        return VIP?FMath::Max<int64>(1,Base*3/4):Base;
    }

}
bool USlatroGameSubsystem::CanManage() const
{
    if (bCommittingCards || Machine.IsDispatching()) return false;
    return Phase==ESlatroGamePhase::Ready || Phase==ESlatroGamePhase::Nudging || IsService() ||
        Phase==ESlatroGamePhase::MapSelect || Phase==ESlatroGamePhase::Reward;
}

TArray<FName> USlatroGameSubsystem::DrawCartridges(int32 Count, bool bEliteReward)
{
    return DrawPool(Count,bEliteReward,0);
}

TArray<FName> USlatroGameSubsystem::DrawPool(int32 Count, bool bEliteReward, int32 MinimumFirst)
{
    // Stage 1 is independent of pool sizes and upgrade eligibility.
    static constexpr int32 Odds[][4]={{56,28,12,4},{36,30,22,12},{22,26,30,22},{0,35,40,25}};
    const auto& Weights=Odds[bEliteReward?3:FMath::Clamp(Ante,1,3)-1];
    TSet<FName> Mergeable;
    for (const auto* List:{&ActiveBag,&StorageStash})
        for (const auto& Card:*List)
            if (!Card.IsFused() && !Card.bIsCursed && Card.Abilities[0].Level<10)
                Mergeable.Add(Card.Abilities[0].JokerId);

    TArray<FName> Pools[4];
    for (FName Id:Jokers->GetRowNames())
        if (UpgradeLevel(Id)<10) Pools[int32(Joker(Id).Tier())].Add(Id);
    TArray<FName> Picks;
    auto Weight=[&](FName Id){return Mergeable.Contains(Id)?19:10;};
    while (Picks.Num()<Count)
    {
        const int32 First=Picks.IsEmpty()?MinimumFirst:0;
        int32 Total=0;
        for (int32 i=First;i<4;++i) if (!Pools[i].IsEmpty()) Total+=Weights[i];
        if (!Total) break;
        int32 Roll=Dice.RandRange(1,Total);
        int32 Tier=First;
        while (Tier<3 && (Pools[Tier].IsEmpty() || (Roll-=Weights[Tier])>0)) ++Tier;
        auto& Cards=Pools[Tier];

        // Stage 2 samples without replacement. Integer weights preserve the 1.9 ratio.
        int32 Sum=0;
        for (FName Id:Cards) Sum+=Weight(Id);
        int32 Pick=Dice.RandRange(1,Sum);
        int32 Index=0;
        while (Index<Cards.Num()-1 && (Pick-=Weight(Cards[Index]))>0) ++Index;
        Picks.Add(Cards[Index]);
        Cards.RemoveAtSwap(Index);
    }
    return Picks;
}

void USlatroGameSubsystem::GenerateHubOffers()
{
    if (Phase==ESlatroGamePhase::Event && !ActiveEventStations.IsEmpty()) return;
    auto Draw=[&](TArray<FName>& Pool) -> FName
    {
        if (Pool.IsEmpty()) return NAME_None;
        int I=Dice.RandRange(0,Pool.Num()-1);
        FName Id=Pool[I];
        Pool.RemoveAtSwap(I);
        return Id;
    };
    PurchasedMask=0;
    if (AtService(ESlatroGamePhase::Event))
    {
        ResolvedChoices.Reset();
        AltarUseCount=GambleUses=0;
        bDismantled=false;
        DrawStations();
    }
    if (AtService(ESlatroGamePhase::Shop))
    {
        Offers=DrawPool(5,false,Ante==1?1:2);
        Offers.SetNum(5);
        auto Items=Tickets->GetRowNames();
        auto Perks=Vouchers->GetRowNames();
        Perks.RemoveAll([this](FName Id){return OwnedVouchers.Contains(Id);});
        Offers.Add(Draw(Items)); Offers.Add(Draw(Items)); Offers.Add(Draw(Perks));
        auto Hands=ComboOrder;
        ComboOffers={Draw(Hands),Draw(Hands)};
    }
    if (AtService(ESlatroGamePhase::Workshop))
    {
        TArray<FName> Mods={"foil","holo","poly","gold","glass","mult","inject","diamond_pack","compress"};
        ModOffers={Draw(Mods),Draw(Mods)};
    }
}

int32 USlatroGameSubsystem::UpgradeLevel(FName Id) const
{
    for(const auto& Card:ActiveBag) if(Single(Card,Id)) return Card.Abilities[0].Level;
    return 0;
}

int32 USlatroGameSubsystem::Price(int32 Cost) const
{
    return int32(Charge(Cost,OwnedVouchers.Contains("vip_discount")));
}

int32 USlatroGameSubsystem::OfferPrice(int32 Slot) const
{
    if (!Offers.IsValidIndex(Slot) || Sold(Slot) || Offers[Slot].IsNone()) return 0;
    const FName Id=Offers[Slot];
    if (Slot<5) return Price(FMath::RoundToInt(Joker(Id).BaseCost*FMath::Pow(1.65,double(UpgradeLevel(Id)))));
    return Price(Slot<7 ? Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Price"))->BaseCost :
        Vouchers->FindRow<FSlatroVoucherRow>(Id,TEXT("Price"))->BaseCost);
}

int32 USlatroGameSubsystem::LevelPrice(FName Id) const
{
    return Price(3+(Combo(Id).BaseMult>=6?1:0)+2*(ComboLevels.FindRef(Id)-1));
}

bool USlatroGameSubsystem::UpgradeCombo(FName Id)
{
    if (!AtService(ESlatroGamePhase::Shop) || !ComboLevels.Contains(Id) || !ComboOffers.Contains(Id)) return false;
    const int Cost=LevelPrice(Id);
    if (Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    Gold-=Cost;
    ++ComboLevels[Id];
    ComboOffers[ComboOffers.IndexOfByKey(Id)]=NAME_None;
    return Tell(Combo(Id).DisplayName+TEXT(" 레벨 상승"),true);
}

int32 USlatroGameSubsystem::ModPrice(FName Type) const
{
    return Price(Type=="poly"?6:Type=="glass" || Type=="holo"?5:4);
}

bool USlatroGameSubsystem::BuyMod(int32 Slot)
{
    if(Machine.IsDispatching() || !AtService(ESlatroGamePhase::Workshop) || !ModOffers.IsValidIndex(Slot) || ModOffers[Slot].IsNone()) return false;
    const FName Id=ModOffers[Slot];
    const int32 Cost=ModPrice(Id);
    if(Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    if(Id=="inject" || Id=="diamond_pack") FreeAdds+=2;
    else if(Id=="compress") FreeCuts+=5;
    else
    {
        TArray<FIntPoint> Plain;
        for (int32 R=0;R<ReelStrips.Num();++R)
            for (int32 I=0;I<ReelStrips[R].Num();++I)
                if (ReelStrips[R][I].EnhancementId.IsNone()) Plain.Emplace(R,I);
        const int32 Count=(Id=="foil" || Id=="gold")?2:1;
        if(Plain.Num()<Count) return Tell(TEXT("강화되지 않은 칸이 부족합니다"));
        for(int i=0;i<Count;++i)
        {
            int32 Pick=Dice.RandRange(0,Plain.Num()-1);
            const FIntPoint At=Plain[Pick];
            auto& Face=ReelStrips[At.X][At.Y];
            const auto Before=Face;
            Face.EnhancementId=Id;
            CommitCell(ESlatroCause::Workshop,At.X,At.Y,Before,Face,0,Id);
            Plain.RemoveAtSwap(Pick);
        }
    }
    Gold-=Cost;
    ModOffers[Slot]=NAME_None;
    return Tell(TEXT("릴 개조 상품 적용 완료"),true);
}

int64 USlatroGameSubsystem::ReplacementPrice(int32 Paid) const
{
    // Round each undiscounted step half up. Even a corrupt counter stops as
    // soon as the quote exceeds every possible wallet, including with VIP.
    constexpr int64 Start=3, Numerator=3, Denominator=2;
    const bool VIP=OwnedVouchers.Contains("vip_discount");
    int64 Base=Start;
    for (int32 I=0;I<Paid && Charge(Base,VIP)<=MAX_int32;++I)
        Base=(Base*Numerator+Denominator/2)/Denominator;
    return Charge(Base,VIP);
}

int64 USlatroGameSubsystem::EditCost(FName Mode,FName Id) const
{
    if(Mode=="replace") return ReplacementPrice(PaidReplacements);
    if(Mode=="add") return FreeAdds?0:Price(Id=="seven"?5:4);
    if(Mode=="cut") return FreeCuts?0:Price(4);
    return Price(3);
}

bool USlatroGameSubsystem::EditReel(int32 Reel,int32 Index,FName Mode,FName Id)
{
    if(Machine.IsDispatching() || !AtService(ESlatroGamePhase::Workshop) || !ReelStrips.IsValidIndex(Reel) ||
        !ReelStrips[Reel].IsValidIndex(Index)) return false;
    auto& Strip=ReelStrips[Reel];
    int32& Center=ReelIndices[Reel];
    FReelCell Empty;
    Empty.SymbolId=NAME_None;
    const auto Before=Mode=="add"?Empty:Strip[Index];
    const int64 Cost=EditCost(Mode,Id);
    if(Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    if(Mode=="cut")
    {
        if(Strip[Index].bWild) return Tell(TEXT("WILD 칸은 이번 게임이 끝날 때까지 유지됩니다"));
        if(Strip.Num()<=5) return Tell(TEXT("릴마다 최소 5칸이 필요합니다"));
        Strip.RemoveAt(Index);
        if(Index<Center) --Center;
        Center%=Strip.Num();
        if(FreeCuts) --FreeCuts;
    }
    else if(Mode=="enhance")
    {
        if(Id.IsNone() || Id=="plain" || !Enhancements->GetRowMap().Contains(Id)) return false;
        if(Strip[Index].EnhancementId==Id) return Tell(TEXT("이미 같은 강화가 있습니다"));
        Strip[Index].EnhancementId=Id;
    }
    else if(Mode=="replace" || Mode=="add")
    {
        if(!Symbols->GetRowMap().Contains(Id)) return false;
        if(Mode=="add")
        {
            if(Strip.Num()>=20) return Tell(TEXT("릴 한 개의 최대 길이는 20칸입니다"));
            FReelCell Added;
            Added.SymbolId=Id;
            Strip.Insert(Added,Index+1);
            if(Index<Center) ++Center;
            if(FreeAdds) --FreeAdds;
        }
        else
        {
            if(Strip[Index].SymbolId==Id) return Tell(TEXT("이미 같은 심볼입니다"));
            Strip[Index].SymbolId=Id;
        }
    }
    else return false;
    Gold-=int32(Cost);
    if (Mode=="replace" && Cost>0) ++PaidReplacements;
    Copies.Remove(Reel);
    const int32 Changed=Mode=="add"?Index+1:Index;
    CommitCell(ESlatroCause::Workshop,Reel,Changed,Before,Mode=="cut"?Empty:Strip[Changed],0,Mode);
    return Tell(FString::Printf(TEXT("%d번 릴 변경 완료 · %d칸"),Reel+1,Strip.Num()),true);
}

bool USlatroGameSubsystem::EnhanceReel(int32 Reel,FName Id)
{
    return ReelIndices.IsValidIndex(Reel) && EditReel(Reel,ReelIndices[Reel],"enhance",Id);
}

FJokerCardInstance USlatroGameSubsystem::CreateJokerInstance(FName Id) const
{
    FJokerCardInstance Card;
    if (!Jokers || !Jokers->GetRowMap().Contains(Id)) return Card;
    Card.InstanceUid=FGuid::NewGuid();
    auto& Ability=Card.Abilities.AddDefaulted_GetRef();
    Ability.JokerId=Id;
    Ability.Level=1;
    Ability.StoredMult=Joker(Id).InitialStoredMult;
    return Card;
}

void USlatroGameSubsystem::CombineAbility(FJokerAbilityInstance& Target,const FJokerAbilityInstance& Source) const
{
    check(Target.JokerId==Source.JokerId);
    Target.Level=FMath::Min(10,Target.Level+Source.Level);
    // Combine the two earned increments, keeping the starting factor only once.
    for (FName Learned:Source.Learned) Target.Learned.AddUnique(Learned);
    Target.StoredMult+=Source.StoredMult-Joker(Source.JokerId).InitialStoredMult;
}

using ECardBox=ESlatroCardContainer;

int32 USlatroGameSubsystem::CardCapacity(ECardBox Container) const
{
    return Container==ECardBox::Equipped?MaxBagSlots:Container==ECardBox::Stash?MaxStashSlots:0;
}

int32 USlatroGameSubsystem::CardSlot(ECardBox Container,int32 Order) const
{
    const auto& List=Container==ECardBox::Equipped?ActiveBag:StorageStash;
    const auto& Slots=Container==ECardBox::Equipped?BaySlots:StashSlots;
    if (!List.IsValidIndex(Order)) return INDEX_NONE;
    return Slots.IsEmpty()?Order:Slots[Order];
}

int32 USlatroGameSubsystem::CardOrder(FSlatroCardSlot Address) const
{
    if (Address.Index<0 || Address.Index>=CardCapacity(Address.Container)) return INDEX_NONE;
    const auto& Slots=Address.Container==ECardBox::Equipped?BaySlots:StashSlots;
    if (!Slots.IsEmpty()) return Slots.Find(Address.Index);
    const auto& List=Address.Container==ECardBox::Equipped?ActiveBag:StorageStash;
    return List.IsValidIndex(Address.Index)?Address.Index:INDEX_NONE;
}

const FJokerCardInstance* USlatroGameSubsystem::CardAt(FSlatroCardSlot Address) const
{
    const auto& List=Address.Container==ECardBox::Equipped?ActiveBag:StorageStash;
    const int32 Order=CardOrder(Address);
    return List.IsValidIndex(Order)?&List[Order]:nullptr;
}

int32 USlatroGameSubsystem::FirstFreeSlot(ECardBox Container) const
{
    const auto& Slots=Container==ECardBox::Equipped?BaySlots:StashSlots;
    for (int32 I=0;I<Slots.Num();++I) if (Slots[I]!=I) return I;
    const int32 Count=Container==ECardBox::Equipped?ActiveBag.Num():StorageStash.Num();
    return Count<CardCapacity(Container)?Count:INDEX_NONE;
}

int32 USlatroGameSubsystem::BaySlot(int32 Order) const { return CardSlot(ECardBox::Equipped,Order); }
int32 USlatroGameSubsystem::BayOrder(int32 Slot) const { return CardOrder({ECardBox::Equipped,Slot}); }
int32 USlatroGameSubsystem::FirstFreeBay() const { return FirstFreeSlot(ECardBox::Equipped); }

// Dense arrays remain the source of truth for scoring and storage effects.
// Materialize physical indices only when there is a gap before an occupied slot.
void USlatroGameSubsystem::InsertCard(FSlatroCardSlot To,FJokerCardInstance&& Card)
{
    auto& List=To.Container==ECardBox::Equipped?ActiveBag:StorageStash;
    auto& Slots=To.Container==ECardBox::Equipped?BaySlots:StashSlots;
    check(To.Index>=0 && To.Index<CardCapacity(To.Container) && !CardAt(To));
    if (Slots.IsEmpty() && To.Index==List.Num()) { List.Add(MoveTemp(Card)); return; }
    if (Slots.IsEmpty()) for (int32 I=0;I<List.Num();++I) Slots.Add(I);
    int32 At=0;
    while (At<Slots.Num() && Slots[At]<To.Index) ++At;
    List.Insert(MoveTemp(Card),At);
    Slots.Insert(To.Index,At);
    if (Slots.Last()==Slots.Num()-1) Slots.Reset();
}

FJokerCardInstance USlatroGameSubsystem::TakeCard(ECardBox Container,int32 Order,bool bKeepHole)
{
    auto& List=Container==ECardBox::Equipped?ActiveBag:StorageStash;
    auto& Slots=Container==ECardBox::Equipped?BaySlots:StashSlots;
    if (bKeepHole && Slots.IsEmpty() && Order<List.Num()-1)
        for (int32 I=0;I<List.Num();++I) Slots.Add(I);
    FJokerCardInstance Result=MoveTemp(List[Order]);
    List.RemoveAt(Order);
    if (!Slots.IsEmpty())
    {
        Slots.RemoveAt(Order);
        if (!Slots.IsEmpty() && Slots.Last()==Slots.Num()-1) Slots.Reset();
    }
    return Result;
}

FGuid USlatroGameSubsystem::AddCard(FName Id)
{
    const auto Box=ActiveBag.Num()<MaxBagSlots?ECardBox::Equipped:ECardBox::Stash;
    const int32 Hole=FirstFreeSlot(Box);
    if (Hole==INDEX_NONE) return {};
    FJokerCardInstance Card=CreateJokerInstance(Id);
    const FGuid Key=Card.InstanceUid;
    if (Key.IsValid()) InsertCard({Box,Hole},MoveTemp(Card));
    return Key;
}

bool USlatroGameSubsystem::Buy(int32 Slot)
{
    if (!AtService(ESlatroGamePhase::Shop) || !Offers.IsValidIndex(Slot) || Sold(Slot) || Offers[Slot].IsNone()) return false;
    const int Cost=OfferPrice(Slot);
    if (Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    FName Id=Offers[Slot];
    FString Msg=TEXT("구매 완료");
    if (Slot<5)
    {
        auto* Dupe=ActiveBag.FindByPredicate([&](const auto& Card){return Single(Card,Id);});
        if (Dupe)
        {
            if(Dupe->Abilities[0].Level>=10) return Tell(TEXT("최대 레벨입니다"));
            ++Dupe->Abilities[0].Level;
            Msg=Joker(Id).DisplayName+FString::Printf(TEXT(" Lv.%d"),Dupe->Abilities[0].Level);
        }
        else
        {
            const bool Store=ActiveBag.Num()>=MaxBagSlots;
            if(!AddCard(Id).IsValid()) return Tell(TEXT("카트리지 슬롯과 창고가 모두 찼습니다"));
            Msg=Store?TEXT("카트리지를 창고에 자동 보관했습니다"):TEXT("카트리지를 장착했습니다");
        }
    }
    else if (Slot<7)
    {
        if (OwnedTickets.Num()>=2) return Tell(TEXT("티켓은 두 장까지 소지할 수 있습니다"));
        OwnedTickets.Add(Id);
    }
    else
    {
        if (OwnedVouchers.Contains(Id)) return false;
        OwnedVouchers.Add(Id);
        if (Id=="extra_spin") ++MaxSpins;
        if (Id=="extra_nudge") ++MaxNudges;
    }
    PurchasedMask|=1<<Slot;
    Gold-=Cost;
    return Tell(Msg,true);
}

FJokerCardInstance* USlatroGameSubsystem::FindCard(FGuid Id)
{
    auto IsId=[=](auto& C){return C.InstanceUid==Id;};
    if (auto* C=ActiveBag.FindByPredicate(IsId)) return C;
    return StorageStash.FindByPredicate(IsId);
}

bool USlatroGameSubsystem::RemoveCard(FGuid Id)
{
    auto IsId=[=](const auto& C){return C.InstanceUid==Id;};
    for (const auto Box:{ECardBox::Equipped,ECardBox::Stash})
    {
        const auto& List=Box==ECardBox::Equipped?ActiveBag:StorageStash;
        const int32 Order=List.IndexOfByPredicate(IsId);
        if (Order==INDEX_NONE) continue;
        TakeCard(Box,Order,false);
        return true;
    }
    return false;
}

FGuid USlatroGameSubsystem::Match(const FJokerCardInstance& Card) const
{
    if (Card.IsFused() || Card.bIsCursed) return {};
    for (auto* List: {&ActiveBag,&StorageStash})
        for (const auto& Other: *List)
            if (Other.InstanceUid!=Card.InstanceUid && Single(Other,Card.Abilities[0].JokerId)) return Other.InstanceUid;
    return {};
}

int32 USlatroGameSubsystem::SellPrice(const FJokerCardInstance& Card) const
{
    if(Card.bIsCursed) return 0;
    int Cost=0,Level=1;
    for(const auto& A:Card.Abilities) {Cost+=Joker(A.JokerId).BaseCost; Level=FMath::Max(Level,A.Level);}
    return FMath::Max(2,Cost*Level/2);
}

bool USlatroGameSubsystem::Sell(FGuid Id)
{
    auto* Card=FindCard(Id);
    if(!CanManage() || !Card) return false;
    if(Card->bIsCursed) return Tell(TEXT("저주 카트리지는 암시장에서 정화하거나 작업대에서 분해하세요"));
    Gold+=SellPrice(*Card);
    RemoveCard(Id);
    return Tell(TEXT("판매 완료"),true);
}

bool USlatroGameSubsystem::CommitCards(FGuid Equipped,FGuid Removed,const FString& Message)
{
    TGuardValue<bool> Guard(bCommittingCards,true);
    if (Phase==ESlatroGamePhase::Nudging || Phase==ESlatroGamePhase::Ready) SanitizeControls();
    if (!Message.IsEmpty())
    {
        Notice=Message;
        NoticeUntil=FPlatformTime::Seconds()+2.6;
    }
    if (Equipped.IsValid() || Removed.IsValid()) OnEquipmentChanged.Broadcast(Equipped,Removed);
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}

bool USlatroGameSubsystem::MoveJokerBetweenBagAndStash(FGuid Id)
{
    if (Busy() || !CanManage()) return false;
    auto MatchId=[Id](const auto& C){return C.InstanceUid==Id;};
    const bool InBag=ActiveBag.ContainsByPredicate(MatchId);
    const auto From=InBag?ECardBox::Equipped:ECardBox::Stash;
    const auto To=InBag?ECardBox::Stash:ECardBox::Equipped;
    const int32 Order=(InBag?ActiveBag:StorageStash).IndexOfByPredicate(MatchId);
    if (Order==INDEX_NONE) return false;
    const int32 Hole=FirstFreeSlot(To);
    if (Hole==INDEX_NONE) return Tell(TEXT("빈자리가 없습니다. 교환할 카트리지를 고르세요"));
    // The original single-click command compacts a previously packed list.
    InsertCard({To,Hole},TakeCard(From,Order,false));
    return InBag?CommitCards({},Id,TEXT("카트리지를 창고에 보관했습니다")):
                 CommitCards(Id,{},TEXT("카트리지를 장착했습니다"));
}

bool USlatroGameSubsystem::SwapCards(FGuid First, FGuid Second)
{
    auto* A=FindCard(First);
    auto* B=FindCard(Second);
    if (Busy() || !CanManage() || !A || !B || A==B) return false;
    const bool InA=ActiveBag.ContainsByPredicate([&](const auto& C){return &C==A;});
    const bool InB=ActiveBag.ContainsByPredicate([&](const auto& C){return &C==B;});
    Swap(*A,*B);
    return CommitCards(InA==InB?FGuid{}:InA?Second:First,InA==InB?FGuid{}:InA?First:Second,
        TEXT("카트리지 교체 완료"));
}

bool USlatroGameSubsystem::ReorderActiveBag(int32 From, int32 To)
{
    if (Busy() || !CanManage() || From==To || !ActiveBag.IsValidIndex(From) || !ActiveBag.IsValidIndex(To)) return false;
    ActiveBag.Swap(From,To);
    return CommitCards();
}

bool USlatroGameSubsystem::CanMoveCard(FGuid Id,FSlatroCardSlot From,FSlatroCardSlot To) const
{
    if (bAtMenu || Busy() || !CanManage() || !Id.IsValid() || (From.Container==To.Container && From.Index==To.Index) ||
        To.Index<0 || To.Index>=CardCapacity(To.Container)) return false;
    const auto* Card=CardAt(From);
    if (!Card || Card->InstanceUid!=Id) return false;
    const auto* Target=CardAt(To);
    if (Target) return Target->InstanceUid.IsValid() && Target->InstanceUid!=Id;
    return From.Container==To.Container || FirstFreeSlot(To.Container)!=INDEX_NONE;
}

bool USlatroGameSubsystem::MoveCard(FGuid Id,FSlatroCardSlot From,FSlatroCardSlot To)
{
    if (!CanMoveCard(Id,From,To)) return false;
    const int32 At=CardOrder(From);
    const int32 Other=CardOrder(To);
    const bool Cross=From.Container!=To.Container;
    const bool FromBag=From.Container==ECardBox::Equipped;
    FGuid Incoming;
    if (Other!=INDEX_NONE)
    {
        if (!Cross && FromBag) return ReorderActiveBag(At,Other);
        auto& Source=(FromBag?ActiveBag:StorageStash)[At];
        auto& Target=(To.Container==ECardBox::Equipped?ActiveBag:StorageStash)[Other];
        Incoming=Target.InstanceUid;
        Swap(Source,Target);
    }
    else
    {
        // No save, effect dispatch or observer runs between extraction and insertion.
        InsertCard(To,TakeCard(From.Container,At,true));
    }
    if (!Cross) return CommitCards();
    return FromBag?CommitCards(Incoming,Id):CommitCards(Id,Incoming);
}

bool USlatroGameSubsystem::MergeIdenticalJokers(FGuid Source, FGuid Target)
{
    auto* A=FindCard(Source);
    auto* B=FindCard(Target);
    if (!CanManage() || !A || !B || A==B || A->bIsCursed || A->IsFused() || !Single(*B,A->Abilities[0].JokerId))
        return Tell(TEXT("같은 카트리지 두 장이 필요합니다. 저주받거나 융합된 카트리지는 합성할 수 없습니다"));
    if(B->Abilities[0].Level>=10) return Tell(TEXT("최대 레벨입니다"));
    CombineAbility(B->Abilities[0],A->Abilities[0]);
    RemoveCard(Source);
    OnFusion.Broadcast();
    return Tell(TEXT("카트리지 합성 완료"),true);
}

bool USlatroGameSubsystem::FuseTwoJokers(FGuid Primary, FGuid Secondary)
{
    auto* A=FindCard(Primary);
    auto* B=FindCard(Secondary);
    if (!A || !B || A==B || A->Abilities.Num()+B->Abilities.Num()>3)
        return Tell(TEXT("카트리지 2개를 고르세요. 회로는 최대 3개까지 융합됩니다"));
    const bool ToBag=ActiveBag.ContainsByPredicate([&](const auto& C){return C.InstanceUid==Primary || C.InstanceUid==Secondary;});
    FJokerCardInstance Joined=*A;
    Joined.Abilities.Append(B->Abilities);
    Joined.bIsCursed|=B->bIsCursed;
    RemoveCard(Primary);
    RemoveCard(Secondary);
    const auto Box=ToBag?ECardBox::Equipped:ECardBox::Stash;
    InsertCard({Box,FirstFreeSlot(Box)},MoveTemp(Joined));
    return true;
}

int32 USlatroGameSubsystem::StationCost(FName Id) const
{
    if(Id=="dismantle_bench" || Facility(Id) || IsChoice(Id)) return 0;
    return Price(Id=="upgrade_altar"?4+3*AltarUseCount:Id=="gambler_anvil"?2+2*GambleUses:3);
}

bool USlatroGameSubsystem::Station(FName Id, int32 Cost)
{
    if (!AtService(ESlatroGamePhase::Event) || !ActiveEventStations.Contains(Id)) return false;
    return Gold>=Cost || Tell(TEXT("골드가 부족합니다"));
}

bool USlatroGameSubsystem::UseFusionForge(FGuid Primary, FGuid Secondary)
{
    int Cost=StationCost("fusion_forge");
    if (!Station("fusion_forge",Cost) || !FuseTwoJokers(Primary,Secondary)) return false;
    Gold-=Cost;
    OnFusion.Broadcast();
    return Tell(TEXT("카트리지 융합 완료"),true);
}

bool USlatroGameSubsystem::UseUpgradeAltar(FGuid Id)
{
    auto* Card=FindCard(Id);
    int Cost=StationCost("upgrade_altar");
    if (!Card || !Station("upgrade_altar",Cost)) return false;
    if(!Card->Abilities.ContainsByPredicate([](const auto& A){return A.Level<10;})) return Tell(TEXT("최대 레벨입니다"));
    Gold-=Cost;
    ++AltarUseCount;
    for (auto& A:Card->Abilities) A.Level=FMath::Min(10,A.Level+1);
    return Tell(TEXT("카트리지 강화 · 모든 회로 +1 Lv"),true);
}

bool USlatroGameSubsystem::UseGamblersAnvil(FGuid Id)
{
    auto* Card=FindCard(Id);
    int Cost=StationCost("gambler_anvil");
    if (!Card || !Station("gambler_anvil",Cost)) return false;
    if(!Card->Abilities.ContainsByPredicate([](const auto& A){return A.Level<10;})) return Tell(TEXT("최대 레벨입니다"));
    Gold-=Cost;
    ++GambleUses;
    bLastAnvilCursed=Dice.FRand()>=.65f;
    for(auto& A:Card->Abilities) A.Level=FMath::Min(10,A.Level+(bLastAnvilCursed?1:2));
    Card->bIsCursed|=bLastAnvilCursed;
    return Tell(bLastAnvilCursed?TEXT("저주 카트리지 · +1 Lv · 판매 불가 · 장착 시 정산당 -$1"):TEXT("강화 성공! 모든 회로 +2 Lv"),true);
}

bool USlatroGameSubsystem::UseDismantleBench(FGuid Id, bool bCash)
{
    if (!FindCard(Id) || !Station("dismantle_bench",0)) return false;
    if(bDismantled) return Tell(TEXT("이번 방문에는 이미 분해 작업대를 이용했습니다"));
    bDismantled=true;
    RemoveCard(Id);
    if(!bCash)
    {
        for (auto& Pair:ComboLevels) ++Pair.Value;
        return Tell(TEXT("카트리지 분해 · 모든 족보 +1 Lv"),true);
    }
    Gold+=8;
    if(OwnedTickets.Num()>=2) return Tell(TEXT("카트리지 분해 · +$8 · 티켓 가득 참"),true);
    const auto Items=Tickets->GetRowNames();
    OwnedTickets.Add(Items[Dice.RandRange(0,Items.Num()-1)]);
    return Tell(TEXT("카트리지 분해 · +$8 · 티켓 획득"),true);
}

bool USlatroGameSubsystem::IsChoice(FName Id)
{
    return Id=="black_market" || Id=="overclock_bench" || Id=="scrap_salvage";
}

// Event upgrades retain the original enhancement roll. WILD belongs to the
// strip cell, independent of its symbol and breakable enhancement.
bool USlatroGameSubsystem::UpgradeEventCell(FName StationId,int32 Reel,int32 Index,FName EnhancementId)
{
    auto& Face=ReelStrips[Reel][Index];
    const auto Before=Face;
    const auto* Data=EventStations->FindRow<FSlatroEventStationRow>(StationId,TEXT("Event upgrade"));
    Face.EnhancementId=EnhancementId;
    if (!Face.bWild && Data && Data->WildChance>0.f && Dice.FRand()<Data->WildChance) Face.bWild=true;
    CommitCell(ESlatroCause::Station,Reel,Index,Before,Face,0,StationId);
    return Face.bWild && !Before.bWild;
}

bool USlatroGameSubsystem::ChooseEvent(FName Id,int32 Choice,FGuid Target)
{
    if (Machine.IsDispatching() || !IsChoice(Id) || !Station(Id,0) || ResolvedChoices.Contains(Id) ||
        Choice<0 || Choice>(Id=="scrap_salvage"?1:2)) return false;
    // Commit the choice and its effects in the same snapshot. Rejected inputs never spend a visit.
    auto Resolve=[&](const FString& Result)
    {
        ResolvedChoices.Add(Id);
        return Tell(Result,true);
    };
    if (Choice==2) return Resolve(TEXT("제안을 거절했습니다"));
    auto* Card=FindCard(Target);
    if (Id=="black_market")
    {
        if (Choice==1)
        {
            if (!Card || !Card->bIsCursed) return Tell(TEXT("정화할 저주 카트리지를 선택하세요"));
            if (Gold<6) return Tell(TEXT("정화하려면 $6이 필요합니다"));
            Gold-=6;
            Card->bIsCursed=false;
            return Resolve(TEXT("정화 완료 · 저주 해제  -$6"));
        }
        if (Target.IsValid() && (!Card || Card->bIsCursed)) return Tell(TEXT("저주가 없는 카트리지를 선택하세요"));
        if (ActiveBag.Num()>=MaxBagSlots && StorageStash.Num()>=MaxStashSlots)
            return Tell(TEXT("장착 슬롯이나 창고를 한 칸 비워 주세요"));
        const auto Draw=DrawPool(1,false,2);
        if (Draw.IsEmpty()) return Tell(TEXT("획득 가능한 희귀·전설 카트리지가 없습니다"));
        const FGuid Gift=AddCard(Draw[0]);
        if (!Gift.IsValid()) return false;
        // Adding the reward can reallocate either list. Resolve the target by UID again.
        FindCard(Target.IsValid()?Target:Gift)->bIsCursed=true;
        return Resolve(Joker(Draw[0]).DisplayName+TEXT(" 획득 · 저주 1개 부여"));
    }
    if (Id=="overclock_bench")
    {
        if (Choice==0)
        {
            if (!Card) return Tell(TEXT("강화할 카트리지를 선택하세요"));
            if (!Card->Abilities.ContainsByPredicate([](const auto& A){return A.Level<10;}))
                return Tell(TEXT("이미 모든 회로가 최고 레벨입니다"));
            for (auto& A:Card->Abilities) A.Level=FMath::Min(10,A.Level+2);
            ++PendingSpinPenalty;
            return Resolve(TEXT("회로 +2 Lv · 다음 블라인드 스핀 -1회"));
        }
        TArray<FIntPoint> Free;
        for (int32 R=0;R<ReelStrips.Num();++R)
            for (int32 I=0;I<ReelStrips[R].Num();++I)
                if (ReelStrips[R][I].EnhancementId.IsNone()) Free.Emplace(R,I);
        if (Free.Num()<2) return Tell(TEXT("강화되지 않은 칸이 2개 필요합니다"));
        const FName Types[]={"foil","holo","poly","gold","glass","mult"};
        FIntPoint Targets[2];
        FName Upgrades[2];
        for (int32 i=0;i<2;++i)
        {
            const int32 Pick=Dice.RandRange(0,Free.Num()-1);
            Targets[i]=Free[Pick];
            Upgrades[i]=Types[Dice.RandRange(0,UE_ARRAY_COUNT(Types)-1)];
            Free.RemoveAtSwap(Pick);
        }
        TArray<FString> Added;
        for (int32 i=0;i<2;++i)
        {
            const auto At=Targets[i];
            if (UpgradeEventCell(Id,At.X,At.Y,Upgrades[i]))
                Added.Add(FString::Printf(TEXT("%d번 릴 %d칸"),At.X+1,At.Y+1));
        }
        if (!Added.IsEmpty()) return Resolve(TEXT("두 칸 강화  ·  WILD 획득   ")+FString::Join(Added,TEXT(" / ")));
        return Resolve(TEXT("릴 심볼 두 칸을 무료로 강화했습니다"));
    }
    if (Choice==1)
    {
        Gold+=4;
        return Resolve(TEXT("안전 회수 · +$4"));
    }
    if (Dice.RandRange(0,1)==1)
    {
        Gold+=10;
        const auto Items=Tickets->GetRowNames();
        const FName Gift=Items[Dice.RandRange(0,Items.Num()-1)];
        (OwnedTickets.Num()<2?OwnedTickets:ReserveTickets).Add(Gift);
        return Resolve(TEXT("인양 성공 · +$10 · ")+Tickets->FindRow<FSlatroTicketRow>(Gift,TEXT("Salvage"))->DisplayName+
            (ReserveTickets.IsEmpty()?TEXT(" 획득"):TEXT(" 대기열에 보관")));
    }
    const int32 Loss=FMath::Min(Gold,FMath::Max(1,FMath::RoundToInt(Gold*.2)));
    Gold-=Loss;
    return Resolve(FString::Printf(TEXT("인양 실패 · -$%d"),Loss));
}
