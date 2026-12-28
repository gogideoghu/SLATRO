#include "SlatroEnergy.h"
#include "SlatroGameSubsystem.h"

namespace SlatroEnergy
{
    // All resource amounts are integral. Avoid signed overflow at the storage
    // boundary, without imposing a gameplay cap on a legal feedback loop.
    int64 Scale(int64 Amount,int64 Count)
    {
        if (Amount<=0 || Count<=0) return 0;
        return Amount>MAX_int64/Count?MAX_int64:Amount*Count;
    }
    int64 Sum(int64 A,int64 B) {return A>MAX_int64-B?MAX_int64:A+B;}
    int64 Keep(int64 Amount,int32 Percent)
    {
        return (Amount/100)*Percent+(Amount%100)*Percent/100;
    }
    struct FGroup
    {
        FSlatroTrigger First;
        TArray<int32> Visits;
    };
}

bool FSlatroEnergy::Owns(FName Id)
{
    static const TSet<FName> Ids={"micro_gen","reel_gen","nudge_gen","jackpot_gen","power_bank","super_bank","power_amp","power_chip","electric_motor","electric_control","discharge","compound_plant","heat_gen","friction_gear","overvoltage","heat_amp","thermo_gen","cooling_fan","cooling_turbine","overclock","runaway","heat_bank","immortal_engine","critical_mass"};
    return Ids.Contains(Id);
}

bool FSlatroEnergy::Switchable(FName Id)
{
    return Id=="electric_motor" || Id=="electric_control" || Id=="discharge" ||
        Id=="cooling_fan" || Id=="overclock" || Id=="critical_mass";
}

int32 FSlatroEnergy::Units(FName Id,int32 Level)
{
    constexpr int32 One[]={1,1,1,2,2,2,3,3,3,4};
    constexpr int32 Two[]={2,2,2,3,3,4,4,5,5,6};
    constexpr int32 Five[]={5,6,7,8,9,10,12,14,16,20};
    constexpr int32 Ten[]={10,12,14,16,18,21,24,28,32,40};
    constexpr int32 Bonus[]={1,1,1,1,2,2,2,2,2,3};
    const int32 I=FMath::Clamp(Level,1,10)-1;
    if (Id=="jackpot_gen") return Ten[I];
    if (Id=="heat_gen") return Five[I];
    if (Id=="electric_motor" || Id=="overclock") return Bonus[I];
    if (Id=="micro_gen" || Id=="nudge_gen" || Id=="electric_control" || Id=="friction_gear") return Two[I];
    return One[I];
}

bool FSlatroEnergy::Valid() const
{
    if (Power<0 || Heat<0 || Produced<0 || Spent<0 || Heated<0 || Cooled<0) return false;
    for (FName Id:Paused) if (!Switchable(Id)) return false;
    return true;
}

void FSlatroEnergy::ResetFlow()
{
    Produced=Spent=Heated=Cooled=Input=Peak=0;
    Paid.Reset();
    BonusSpins=BonusNudges=0;
    ChangedAt=-1.;
}

bool USlatroGameSubsystem::EnergyVisible() const
{
    if (Rule(ESlatroBossGimmick::Generator) || Rule(ESlatroBossGimmick::Furnace)) return true;
    if (Energy.Power || Energy.Heat || Energy.Produced || Energy.Heated) return true;
    for (const auto& L:Gears.Links) if (L.Kind==ESlatroGear::Generator) return true;
    for (const auto& Card:ActiveBag)
        for (const auto& A:Card.Abilities)
            if (FSlatroEnergy::Owns(A.JokerId) || A.JokerId=="gear_dynamo" || A.JokerId=="conversion_dynamo") return true;
    return false;
}

bool USlatroGameSubsystem::ToggleEnergy(FName Id)
{
    if (!FSlatroEnergy::Switchable(Id) || !HasDrive(Id) || bAtMenu || Busy() || bLinking ||
        Machine.IsDispatching() || (Phase!=ESlatroGamePhase::Ready && Phase!=ESlatroGamePhase::Nudging)) return false;
    if (!Energy.Paused.Remove(Id)) Energy.Paused.Add(Id);
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}

