#include "SlatroGameSubsystem.h"

namespace SlatroStations
{
    using Game=USlatroGameSubsystem;
    using Plan=FSlatroStationPlan;

    bool Power(FName Id)
    {
        static const TSet<FName> Ids={"micro_gen","reel_gen","nudge_gen","jackpot_gen","power_bank","super_bank",
            "power_amp","power_chip","electric_motor","electric_control","discharge","compound_plant","gear_dynamo","conversion_dynamo"};
        return Ids.Contains(Id);
    }
    bool Thermal(FName Id) {return FSlatroEnergy::Owns(Id) && !Power(Id);}
    bool Gift(FName Id) {return Id=="power_plant" || Id=="hot_foundry" || Id=="circuit_lab" || Id=="tech_supply";}

    struct FBuild
    {
        TSet<FName> Tags;
        TMap<FName,int32> Symbols;
        bool Has(FName Tag) const {return Tags.Contains(Tag);}
        explicit FBuild(const Game& G)
        {
            if (G.Gears.Installed()) Tags.Add("gears");
            if (G.Energy.Power) Tags.Add("power");
            if (G.Energy.Heat) Tags.Add("heat");
            if (!G.ActiveBag.IsEmpty()) Tags.Add("any");
            if (G.ActiveBag.Num()+G.StorageStash.Num()>=2) Tags.Add("pair");
            for (const auto& Card:G.ActiveBag)
            {
                if (Card.bIsCursed) Tags.Add("curse");
                if (Card.IsFused()) Tags.Add("fused");
                for (const auto& A:Card.Abilities)
                {
                    const FName Id=A.JokerId;
                    if (Power(Id)) Tags.Add("power");
                    if (Thermal(Id)) Tags.Add("heat");
                    if (G.IsDriveId(Id)) Tags.Add("drive");
                    if (Id=="conversion_dynamo" || Id=="wild_amp") Tags.Add("wild");
                    if (Id=="gear_master" || Id=="transmission" || Id=="gear_dynamo" || Id=="friction_gear") Tags.Add("gears");
                    for (FName S:G.Symbols->GetRowNames()) if (Game::MatchesSymbol(Id,S)) Tags.Add("symbol");
                }
            }
            for (const auto& Strip:G.ReelStrips)
            {
                if (Strip.Num()<12) Tags.Add("short");
                if (Strip.Num()>12) Tags.Add("long");
                for (const auto& Cell:Strip)
                {
                    ++Symbols.FindOrAdd(Cell.SymbolId);
                    if (Cell.bWild) Tags.Add("wild");
                    if (!Cell.EnhancementId.IsNone()) Tags.Add("enhanced");
                }
            }
        }
        int32 Fit(FName Card) const
        {
            if ((Has("power") && (Card=="power_chip" || Card=="power_amp" || Card=="reel_gen")) ||
                (Has("heat") && (Card=="heat_gen" || Card=="heat_amp" || Card=="thermo_gen")) ||
                (Has("gears") && (Card=="gear_master" || Card=="transmission" || Card=="gear_dynamo")) ||
                (Has("wild") && (Card=="wild_amp" || Card=="conversion_dynamo")) ||
                (Has("enhanced") && (Card=="foil_overclock" || Card=="foil_collector")) ||
                (Has("fused") && Card=="fusion_reactor") || (Has("curse") && Card=="curse_eater")) return 72;
            int32 Best=0;
            for (const auto& Pair:Symbols) if (Game::MatchesSymbol(Card,Pair.Key)) Best=FMath::Max(Best,Pair.Value);
            return Best;
        }
    };

    // Keep draw order deterministic regardless of TMap iteration order.
    FName Take(TArray<TPair<FName,int32>>& Items,FRandomStream& Stream)
    {
        int32 Total=0;
        for (const auto& Pair:Items) Total+=Pair.Value;
        if (Total<=0) return NAME_None;
        int32 Roll=Stream.RandRange(1,Total);
        for (int32 I=0;I<Items.Num();++I)
        {
            if ((Roll-=Items[I].Value)>0) continue;
            const auto Id=Items[I].Key;
            Items.RemoveAtSwap(I);
            return Id;
        }
        return NAME_None;
    }
}

