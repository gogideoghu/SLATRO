#include "SlatroDrive.h"
#include "SlatroGameSubsystem.h"

namespace
{
    int32 CountBits(int32 Mask) { return FPlatformMath::CountBits(uint32(Mask)); }
    const FName Controls[]={"solo_drive","memory_core","symbol_copier","enhance_copier","full_restore",
        "fine_clutch","reverse_cpu","upper_sensor","lower_sensor","variable_bus","parallel_cpu"};
}

int32 FSlatroDrive::Units(FName Id,int32 Level)
{
    static constexpr int32 Standard[]={1,1,1,2,2,2,3,3,3,4};
    static constexpr int32 Double[]={2,2,2,3,3,4,4,5,5,6};
    static constexpr int32 Scarce[]={1,1,1,1,2,2,2,2,2,3};
    static constexpr int32 Charge[]={3,3,3,4,4,5,6,7,8,9};
    const int32 I=FMath::Clamp(Level,1,10)-1;
    if (Id=="fine_control" || Id=="backup_drive") return Double[I];
    if (Id=="conversion_dynamo") return Charge[I];
    if (Id=="dual_motor" || Id=="turbo_motor" || Id=="parallel_cpu" || Id=="full_restore") return Scarce[I];
    return Standard[I];
}

bool USlatroGameSubsystem::IsDriveId(FName Id) const
{
    static const TSet<FName> Ids={"dual_motor","turbo_motor","fine_control","solo_drive","hold_control","auto_lube","inertia_motor","backup_drive","gear_master","resonance_amp","transmission","gear_dynamo","fine_clutch","chain_drive","reverse_amp","island_circuit","reverse_cpu","parallel_cpu","upper_sensor","lower_sensor","variable_bus","center_focus","dual_reader","forecast_sensor","memory_core","symbol_copier","wild_amp","conversion_dynamo","record_circuit","adaptive_memory","enhance_copier","full_restore"};
    return Ids.Contains(Id);
}

bool USlatroGameSubsystem::HasDrive(FName Id) const
{
    for (int32 Slot=0;Slot<ActiveBag.Num();++Slot)
        if (!DisabledCard(Slot))
            for (const auto& A:ActiveBag[Slot].Abilities) if (A.JokerId==Id) return true;
    return false;
}

bool USlatroGameSubsystem::ControlAvailable() const
{
    if (Phase==ESlatroGamePhase::Ready) return HasDrive("hold_control");
    if (Phase==ESlatroGamePhase::Nudging)
        for (FName Id:Controls) if (HasDrive(Id)) return true;
    return false;
}

int32 USlatroGameSubsystem::Capacity(FName Id) const
{
    // Only a total is needed here. Count incoming Blueprint paths backwards
    // instead of replaying the same subtree for every copy on every HUD query.
    int64 Sum=0;
    for (int32 Slot=0;Slot<ActiveBag.Num();++Slot)
    {
        if (DisabledCard(Slot)) continue;
        int32 Units=0;
        for (const auto& A:ActiveBag[Slot].Abilities)
            if (A.JokerId==Id && !Joker(Id).bIsBlueprint) Units+=FSlatroDrive::Units(Id,A.Level);
        if (!Units) continue;
        int64 Paths=1;
        Sum+=Units;
        for (int32 Left=Slot-1;Left>=0 && Slot-Left<=BlueprintReach && !DisabledCard(Left);--Left)
        {
            int32 CopiesHere=0;
            for (const auto& A:ActiveBag[Left].Abilities)
                if (Joker(A.JokerId).bIsBlueprint) CopiesHere+=FMath::Clamp(A.Level,1,10);
            if (!CopiesHere) break;
            Paths*=CopiesHere;
            Sum+=Paths*Units;
        }
    }
    return int32(Sum);
}

int32 USlatroGameSubsystem::UsesLeft(FName Id)
{
    const int32 Used=Id=="full_restore"?Drive.Restores:Drive.Spent.FindRef(Id);
    return FMath::Max(0,Capacity(Id)-Used);
}

bool USlatroGameSubsystem::FreeNudge() const
{
    return UsedNudges<Capacity("auto_lube");
}

bool USlatroGameSubsystem::LinkActive(int32 Link) const
{
    return Gears.Links.IsValidIndex(Link) && !BlockedLink(Link) &&
        (TimedLink(Link) || Gears.Links[Link].Transmits()) && !(Drive.Bypass & (1<<Link));
}

int32 USlatroGameSubsystem::ReadRow(int32 Reel) const
{
    if (ReadOverride!=PrimaryRows) return ReadOverride;
    if (Rule(ESlatroBossGimmick::Switch) && Circuit.Turn>0 && !Circuit.bManualRow)
    {
        constexpr int32 Rows[]={0,-1,1};
        return Rows[(Circuit.Turn-1)%3];
    }
    return Drive.Rows[Reel];
}

FReelCell USlatroGameSubsystem::ReadFace(int32 Reel) const
{
    FReelCell Face=Cell(Reel,ReadRow(Reel));
    if (ReadOverride==PrimaryRows)
        if (const FName* E=Drive.TempEnhancements.Find(Reel)) Face.EnhancementId=*E;
    return Face;
}

