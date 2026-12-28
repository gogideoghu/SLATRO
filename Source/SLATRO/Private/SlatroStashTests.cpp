#include "SlatroGameSubsystem.h"
#if WITH_EDITOR
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"

bool USlatroGameSubsystem::CheckStashDrag()
{
    if (!bNoSave || GetWorld()) return false;
    using Box=ESlatroCardContainer;
    using Stage=ESlatroGamePhase;
    auto Bay=[](int32 I){return FSlatroCardSlot{Box::Equipped,I};};
    auto Store=[](int32 I){return FSlatroCardSlot{Box::Stash,I};};
    auto Key=[&](FSlatroCardSlot Place)
    {
        const auto* C=CardAt(Place);
        return C?C->InstanceUid:FGuid{};
    };
    int32 Checks=0,Errors=0,Changes=0;
    auto Verify=[&](bool Ok,const TCHAR* Detail)
    {
        ++Checks;
        if (!Ok) { ++Errors; UE_LOG(LogTemp,Error,TEXT("SLATRO stash failed %s"),Detail); }
    };
    FGuid Added,Removed;
    const auto Handle=OnEquipmentChanged.AddLambda([&](FGuid In,FGuid Out)
    {
        ++Changes; Added=In; Removed=Out;
        auto Contains=[](const auto& List,FGuid Id)
        {
            return List.ContainsByPredicate([&](const auto& C){ return C.InstanceUid==Id; });
        };
        Verify((!In.IsValid() || (Contains(ActiveBag,In) && !Contains(StorageStash,In))) &&
            (!Out.IsValid() || (Contains(StorageStash,Out) && !Contains(ActiveBag,Out))) &&
            !CanManage(),TEXT("observer gets complete state and cannot reenter"));
    });
    ON_SCOPE_EXIT { OnEquipmentChanged.Remove(Handle); };
    auto Reload=[&](int32 Version)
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
    BeginRun(); EnterNode(0);
    MaxBagSlots=MaxStashSlots=5;
    const FGuid Print=AddCard("blueprint"),Fused=AddCard("compound_wizard");
    AddCard("classic"); AddCard("chip_starter"); AddCard("seven_chip");
    const FGuid Spare=AddCard("heat_amp");
    auto& C=ActiveBag[1];
    C.UpgradeCount=5; C.bIsCursed=true;
    C.Abilities[0].StoredMult=6.625;
    C.Abilities[0].Level=6;
    C.Abilities[0].Learned.Add(ComboOrder[0]);
    C.Abilities.Add(CreateJokerInstance("lemon_battery").Abilities[0]);
    auto Intact=[&]()
    {
        const auto* Card=FindCard(Fused);
        return Card && Card->Abilities.Num()==2 && Card->Abilities[0].Level==6 &&
            Card->Abilities[0].StoredMult==6.625 && Card->Abilities[0].Learned.Contains(ComboOrder[0]) &&
            Card->Abilities[1].JokerId=="lemon_battery" && Card->bIsCursed && Card->UpgradeCount==5;
    };
    auto Copy=[&]()
    {
        TArray<FName> Ids;
        VisitAbilities([&](const auto& T){ if (T.Source.Copied()) Ids.Add(T.Source.Id); });
        return Ids;
    };
    Verify(Reload(13) && Key(Store(0))==Spare && Intact(),TEXT("v13 upgrade"));
    Verify(MoveCard(Fused,Bay(1),Store(4)) && !Key(Bay(1)).IsValid() && Key(Store(4))==Fused &&
        Changes==1 && Removed==Fused && !Added.IsValid() && Copy()==TArray<FName>{"classic"},TEXT("unequip and retarget copy"));
    Verify(Reload(14) && Key(Store(4))==Fused && !Key(Store(1)).IsValid() && !Key(Bay(1)).IsValid() &&
        Changes==1 && Intact(),TEXT("two sparse layouts and no event replay"));
    Verify(MoveCard(Fused,Store(4),Store(2)) && MoveCard(Fused,Store(2),Store(0)) &&
        Key(Store(0))==Fused && Key(Store(2))==Spare && Changes==1,TEXT("stash move and swap"));
    Verify(MoveCard(Fused,Store(0),Bay(1)) && Changes==2 && Added==Fused && !Removed.IsValid() &&
        Copy()==TArray<FName>{"compound_wizard","lemon_battery"} && Intact(),TEXT("restore fused scoring"));
    for (int32 I=0;I<4;++I) AddCard("classic");
    Verify(!MoveJokerBetweenBagAndStash(Fused) && StorageStash.Num()==5 && Key(Bay(1))==Fused &&
        !MoveCard(Fused,Bay(1),Store(5)) && Changes==2,TEXT("full and invalid targets"));
    Verify(MoveCard(Fused,Bay(1),Store(2)) && Key(Bay(1))==Spare && Key(Store(2))==Fused &&
        Changes==3 && Added==Spare && Removed==Fused && Intact(),TEXT("full stash swap"));
    Verify(MoveCard(Fused,Store(2),Bay(1)) && Added==Fused && Removed==Spare && Changes==4 &&
        !MoveCard(Fused,Store(2),Bay(1)),TEXT("reverse swap, duplicate request rejected"));
    for (auto Locked:{Stage::Scoring,Stage::Spinning,Stage::GameOver})
    {
        Phase=Locked;
        Verify(!MoveCard(Fused,Bay(1),Store(1)) && !MoveCard(Spare,Store(2),Bay(0)) && Changes==4,
            TEXT("phase locks both directions"));
    }
    Phase=Stage::Ready;
    auto* Invalid=NewObject<USlatroRunSaveGame>();
    Invalid->Capture(*this);
    for (const TArray<int32>& Positions:TArray<TArray<int32>>{{0,1,2,2,4},{0,1,2,3,5},{0,1},{0,2,1,3,4}})
    {
        Invalid->StashSlots=Positions;
        Verify(!Invalid->CanRestore(*this),TEXT("reject malformed storage"));
    }
    Verify(Sell(Key(Store(0))) && Sell(Key(Store(2))) && Key(Bay(0))==Print,TEXT("open two spaces"));
    TArray<FGuid> Expected;
    auto Address=[&](int32 I){return I<5?Bay(I):Store(I-5);};
    for (int32 I=0;I<10;++I) Expected.Add(Key(Address(I)));
    FRandomStream Random(13014);
    for (int32 I=0;I<512;++I)
    {
        const int32 A=Random.RandRange(0,9),B=Random.RandRange(0,9);
        const bool Valid=A!=B && Expected[A].IsValid();
        const int32 Before=Changes;
        const bool Moved=MoveCard(Expected[A],Address(A),Address(B));
        if (Valid) Expected.Swap(A,B);
        bool Matches=Moved==Valid && Changes==Before+int32(Valid && (A<5)!=(B<5)) &&
            ActiveBag.Num()+StorageStash.Num()==8 && Intact();
        for (int32 K=0;K<10;++K) Matches&=Expected[K]==Key(Address(K));
        Verify(Matches,TEXT("random mixed transfers"));
        if (I%64==63) Verify(Reload(14) && Intact(),TEXT("random reload"));
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO stash checks %d errors %d equipment changes %d"),Checks,Errors,Changes);
    BeginRun(); EnterNode(0);
    return Errors==0;
}
#endif