bool USlatroGameSubsystem::Facility(FName Id) const
{
    static const TSet<FName> Ids={"gear_forge","special_mod","power_plant","hot_foundry","copy_factory","circuit_lab","reverse_lab","reel_expand","reel_compress","transmutation","machine_forge","tech_supply"};
    return Ids.Contains(Id);
}

bool USlatroGameSubsystem::StationCard(FName Id,FName CardId) const
{
    using namespace SlatroStations;
    if (!Jokers->GetRowMap().Contains(CardId)) return false;
    if (Id=="power_plant") return Power(CardId);
    if (Id=="hot_foundry") return Thermal(CardId);
    if (Id=="circuit_lab") return IsDriveId(CardId);
    return Id=="tech_supply";
}

const TArray<FName>& USlatroGameSubsystem::StationOffers(FName Id) const
{
    static const TArray<FName> Empty;
    for (const auto& S:StationStock) if (S.Id==Id) return S.Cards;
    return Empty;
}

void USlatroGameSubsystem::DrawStations()
{
    using namespace SlatroStations;
    const auto* Rates=EventOdds->FindRow<FSlatroEventOddsRow>(Ante==1?"ante1":Ante==2?"ante2":"ante3",TEXT("Event pools"));
    const FBuild Build(*this);
    TArray<TPair<FName,int32>> Pools[2];
    // Draw a group for each of two slots, then a distinct station within it.
    // A separate stream for each station keeps the original two combat RNG draws.
    int32 Available=0;
    for (int32 I=1;I<Gears.Earned.Num();++I) Available+=Gears.Earned[I]<4;
    for (FName Id:EventStations->GetRowNames())
    {
        const auto& Row=*EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Event weights"));
        if (Id=="gear_forge" && Available<3) continue;
        const int32 Weight=Row.Weight+(Build.Has(Row.Affinity)?Row.Boost:0);
        Pools[Facility(Id)?1:0].Emplace(Id,Weight);
    }
    ActiveEventStations.Reset();
    for (int32 I=0;I<2;++I)
    {
        const bool New=Dice.RandRange(1,100)>Rates->Legacy && Phase==ESlatroGamePhase::Event;
        FRandomStream Local(Dice.GetCurrentSeed() ^ (I?0x246035:0x371a1b));
        ActiveEventStations.Add(Take(Pools[int32(New)],Local));
    }
    StockStations(Dice.GetCurrentSeed());
}

void USlatroGameSubsystem::StockStations(int32 Seed)
{
    using namespace SlatroStations;
    StationStock.Reset(); Gears.Leave(); bLegacyGear=false;
    const FBuild Build(*this);
    FRandomStream Local(Seed^0x167bcf);
    for (const auto Id:ActiveEventStations)
    {
        if (Id=="gear_forge") Gears.Draw(Seed);
        if (!Gift(Id)) continue;
        auto& S=StationStock.AddDefaulted_GetRef();
        S.Id=Id;
        TArray<TPair<FName,int32>> Pool;
        for (FName Card:Jokers->GetRowNames())
        {
            if (!StationCard(Id,Card)) continue;
            const int32 Fit=Build.Fit(Card);
            if (Id=="tech_supply" && !Fit) continue;
            Pool.Emplace(Card,Id=="tech_supply"?Fit:10+Fit/8);
        }
        // Single-symbol drums can have only two specific boosters.
        if (Id=="tech_supply" && Pool.Num()<3)
            for (FName Card:{"symmetry_mirror","classic","chip_starter"})
                if (Pool.Num()<3) Pool.Emplace(Card,1);
        while (S.Cards.Num()<3 && !Pool.IsEmpty()) S.Cards.Add(Take(Pool,Local));
    }
}