bool USlatroGameSubsystem::EligibleFace(int32 R) const
{
    return ScoresReel(R) && !Noisy(R) &&
        !(Boss==ESlatroBossGimmick::EdgeLock && (R==0 || R==4) &&
          ScoredSpinsThisRound==(ScoreId && !bScoreCommitted?1:0)) &&
        !(Boss==ESlatroBossGimmick::NoCherry && ReadFace(R).SymbolId=="cherry");
}

void USlatroGameSubsystem::SanitizeControls()
{
    if (CountBits(Drive.Held)>Capacity("hold_control")) Drive.Held=0;
    if (CountBits(Drive.Bypass)>Capacity("fine_clutch")) Drive.Bypass=0;
    if (!HasDrive("reverse_cpu")) Drive.bReverse=false;
    if (!HasDrive("variable_bus") && !HasDrive("upper_sensor") && !HasDrive("lower_sensor")) Circuit.bManualRow=false;
    if (!HasDrive("variable_bus"))
    {
        const int32 First=Drive.Rows[0];
        if (Drive.Rows.ContainsByPredicate([&](int32 V){return V!=First;}) ||
            (First && !HasDrive(First<0?"upper_sensor":"lower_sensor"))) Drive.Rows.Init(0,5);
    }
    if (Phase==ESlatroGamePhase::Nudging) ShowPreview();
}

void USlatroGameSubsystem::StartDriveSpin()
{
    SanitizeControls();
    HeldThisSpin=Drive.Held;
    Drive.Held=0;
    Drive.NextSpin();
    // Spend original spins first. Credits can score and trigger everything
    // except more credits, so even a guaranteed jackpot has a finite tail.
    Drive.bBonusSpin=Drive.Refunds>0 && SpinsLeft<=Drive.Refunds;
    if (Drive.bBonusSpin) --Drive.Refunds;
    ExtraSamples=0;
}

void USlatroGameSubsystem::BindDrive()
{
    using H=ESlatroHook;
    auto Bind=[this](H Hook,FName Id)
    {
        Machine.Bind(Hook,Id,[this](const auto&,const FSlatroMachineEvent& E,const FSlatroEffectSource& S,FSlatroMachine&)
        {
            const int32 N=FSlatroDrive::Units(S.Id,S.Level);
            if (S.Id=="dual_motor") SpinsLeft+=N;
            else if (S.Id=="fine_control") NudgesLeft+=N;
            else if (S.Id=="forecast_sensor") ExtraSamples+=N;
            else if (S.Id=="backup_drive" && !SpinsLeft) NudgesLeft+=N;
            else if (E.Detail=="jackpot" && S.Id=="turbo_motor" && !Drive.bBonusSpin)
            {
                SpinsLeft+=N;
                Drive.Refunds+=N;
            }
            else if (E.Detail=="jackpot" && S.Id=="chain_drive" && bLinkedJackpot) NudgesLeft+=N;
        });
    };
    // One opportunity per movement. Capacity applies Blueprint weights once.
    Machine.Bind(H::GearLinked,"gear_dynamo",[this](const auto&,const auto& E,const auto&,auto&)
    {
        if (E.Cause==ESlatroCause::Gear && E.Link>=0 && E.Id!=Drive.LastGeneratorEvent)
        {
            Drive.LastGeneratorEvent=E.Id;
            ++Drive.GeneratorMoves;
        }
    });
    Machine.Bind(H::SymbolCommitted,"conversion_dynamo",[this](const auto&,const auto& E,const auto&,auto&)
    {
        if (E.Cause!=ESlatroCause::WildSelection) return;
        const int32 Key=WildKey(E.Reel);
        if (WildSelections.Contains(Key)) Drive.Converted.Add(Key);
        else Drive.Converted.Remove(Key);
    });
    Bind(H::BlindStarted,"dual_motor"); Bind(H::BlindStarted,"fine_control");
    Bind(H::BeforeSpin,"forecast_sensor"); Bind(H::SpinEnded,"backup_drive");
    Bind(H::ScoreEnded,"turbo_motor"); Bind(H::ScoreEnded,"chain_drive");
}

// Inspect gross production from equipped gear and the current WILD choices.
// Only RouteEnergy mutates the resource ledger.
int32 USlatroGameSubsystem::PendingPower(FName Id) const
{
    int32 N=0;
    if (Id=="gear_dynamo") N=Drive.GeneratorMoves;
    if (Id=="conversion_dynamo")
        for (int32 R=0;R<5;++R) N+=Drive.Converted.Contains(WildKey(R)) && WildSelections.Contains(WildKey(R));
    return N*Capacity(Id);
}

