#include "SlatroGameSubsystem.h"

namespace
{
    bool Single(const FJokerCardInstance& J, FName Id)
    {
        return J.Abilities.Num()==1 && J.Abilities[0].JokerId==Id && !J.bIsCursed;
    }

}
bool USlatroGameSubsystem::CanManage() const
{
    return Phase==ESlatroGamePhase::Ready || Phase==ESlatroGamePhase::Nudging || Phase==ESlatroGamePhase::HubShopAndEvents;
}

void USlatroGameSubsystem::GenerateHubOffers(bool bNewHub)
{
    auto Draw=[&](TArray<FName>& Pool) -> FName
    {
        if (Pool.IsEmpty()) return NAME_None;
        int I=Dice.RandRange(0,Pool.Num()-1);
        FName Id=Pool[I];
        Pool.RemoveAtSwap(I);
        return Id;
    };
    if (bNewHub)
    {
        AltarUseCount=GambleUses=Rerolls=0;
        bDismantled=false;
        FName Primary=Dice.FRand()<.6f?"fusion_forge":"upgrade_altar";
        auto Pool=EventStations->GetRowNames();
        Pool.Remove(Primary);
        ActiveEventStations={Primary,Draw(Pool)};
    }
    TSet<FName> Owned;
    TArray<FName> Dupes;
    bool Cursed=false, Fused=false, Glass=false;
    for (const auto* List:{&ActiveBag,&StorageStash}) for (const auto& Card:*List)
    {
        Cursed|=Card.bIsCursed;
        Fused|=Card.IsFused();
        if (!Card.IsFused())
        {
            const FName Id=Card.Abilities[0].JokerId;
            Owned.Add(Id);
            if (!Card.bIsCursed && Card.Abilities[0].Level<10 && UpgradeLevel(Id)<10) Dupes.Add(Id);
        }
    }
    for (const auto& Strip:ReelStrips) for (const auto& F:Strip) Glass|=F.EnhancementId=="glass";
    auto Cards=Jokers->GetRowNames();
    Cards.RemoveAll([this](FName Id){return UpgradeLevel(Id)>=10;});
    Offers.Reset();
    if (!Dupes.IsEmpty() && Dice.FRand()<.55f)
    {
        FName Pick=Draw(Dupes);
        Cards.Remove(Pick);
        Offers.Add(Pick);
    }
    auto Weight=[&](FName Id)
    {
        float W=1.f;
        if(Id=="curse_eater" && !Cursed) W=.05f;
        if(Id=="glass_alchemist" && !Glass) W=.15f;
        if(Id=="fusion_reactor" && Fused) W=3.f;
        if(Id=="stash_hoarder" && !StorageStash.IsEmpty()) W=2.5f;
        if(Owned.Contains(Id)) W*=2.8f;
        if(Ante>=2 && Joker(Id).Rarity==TEXT("희귀")) W*=1.65f;
        if(Ante>=2 && Joker(Id).Rarity==TEXT("전설")) W*=1.8f;
        return W;
    };
    while (Offers.Num()<4 && !Cards.IsEmpty())
    {
        float TotalWeight=0;
        for(FName Id:Cards) TotalWeight+=Weight(Id);
        float Pick=Dice.FRand()*TotalWeight;
        int32 i=0;
        while(i<Cards.Num()-1 && (Pick-=Weight(Cards[i]))>0) ++i;
        Offers.Add(Cards[i]); Cards.RemoveAtSwap(i);
    }
    Offers.SetNum(4);
    auto Items=Tickets->GetRowNames();
    auto Perks=Vouchers->GetRowNames();
    Perks.RemoveAll([this](FName Id){return OwnedVouchers.Contains(Id);});
    Offers.Add(Draw(Items)); Offers.Add(Draw(Items)); Offers.Add(Draw(Perks));
    auto Hands=ComboOrder;
    ComboOffers={Draw(Hands),Draw(Hands)};
    TArray<FName> Mods={"foil","holo","poly","gold","glass","mult","inject","diamond_pack","compress"};
    ModOffers={Draw(Mods),Draw(Mods)};
}