FSlatroStationPreview USlatroGameSubsystem::PreviewStation(FName Id,const FSlatroStationPlan& P) const
{
    using namespace SlatroStations;
    FSlatroStationPreview V;
    auto Block=[&](const TCHAR* Reason) { V.Blocked=Reason; return V; };
    if (Phase!=ESlatroGamePhase::Event || bAtMenu || Busy() || Machine.IsDispatching() || !Facility(Id) ||
        !ActiveEventStations.Contains(Id) || ResolvedChoices.Contains(Id)) return Block(TEXT("지금은 이용할 수 없는 시설입니다"));
    const auto& OffersHere=StationOffers(Id);
    const FJokerCardInstance *A=nullptr,*B=nullptr;
    for (const auto* List:{&ActiveBag,&StorageStash})
        for (const auto& Card:*List)
        {
            if (Card.InstanceUid==P.Source) A=&Card;
            if (Card.InstanceUid==P.Target) B=&Card;
        }
    auto Name=[&](const FJokerAbilityInstance& Ability)
    {
        return Joker(Ability.JokerId).DisplayName+FString::Printf(TEXT(" Lv.%d"),Ability.Level);
    };
    auto CellText=[&](int32 Reel,int32 I,const FReelCell& F)
    {
        return FString::Printf(TEXT("R%d · %d칸   %s / %s%s"),Reel+1,I+1,*Symbol(F.SymbolId).DisplayName,
            *Enhancement(F.EnhancementId).Label,F.bWild?TEXT(" · WILD"):TEXT(""));
    };
    if (Id=="gear_forge")
    {
        if (!Gears.Links.IsValidIndex(P.Link) || Gears.bClaimed) return Block(TEXT("빈 연결 위치 또는 교체할 위치를 고르세요"));
        const auto Current=Gears.Links[P.Link].Kind;
        V.Before=FString::Printf(TEXT("%d–%d번 릴   %s"),P.Link+1,P.Link+2,FSlatroGearTrain::Spec(Current).Name);
        if (!Gears.Offers.IsValidIndex(P.Offer)) return Block(TEXT("장착할 기어를 고르세요"));
        const auto Pick=Gears.Offers[P.Offer];
        const auto& Data=FSlatroGearTrain::Spec(Pick);
        V.After=Data.Name;
        V.Note=Data.Rule;
        if (Current==Pick) return Block(TEXT("이미 같은 기어가 있습니다. 위치를 바꿔 주세요"));
        if (Current!=ESlatroGear::None) V.After+=TEXT("  ·  기존 기어는 공방에서 재사용");
    }
    else if (Gift(Id) && !P.bModify)
    {
        V.Before=FString::Printf(TEXT("장착 %d/%d   창고 %d/%d"),ActiveBag.Num(),MaxBagSlots,StorageStash.Num(),MaxStashSlots);
        if (!OffersHere.IsValidIndex(P.Offer)) return Block(TEXT("받을 카트리지를 고르세요"));
        const FName Pick=OffersHere[P.Offer];
        if (!StationCard(Id,Pick)) return Block(TEXT("선택할 수 없는 제안입니다"));
        V.After=Joker(Pick).DisplayName+(ActiveBag.Num()<MaxBagSlots?TEXT(" Lv.1  ·  장착"):TEXT(" Lv.1  ·  창고 보관"));
        V.Note=Describe(Pick,1);
        if (ActiveBag.Num()>=MaxBagSlots && StorageStash.Num()>=MaxStashSlots)
            return Block(TEXT("장착 슬롯과 창고가 가득 찼습니다. 카트리지 한 칸을 비워 주세요"));
    }
    else if (Id=="power_plant" || Id=="hot_foundry" || Id=="reverse_lab" || Id=="machine_forge")
    {
        if (!A) return Block(TEXT("장착 슬롯이나 창고에서 카트리지를 고르세요"));
        V.Before=Name(A->Abilities[0])+FString::Printf(TEXT("  ·  %d회로"),A->Abilities.Num());
        if (Id=="hot_foundry")
        {
            if (A->Abilities.Num()>=3) return Block(TEXT("빈 회로 칸이 필요합니다. 한 장에 회로를 3개까지 넣을 수 있습니다"));
            for (const auto& Ability:A->Abilities) if (Ability.JokerId=="heat_gen") return Block(TEXT("이미 열 발생기가 있습니다"));
            V.After=FString::Printf(TEXT("%d회로  ·  열 발생기 Lv.1 추가"),A->Abilities.Num()+1);
            V.Note=Describe("heat_gen",1)+TEXT("  ·  융합 칸 한 곳을 사용합니다");
            return V;
        }
        if (Id!="machine_forge" && !A->Abilities.IsValidIndex(P.Ability)) return Block(TEXT("변경할 회로를 선택하세요"));
        if (Id=="power_plant")
        {
            const auto& Ability=A->Abilities[P.Ability];
            if (!Power(Ability.JokerId)) return Block(TEXT("전력 회로를 선택하거나 새 카트리지를 받으세요"));
            if (Ability.Level>=10) return Block(TEXT("이미 최고 레벨입니다"));
            V.Before=Name(Ability)+TEXT("  ·  ")+Describe(Ability.JokerId,Ability.Level);
            V.After=FString::Printf(TEXT("Lv.%d  ·  "),Ability.Level+1)+Describe(Ability.JokerId,Ability.Level+1);
            V.Note=TEXT("선택 회로만 +1 Lv  ·  누적 성장치 유지");
            return V;
        }
        if (!B || A==B) return Block(TEXT("다른 카트리지를 융합 대상으로 선택하세요"));
        const bool Extract=Id=="reverse_lab";
        if (B->Abilities.Num()+(Extract?1:A->Abilities.Num())>3) return Block(TEXT("융합하면 회로가 3개를 넘습니다"));
        if (!Extract && !A->Abilities.ContainsByPredicate([&](const auto& X){return IsDriveId(X.JokerId);}))
            return Block(TEXT("먼저 기계형 회로가 있는 카트리지를 고르세요"));
        V.Before=(Extract?Name(A->Abilities[P.Ability]):V.Before)+TEXT("  →  ")+Name(B->Abilities[0]);
        V.After=FString::Printf(TEXT("대상 %d회로  ·  "),B->Abilities.Num()+(Extract?1:A->Abilities.Num()))+
            (Extract && A->Abilities.Num()>1?TEXT("원본에 나머지 회로 유지"):TEXT("원본 카트리지 소모"));
        V.Note=(A->bIsCursed || B->bIsCursed)?TEXT("융합 대상에 저주 유지  ·  레벨과 성장치 이전"):TEXT("선택 회로의 레벨과 성장치가 그대로 이전됩니다");
    }
    else
    {
        if (!ReelStrips.IsValidIndex(P.Reel)) return Block(TEXT("릴을 선택하세요"));
        const auto& Strip=ReelStrips[P.Reel];
        V.Before=FString::Printf(TEXT("R%d   %d칸"),P.Reel+1,Strip.Num());
        if (Id=="reel_compress")
        {
            if (Strip.Num()<=5 || Strip.Num()-P.Cuts.Num()<5) return Block(TEXT("릴에 5칸 이상을 남겨야 합니다"));
            if (P.Cuts.IsEmpty() || P.Cuts.Num()>3) return Block(TEXT("지울 칸을 1~3개 고르세요. WILD는 제거할 수 없습니다"));
            TArray<FString> Names;
            for (int32 I=0;I<P.Cuts.Num();++I)
            {
                const int32 At=P.Cuts[I];
                if (!Strip.IsValidIndex(At) || P.Cuts.IndexOfByKey(At)!=I || Strip[At].bWild) return Block(TEXT("중복 선택과 WILD 삭제는 불가능합니다"));
                Names.Add(FString::FromInt(At+1)+TEXT("칸 ")+Symbol(Strip[At].SymbolId).DisplayName+TEXT("/")+Enhancement(Strip[At].EnhancementId).Label);
            }
            V.After=FString::Printf(TEXT("%d칸  ·  제거  "),Strip.Num()-Names.Num())+FString::Join(Names,TEXT(" · "));
            V.Note=TEXT("표시된 칸의 강화도 사라집니다. 나머지 칸은 유지됩니다");
            return V;
        }
        if (!Strip.IsValidIndex(P.Index)) return Block(TEXT("릴에서 기준 칸을 선택하세요"));
        const auto& F=Strip[P.Index];
        V.Before=CellText(P.Reel,P.Index,F);
        if (Id=="special_mod")
        {
            if (P.Enhancement.IsNone() || P.Enhancement=="plain" || !Enhancements->GetRowMap().Contains(P.Enhancement))
                return Block(TEXT("적용할 강화를 고르세요"));
            if (P.Enhancement==F.EnhancementId) return Block(TEXT("이미 적용 중인 강화입니다"));
            const auto& Type=Enhancement(P.Enhancement);
            V.After=Type.Label+TEXT("  ·  ")+Type.Description;
            const float Chance=EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("WILD"))->WildChance;
            V.Note=F.bWild?TEXT("현재 강화 교체  ·  기존 WILD 유지"):FString::Printf(TEXT("현재 강화 교체  ·  확정 시 WILD 추가 확률 %d%%"),FMath::RoundToInt(Chance*100));
        }
        else if (Id=="copy_factory")
        {
            if (P.Reel==P.Other || !ReelStrips.IsValidIndex(P.Other)) return Block(TEXT("다른 릴을 대상으로 골라 주세요"));
            if (!ReelStrips[P.Other].IsValidIndex(P.Destination)) return Block(TEXT("붙여넣을 칸을 선택하세요"));
            const auto& To=ReelStrips[P.Other][P.Destination];
            if (F.SymbolId==To.SymbolId && F.EnhancementId==To.EnhancementId) return Block(TEXT("두 칸의 심볼과 강화가 이미 같습니다"));
            V.Before=CellText(P.Other,P.Destination,To);
            auto Result=F; Result.bWild=To.bWild;
            V.After=CellText(P.Other,P.Destination,Result);
            V.Note=TEXT("복제 원본 유지  ·  대상 강화 덮어쓰기  ·  WILD는 복제하지 않습니다");
        }
        else if (Id=="reel_expand")
        {
            if (Strip.Num()>=20 || Strip.Num()+P.Inserts.Num()>20) return Block(TEXT("릴 한 개의 최대 길이는 20칸입니다"));
            if (P.Inserts.IsEmpty() || P.Inserts.Num()>3) return Block(TEXT("추가할 심볼을 순서대로 1~3개 선택하세요"));
            TArray<FString> Names;
            for (FName S:P.Inserts)
            {
                if (!Symbols->GetRowMap().Contains(S)) return Block(TEXT("잘못된 심볼입니다"));
                Names.Add(Symbol(S).DisplayName);
            }
            V.After=FString::Printf(TEXT("%d칸 → %d칸   ·   "),Strip.Num(),Strip.Num()+Names.Num())+FString::Join(Names,TEXT(" / "));
            V.Note=TEXT("선택한 칸 뒤에 기본 심볼을 추가합니다. 다른 심볼의 출현 비중이 줄어듭니다");
        }
        else if (Id=="transmutation")
        {
            if (!Symbols->GetRowMap().Contains(P.Symbol) || P.Symbol==F.SymbolId) return Block(TEXT("다른 심볼로 바꿔 주세요"));
            int32 Count=0;
            for (const auto& C:Strip) Count+=C.SymbolId==F.SymbolId;
            V.After=FString::Printf(TEXT("%s %d칸  →  %s %d칸"),*Symbol(F.SymbolId).DisplayName,Count,*Symbol(P.Symbol).DisplayName,Count);
            V.Note=TEXT("이 릴의 해당 심볼을 전부 교체합니다. 강화와 WILD는 그대로 유지됩니다");
        }
        else return Block(TEXT("지원하지 않는 작업입니다"));
    }
    return V;
}