bool USlatroGameSubsystem::DriveAction(FName Id,int32 Reel,int32 Option)
{
    using P=ESlatroGamePhase;
    if (bAtMenu || Busy() || bLinking || Machine.IsDispatching() || !ReelIndices.IsValidIndex(Reel) ||
        (Phase!=P::Ready && Phase!=P::Nudging) || !ControlAvailable() || !HasDrive(Id)) return false;
    const int32 Flag=1<<Reel;
    if (Id=="hold_control")
    {
        if (Phase!=P::Ready || LockedForNudge(Reel) || CountBits(Drive.Held^Flag)>Capacity(Id)) return false;
        Drive.Held^=Flag;
    }
    else if (Phase!=P::Nudging || FPlatformTime::Seconds()<NextNudge) return false;
    else if (Id=="reverse_cpu") Drive.bReverse=!Drive.bReverse;
    else if (Id=="parallel_cpu") Drive.Auxiliary=-Drive.Auxiliary;
    else if (Id=="fine_clutch")
    {
        if (Reel>=4 || BlockedLink(Reel) || !Gears.Links[Reel].Transmits() ||
            CountBits(Drive.Bypass^Flag)>Capacity(Id)) return false;
        Drive.Bypass^=Flag;
    }
    else if (Id=="upper_sensor" || Id=="lower_sensor" || Id=="variable_bus")
    {
        if (Option< -1 || Option>1 || (Id=="upper_sensor" && Option>0) || (Id=="lower_sensor" && Option<0)) return false;
        if (Rule(ESlatroBossGimmick::Switch) && !Circuit.bManualRow)
        {
            Drive.Rows.Init(ReadRow(0),5);
            Circuit.bManualRow=true;
        }
        if (Id=="variable_bus") Drive.Rows[Reel]=Option;
        else Drive.Rows.Init(Option,5);
        Drive.TempEnhancements.Reset();
    }
    else
    {
        if (!UsesLeft(Id) || (Id!="full_restore" && LockedForNudge(Reel))) return false;
        auto Apply=[&](int32 R,FReelCell Face)
        {
            const auto Before=Cell(R);
            Face.bWild=false;
            Copies.Add(R,Face);
            WildSelections.Remove(WildKey(R));
            Drive.TempEnhancements.Remove(R);
            CommitCell(ESlatroCause::Cartridge,R,ReelIndices[R],Before,Cell(R),Machine.State.SpinId,Id);
        };
        if (Id=="solo_drive")
        {
            FSlatroMachineEvent Move(ESlatroHook::ReelMoved,ESlatroCause::Cartridge,Machine.State.SpinId);
            Move.Reel=Reel; Move.Detail=Id; Move.From=ReelIndices[Reel]; Move.Before=Cell(Reel);
            const int32 Size=ReelStrips[Reel].Num();
            Copies.Remove(Reel); Drive.TempEnhancements.Remove(Reel);
            Move.To=ReelIndices[Reel]=Dice.RandRange(0,Size-1);
            Move.After=Cell(Reel);
            Move.Direction=(Move.To-Move.From+Size)%Size;
            const uint64 Stop=Machine.Dispatch(*this,Move);
            CommitCell(Move.Cause,Reel,Move.To,Move.Before,Move.After,Stop,Id,Stop);
            for (auto& Step:NudgeSteps) Step=0;
            NudgeSteps[Reel]=Move.Direction+12;
            NextNudge=FPlatformTime::Seconds()+.32/Speed;
            OnNudge.Broadcast(Reel,NudgeSteps[Reel]);
        }
        else if (Id=="full_restore" || Id=="memory_core")
        {
            if (Drive.Previous.Num()!=5) return false;
            if (Id=="full_restore")
            {
                for (int32 I=0;I<5;++I) if (!LockedForNudge(I)) Apply(I,Drive.Previous[I]);
                Drive.Rows.Init(0,5);
                if (Rule(ESlatroBossGimmick::Switch)) Circuit.bManualRow=true;
                Drive.TempEnhancements.Reset();
            }
            else
            {
                auto Face=Cell(Reel);
                Face.SymbolId=Drive.Previous[Reel].SymbolId;
                if (Face.SymbolId==Cell(Reel).SymbolId) return false;
                Apply(Reel,Face);
            }
        }
        else if (Id=="symbol_copier" || Id=="enhance_copier")
        {
            if (Option!=1 && Option!=-1) return false;
            const int32 To=Reel+Option;
            if (!ReelIndices.IsValidIndex(To) || LockedForNudge(To) || Noisy(Reel)) return false;
            if (Id=="enhance_copier")
            {
                const FName Enh=ReadFace(Reel).EnhancementId;
                if (!EligibleFace(Reel) || Enh.IsNone() || ReadFace(To).EnhancementId==Enh) return false;
                Drive.TempEnhancements.Add(To,Enh);
            }
            else
            {
                auto Face=Cell(To);
                Face.SymbolId=Cell(Reel).SymbolId;
                if (Face.SymbolId==Cell(To).SymbolId) return false;
                Apply(To,Face);
            }
        }
        else return false;
        if (Id=="full_restore") ++Drive.Restores;
        else ++Drive.Spent.FindOrAdd(Id);
    }
    if (Phase==P::Nudging) ShowPreview();
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}