// Called inside the machine's outer frame only. Fold legitimate links, unique
// scoring reels and Blueprint visits before the existing per-owner ledger.
// Transfer dispatches the original resource hooks; their children cannot
// restart this plan. Conversions are evaluated in one forward pass.
void USlatroGameSubsystem::RouteEnergy(const FSlatroMachineEvent& E)
{
    using H=ESlatroHook;
    using namespace SlatroEnergy;
    if (E.Hook==H::ScoreEnded)
    {
        SpinsLeft+=Energy.BonusSpins;
        Drive.Refunds+=Energy.BonusSpins;
        NudgesLeft+=Energy.BonusNudges;
        Energy.BonusSpins=Energy.BonusNudges=0;
        Energy.Paid.Reset();
        return;
    }
    const bool Stop=E.Hook==H::SpinEnded, Move=E.Hook==H::NudgeUsed;
    const bool Score=E.Hook==H::ScoreStarted, End=E.Hook==H::BlindEnded;
    if (E.Hook==H::BeforeSpin || E.Hook==H::BlindStarted) {Energy.ResetFlow();return;}
    if (!(Stop || Move || Score || End) || Energy.LastRoot==E.Root) return;
    Energy.LastRoot=E.Root;
    if (Score) {Energy.Paid.Reset(); Energy.Input=Energy.Peak=0; Energy.BonusSpins=Energy.BonusNudges=0;}
    if (!EnergyVisible()) return;
    TArray<FGroup> Groups;
    VisitAbilities([&](const FSlatroTrigger& T)
    {
        const auto Id=T.Source.Id;
        if ((!FSlatroEnergy::Owns(Id) && Id!="gear_dynamo" && Id!="conversion_dynamo") || Energy.Paused.Contains(Id)) return;
        auto* Found=Groups.FindByPredicate([&](const FGroup& G){return G.First.Ability==T.Ability;});
        if (!Found)
        {
            Found=&Groups.AddDefaulted_GetRef();
            Found->First=T;
        }
        Found->Visits.Add(T.Source.Visit);
    });
    if (End)
    {
        int32 Electric=0,Thermal=0;
        for (const auto& G:Groups)
        {
            const auto& S=G.First.Source;
            const int32 Fraction=FSlatroEnergy::Retention(S.Level);
            if (S.Id=="super_bank") Electric=100;
            if (S.Id=="power_bank") Electric=FMath::Max(Electric,Fraction);
            if (S.Id=="heat_bank") Thermal=FMath::Max(Thermal,Fraction);
        }
        Energy.Power=E.bWon?Keep(Energy.Power,Electric):0;
        Energy.Heat=E.bWon?Keep(Energy.Heat,Thermal):0;
        Energy.ResetFlow();
        return;
    }
    auto Transfer=[&](const FSlatroEffectSource& S,H Kind,int64 Amount)
    {
        const bool Gain=Kind==H::PowerProduced || Kind==H::HeatGenerated;
        const bool Electric=Kind==H::PowerProduced || Kind==H::PowerConsumed;
        int64& Balance=Electric?Energy.Power:Energy.Heat;
        int64& Total=Electric?(Gain?Energy.Produced:Energy.Spent):(Gain?Energy.Heated:Energy.Cooled);
        if (Gain) Amount=FMath::Min<int64>(MAX_int64-Balance,Amount);
        if (Amount<=0 || (!Gain && Balance<Amount)) return false;
        const FSlatroMachine::FActive Actor{*this,E,&S,Machine.Current};
        TGuardValue<const FSlatroMachine::FActive*> Scope(Machine.Current,&Actor);
        Machine.OnTrace.Broadcast(E,ESlatroTrace::MachineEffect,S);
        return Machine.Transfer(Kind,Amount,[&]()
        {
            Balance+=Gain?Amount:-Amount;
            Total=Sum(Total,Amount);
            Energy.ChangedAt=FPlatformTime::Seconds();
            return true;
        });
    };
    auto Units=[](const FGroup& Group)
    {
        const auto& S=Group.First.Source;
        const int32 Amount=S.Id=="gear_dynamo" || S.Id=="conversion_dynamo"?
            FSlatroDrive::Units(S.Id,S.Level):FSlatroEnergy::Units(S.Id,S.Level);
        return Scale(Amount,Group.Visits.Num());
    };
    if ((Move && Rule(ESlatroBossGimmick::Generator)) || (Score && Rule(ESlatroBossGimmick::Furnace)))
    {
        FSlatroEffectSource Source;
        Source.Id=Move?"boss_generator":"boss_furnace";
        Source.AbilityIndex=-3;
        Transfer(Source,Move?H::PowerProduced:H::HeatGenerated,Move?3:10);
    }
    if (Move && E.GeneratorMask)
    {
        FSlatroEffectSource Gear;
        Gear.Id="generator_gear";
        Gear.AbilityIndex=-2;
        Transfer(Gear,H::PowerProduced,FPlatformMath::CountBits(uint32(E.GeneratorMask)));
    }
    const int32 Links=FPlatformMath::CountBits(uint32(Move?E.LinkedMask:Stop?CopiedStops:0));
    int32 ScoringReels=0,WildCount=0;
    if (Score)
    {
        for (int32 R=0;R<5;++R)
        {
            if (Drive.Converted.Contains(WildKey(R)) && WildSelections.Contains(WildKey(R))) ++WildCount;
            if (!ScoresReel(R) || Noisy(R) ||
                (Boss==ESlatroBossGimmick::NoCherry && ReadFace(R).SymbolId=="cherry") ||
                (Boss==ESlatroBossGimmick::EdgeLock && ScoredSpinsThisRound==1 && (R==0 || R==4))) continue;
            ++ScoringReels;
        }
    }
    for (auto& G:Groups)
    {
        const auto& S=G.First.Source;
        const int64 N=Units(G);
        if (Links && S.Id=="gear_dynamo") Transfer(S,H::PowerProduced,Scale(Links,N));
        if (Links && S.Id=="friction_gear") Transfer(S,H::HeatGenerated,Scale(Links,N));
        if (Stop && S.Id=="micro_gen") Transfer(S,H::PowerProduced,N);
        if (Stop && S.Id=="compound_plant")
        {
            const double Rate=G.First.Ability->StoredMult;
            Transfer(S,H::PowerProduced,Scale(Rate>=double(MAX_int64)?MAX_int64:int64(Rate),G.Visits.Num()));
        }
        if (Move && S.Id=="nudge_gen") Transfer(S,H::PowerProduced,N);
        if (!Score) continue;
        if (S.Id=="heat_gen") Transfer(S,H::HeatGenerated,N);
        if (S.Id=="reel_gen") Transfer(S,H::PowerProduced,Scale(ScoringReels,N));
        if (S.Id=="conversion_dynamo") Transfer(S,H::PowerProduced,Scale(WildCount,N));
        if (S.Id=="jackpot_gen" && E.Detail=="jackpot") Transfer(S,H::PowerProduced,N);
    }
    if (!Score) return;

    // Voltage is sampled before the first spend. Order in the bay determines
    // which loads win a shortage. A refunded spin cannot issue more credits.
    Energy.Input=Energy.Power;
    int64 Used=0;
    for (const auto& G:Groups)
    {
        const auto& S=G.First.Source;
        const bool Motor=S.Id=="electric_motor", Control=S.Id=="electric_control";
        if (Motor && Drive.bBonusSpin) continue;
        if (!Energy.Power || (!Motor && !Control && S.Id!="discharge")) continue;
        const int64 Cost=Motor?10:Control?5:Energy.Power;
        const int32 Count=int32(FMath::Min<int64>(Energy.Power/Cost,G.Visits.Num()));
        if (!Transfer(S,H::PowerConsumed,Cost*Count)) continue;
        Used+=Cost*Count;
        if (Motor || Control)
        {
            const int32 Grant=Count*FSlatroEnergy::Units(S.Id,S.Level);
            if (Motor) Energy.BonusSpins+=Grant;
            else Energy.BonusNudges+=Grant;
        }
        else for (int32 Visit:G.Visits) Energy.Paid.Add(Visit,Cost);
    }
    for (const auto& G:Groups)
    {
        const auto& S=G.First.Source;
        if (Used && S.Id=="overvoltage") Transfer(S,H::HeatGenerated,Scale(Used,Units(G)));
        if (Used && S.Id=="compound_plant")
            G.First.Ability->StoredMult+=FSlatroEnergy::Units(S.Id,S.Level);
    }
    Energy.Peak=Energy.Heat;
    for (const auto& G:Groups)
        if (G.First.Source.Id=="thermo_gen")
            Transfer(G.First.Source,H::PowerProduced,Scale(Energy.Peak/5,Units(G)));

    // The threshold triggers before optional partial coolers. Output power
    // from heat is available for the next transaction, never fed back here.
    for (const auto& G:Groups)
    {
        if (Energy.Heat<100 || G.First.Source.Id!="critical_mass") continue;
        const int64 Released=Energy.Heat;
        if (Transfer(G.First.Source,H::HeatConsumed,Released))
            for (int32 Visit:G.Visits) Energy.Paid.Add(Visit,Released);
    }
    for (const auto& G:Groups)
    {
        const auto& S=G.First.Source;
        if (S.Id!="cooling_fan" && S.Id!="overclock") continue;
        if (S.Id=="overclock" && !ScoringReels) continue;
        const int32 Cost=S.Id=="cooling_fan"?10:20;
        const int32 Count=int32(FMath::Min<int64>(Energy.Heat/Cost,G.Visits.Num()));
        if (Transfer(S,H::HeatConsumed,int64(Count)*Cost))
            for (int32 I=0;I<Count;++I) Energy.Paid.Add(G.Visits[I],Cost);
    }
    const int64 Released=Energy.Peak-Energy.Heat;
    if (Released)
    {
        for (const auto& G:Groups)
        {
            const auto& S=G.First.Source;
            if (S.Id=="cooling_turbine") Transfer(S,H::PowerProduced,Scale(Released,Units(G)));
            if (S.Id=="immortal_engine")
                G.First.Ability->StoredMult+=double(Released)*EffectiveLevel(S.Level)*.01;
        }
    }
}