bool USlatroGameSubsystem::ApplyStation(FName Id,const FSlatroStationPlan& P)
{
    if (!PreviewStation(Id,P).Allowed()) return false;
    if (Id=="gear_forge") return ClaimGear(P.Offer,P.Link);

    // Consume before notifying listeners. Preview is pure, including the WILD roll.
    ResolvedChoices.Add(Id);
    FString Result=EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Station"))->DisplayName+TEXT("  ·  완료");
    if (SlatroStations::Gift(Id) && !P.bModify)
    {
        const auto Pick=StationOffers(Id)[P.Offer];
        if (!AddCard(Pick).IsValid()) {ResolvedChoices.Remove(Id); return false;}
        Result=Joker(Pick).DisplayName+TEXT(" 카트리지 획득");
    }
    else if (Id=="power_plant") ++FindCard(P.Source)->Abilities[P.Ability].Level;
    else if (Id=="hot_foundry")
    {
        FindCard(P.Source)->Abilities.Add(CreateJokerInstance("heat_gen").Abilities[0]);
        OnFusion.Broadcast();
    }
    else if (Id=="machine_forge")
    {
        if (!FuseTwoJokers(P.Target,P.Source)) {ResolvedChoices.Remove(Id);return false;}
        OnFusion.Broadcast();
    }
    else if (Id=="reverse_lab")
    {
        auto* From=FindCard(P.Source);
        auto* To=FindCard(P.Target);
        To->bIsCursed|=From->bIsCursed;
        To->Abilities.Add(From->Abilities[P.Ability]);
        From->Abilities.RemoveAt(P.Ability);
        if (From->Abilities.IsEmpty()) RemoveCard(P.Source);
        OnFusion.Broadcast();
    }
    else
    {
        const int32 R=Id=="copy_factory"?P.Other:P.Reel;
        auto& Strip=ReelStrips[R];
        int32& Center=ReelIndices[R];
        Copies.Remove(R);
        WildSelections.Reset();
        FReelCell Empty;
        Empty.SymbolId=NAME_None;
        auto Change=[&](int32 At,const FReelCell& Before,const FReelCell& After)
        {
            CommitCell(ESlatroCause::Station,R,At,Before,After,0,Id);
        };
        if (Id=="special_mod")
        {
            if (UpgradeEventCell(Id,R,P.Index,P.Enhancement)) Result=TEXT("강화 완료  ·  WILD SLOT 획득");
        }
        else if (Id=="copy_factory")
        {
            const auto Before=Strip[P.Destination];
            auto& To=Strip[P.Destination];
            To=ReelStrips[P.Reel][P.Index];
            To.bWild=Before.bWild;
            Change(P.Destination,Before,To);
        }
        else if (Id=="reel_expand")
        {
            int32 At=P.Index;
            for (FName S:P.Inserts)
            {
                FReelCell Added;
                Added.SymbolId=S;
                Strip.Insert(Added,++At);
                if (At<=Center) ++Center;
                Change(At,Empty,Added);
            }
        }
        else if (Id=="reel_compress")
        {
            auto Cuts=P.Cuts;
            Cuts.Sort(TGreater<int32>());
            for (int32 At:Cuts)
            {
                const auto Before=Strip[At];
                Strip.RemoveAt(At);
                if (At<Center) --Center;
                Center%=Strip.Num();
                Change(At,Before,Empty);
            }
        }
        else
        {
            const FName Old=Strip[P.Index].SymbolId;
            for (int32 I=0;I<Strip.Num();++I)
            {
                if (Strip[I].SymbolId!=Old) continue;
                const auto Before=Strip[I];
                Strip[I].SymbolId=P.Symbol;
                Change(I,Before,Strip[I]);
            }
        }
    }
    return Tell(Result,true);
}