int32 USlatroGameSubsystem::UpgradeLevel(FName Id) const
{
    for(const auto& Card:ActiveBag) if(Single(Card,Id)) return Card.Abilities[0].Level;
    return 0;
}

int32 USlatroGameSubsystem::Price(int32 Cost) const
{
    return OwnedVouchers.Contains("vip_discount") ? FMath::Max(1,Cost*3/4) : Cost;
}

int32 USlatroGameSubsystem::OfferPrice(int32 Slot) const
{
    if (!Offers.IsValidIndex(Slot) || Offers[Slot].IsNone()) return 0;
    const FName Id=Offers[Slot];
    if (Slot<4) return Price(FMath::RoundToInt(Joker(Id).BaseCost*FMath::Pow(1.65,double(UpgradeLevel(Id)))));
    return Price(Slot<6 ? Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Price"))->BaseCost :
        Vouchers->FindRow<FSlatroVoucherRow>(Id,TEXT("Price"))->BaseCost);
}

int32 USlatroGameSubsystem::LevelPrice(FName Id) const
{
    return Price(3+(Combo(Id).BaseMult>=6?1:0)+2*(ComboLevels.FindRef(Id)-1));
}

bool USlatroGameSubsystem::Reroll()
{
    if (Phase!=ESlatroGamePhase::HubShopAndEvents) return false;
    const int Cost=Price(2+Rerolls);
    if (Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    Gold-=Cost;
    ++Rerolls;
    GenerateHubOffers(false);
    return Tell(TEXT("새 상품이 도착했습니다"),true);
}

bool USlatroGameSubsystem::UpgradeCombo(FName Id)
{
    if (Phase!=ESlatroGamePhase::HubShopAndEvents || !ComboLevels.Contains(Id) || !ComboOffers.Contains(Id)) return false;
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
    if(Phase!=ESlatroGamePhase::HubShopAndEvents || !ModOffers.IsValidIndex(Slot) || ModOffers[Slot].IsNone()) return false;
    const FName Id=ModOffers[Slot];
    const int32 Cost=ModPrice(Id);
    if(Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    if(Id=="inject" || Id=="diamond_pack") FreeAdds+=2;
    else if(Id=="compress") FreeCuts+=5;
    else
    {
        TArray<FReelCell*> Plain;
        for(auto& Strip:ReelStrips) for(auto& CellData:Strip)
            if(CellData.EnhancementId.IsNone()) Plain.Add(&CellData);
        const int32 Count=(Id=="foil" || Id=="gold")?2:1;
        if(Plain.Num()<Count) return Tell(TEXT("강화되지 않은 칸이 부족합니다"));
        for(int i=0;i<Count;++i)
        {
            int32 Pick=Dice.RandRange(0,Plain.Num()-1);
            Plain[Pick]->EnhancementId=Id;
            Plain.RemoveAtSwap(Pick);
        }
    }
    Gold-=Cost;
    ModOffers[Slot]=NAME_None;
    return Tell(TEXT("릴 개조 상품 적용 완료"),true);
}

int32 USlatroGameSubsystem::EditCost(FName Mode,FName Id) const
{
    if(Mode=="add") return FreeAdds?0:Price(Id=="seven"?5:4);
    if(Mode=="cut") return FreeCuts?0:Price(4);
    return Price(3);
}

bool USlatroGameSubsystem::EditReel(int32 Reel,int32 Index,FName Mode,FName Id)
{
    if(Phase!=ESlatroGamePhase::HubShopAndEvents || !ReelStrips.IsValidIndex(Reel) ||
        !ReelStrips[Reel].IsValidIndex(Index)) return false;
    auto& Strip=ReelStrips[Reel];
    int32& Center=ReelIndices[Reel];
    const int32 Cost=EditCost(Mode,Id);
    if(Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    if(Mode=="cut")
    {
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
            if(Strip.Num()>=20) return Tell(TEXT("릴마다 최대 20칸까지 추가할 수 있습니다"));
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
    Gold-=Cost;
    Copies.Remove(Reel);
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
    Target.StoredMult+=Source.StoredMult-Joker(Source.JokerId).InitialStoredMult;
}

FGuid USlatroGameSubsystem::AddCard(FName Id)
{
    auto& List=ActiveBag.Num()<MaxBagSlots ? ActiveBag : StorageStash;
    if (&List==&StorageStash && List.Num()>=MaxStashSlots) return {};
    FJokerCardInstance Card=CreateJokerInstance(Id);
    if (!Card.InstanceUid.IsValid()) return {};
    return List.Add_GetRef(MoveTemp(Card)).InstanceUid;
}

bool USlatroGameSubsystem::Buy(int32 Slot)
{
    if (Phase!=ESlatroGamePhase::HubShopAndEvents || !Offers.IsValidIndex(Slot) || Offers[Slot].IsNone()) return false;
    const int Cost=OfferPrice(Slot);
    if (Gold<Cost) return Tell(TEXT("골드가 부족합니다"));
    FName Id=Offers[Slot];
    FString Msg=TEXT("구매 완료");
    if (Slot<4)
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
    else if (Slot<6)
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
    Offers[Slot]=NAME_None;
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
    return ActiveBag.RemoveAll(IsId) || StorageStash.RemoveAll(IsId);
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
    if(Card->bIsCursed) return Tell(TEXT("저주 카트리지는 분해 작업대에서 제거하세요"));
    Gold+=SellPrice(*Card);
    RemoveCard(Id);
    return Tell(TEXT("판매 완료"),true);
}

bool USlatroGameSubsystem::MoveJokerBetweenBagAndStash(FGuid Id)
{
    if (!CanManage()) return false;
    auto* C=FindCard(Id);
    if (!C) return false;
    bool InBag=ActiveBag.ContainsByPredicate([&](auto& Item){return Item.InstanceUid==Id;});
    auto& List=InBag ? StorageStash : ActiveBag;
    if (List.Num()>=(InBag ? MaxStashSlots : MaxBagSlots)) return Tell(TEXT("빈자리가 없습니다. 교환할 카트리지를 고르세요"));
    FJokerCardInstance Copy=*C;
    RemoveCard(Id);
    List.Add(MoveTemp(Copy));
    return Tell(InBag ? TEXT("카트리지를 창고에 보관했습니다") : TEXT("카트리지를 장착했습니다"),true);
}

bool USlatroGameSubsystem::SwapCards(FGuid First, FGuid Second)
{
    auto* A=FindCard(First);
    auto* B=FindCard(Second);
    if (!CanManage() || !A || !B || A==B) return false;
    Swap(*A,*B);
    return Tell(TEXT("카트리지 교체 완료"),true);
}

bool USlatroGameSubsystem::ReorderActiveBag(int32 From, int32 To)
{
    if (!CanManage() || !ActiveBag.IsValidIndex(From) || !ActiveBag.IsValidIndex(To)) return false;
    ActiveBag.Swap(From,To);
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}

bool USlatroGameSubsystem::MergeIdenticalJokers(FGuid Source, FGuid Target)
{
    auto* A=FindCard(Source);
    auto* B=FindCard(Target);
    if (!CanManage() || !A || !B || A==B || A->bIsCursed || A->IsFused() || !Single(*B,A->Abilities[0].JokerId))
        return Tell(TEXT("같은 카트리지 2개가 필요합니다. 저주·융합 상태는 합성할 수 없습니다"));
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
    (ToBag?ActiveBag:StorageStash).Add(MoveTemp(Joined));
    return true;
}

int32 USlatroGameSubsystem::StationCost(FName Id) const
{
    if(Id=="dismantle_bench") return 0;
    return Price(Id=="upgrade_altar"?4+3*AltarUseCount:Id=="gambler_anvil"?2+2*GambleUses:3);
}

bool USlatroGameSubsystem::Station(FName Id, int32 Cost)
{
    if (Phase!=ESlatroGamePhase::HubShopAndEvents || !ActiveEventStations.Contains(Id)) return false;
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
    if(bDismantled) return Tell(TEXT("이미 이번 허브에서 분해했습니다"));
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
