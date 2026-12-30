#include "SlatroMachine.h"
#include "SlatroGameSubsystem.h"

// Shared traversal for the native machine hooks and the existing score plan.
// Keep the original Blueprint depth and level rules. Only the current path is
// guarded: independent copies and later symbol repeats must still be visited.
void USlatroGameSubsystem::VisitAbilities(TFunctionRef<void(const FSlatroTrigger&)> Accept)
{
    int32 Visit=0;
    TSet<int32> Path;
    TFunction<void(int32,int32)> Walk=[&](int32 Slot,int32 Source)
    {
        if (!ActiveBag.IsValidIndex(Source) || DisabledCard(Source) || Source-Slot>BlueprintReach || Path.Contains(Source)) return;
        Path.Add(Source);
        auto& Card=ActiveBag[Source];
        for (int32 Index=0;Index<Card.Abilities.Num();++Index)
        {
            auto& Ability=Card.Abilities[Index];
            const auto& Row=Joker(Ability.JokerId);
            if (Row.bIsBlueprint)
            {
                if (ActiveBag.IsValidIndex(Source+1))
                    for (int32 i=0;i<FMath::Clamp(Ability.Level,1,10);++i) Walk(Slot,Source+1);
                continue;
            }
            Accept({{Card.InstanceUid,Ability.JokerId,Slot,Source,Index,Ability.Level,++Visit},&Ability,&Row});
        }
        Path.Remove(Source);
    };
    for (int32 i=0;i<ActiveBag.Num();++i) Walk(i,i);
}

bool FSlatroMachine::Bind(ESlatroHook Hook,FName Ability,FHandler Handler)
{
    if (Current || Ability.IsNone() || !Handler) return false;
    auto& Table=Handlers.FindOrAdd(Hook);
    if (Table.Contains(Ability)) return false;
    Table.Add(Ability,MoveTemp(Handler));
    return true;
}

uint64 FSlatroMachine::Dispatch(USlatroGameSubsystem& Game,FSlatroMachineEvent Event)
{
    const bool Outer=!Current;
    // A player nudge, its movement and the changed face form one transaction.
    // A new native face or deliberate retrigger starts a fresh transfer ledger.
    if (Outer && !Event.Root) Transfers.Reset();
    Event.Id=++State.Sequence;
    if (!Outer) Event.Root=Current->Event.Root;
    else if (!Event.Root) Event.Root=Event.Id;
    if (Current)
    {
        if (!Event.Parent) Event.Parent=Current->Event.Id;
        if (Current->Actor) Event.Origin=*Current->Actor;
    }
    if (Event.Hook==ESlatroHook::BlindStarted) {State.BlindId=Event.Id; State.SpinId=0;}
    if (Event.Hook==ESlatroHook::BeforeSpin) State.SpinId=Event.Id;
    if (Event.Hook==ESlatroHook::GearLinked && Event.Cause==ESlatroCause::Gear)
    {
        ++Game.Drive.Linked;
        Game.Drive.Reversed+=Event.Gear==ESlatroGear::Reverse;
    }
    const FActive Frame{Game,Event,nullptr,Current};
    TGuardValue<const FActive*> Guard(Current,&Frame);
    OnTrace.Broadcast(Event,ESlatroTrace::Event,FSlatroEffectSource{});
    if (Outer) Game.RouteEnergy(Event);
    const auto* Table=Handlers.Find(Event.Hook);
    if (!Table) return Event.Id;

    Game.VisitAbilities([&](const FSlatroTrigger& Trigger)
    {
        const auto& Source=Trigger.Source;
        const auto* Handler=Table->Find(Source.Id);
        if (!Handler) return;
        for (const FActive* P=Frame.Parent;P;P=P->Parent)
        {
            if (P->Actor && P->Actor->Card==Source.Card && P->Actor->AbilityIndex==Source.AbilityIndex)
            {
                OnTrace.Broadcast(Event,ESlatroTrace::CycleBlocked,Source);
                return;
            }
        }
        OnTrace.Broadcast(Event,ESlatroTrace::MachineEffect,Source);
        const FActive Active{Game,Event,&Source,Frame.Parent};
        TGuardValue<const FActive*> Scope(Current,&Active);
        (*Handler)(Game,Event,Source,*this);
    });
    return Event.Id;
}

bool FSlatroMachine::SignalGear(int32 Reel,int32 Direction)
{
    if (!Current || !Current->Actor || !Current->Game.ReelIndices.IsValidIndex(Reel) ||
        (Direction!=1 && Direction!=-1)) return false;
    FSlatroMachineEvent Child(ESlatroHook::GearLinked,ESlatroCause::Cartridge);
    Child.Reel=Reel;
    Child.Direction=Direction;
    Child.To=Current->Game.ReelIndices[Reel];
    Child.After=Current->Game.Cell(Reel);
    Dispatch(Current->Game,Child);
    return true;
}

// A handler can change a settled reel without spending another player input.
// Restrict writes to the stop/nudge transaction, never the frozen score plan.
bool FSlatroMachine::MoveReel(int32 Reel,int32 Direction)
{
    if (!Current || !Current->Actor || (Direction!=1 && Direction!=-1)) return false;
    const FActive* Root=Current;
    while (Root->Parent) Root=Root->Parent;
    const auto& Input=Root->Event;
    if (Input.Hook!=ESlatroHook::SpinEnded && Input.Hook!=ESlatroHook::NudgeUsed &&
        !(Input.Hook==ESlatroHook::ReelMoved && Input.Cause==ESlatroCause::Nudge)) return false;

    auto& G=Current->Game;
    if (!G.ReelIndices.IsValidIndex(Reel) || G.LockedForNudge(Reel)) return false;
    if (G.bLinking)
    {
        if (G.MovedMask & (1<<Reel)) return false;
        G.MovedMask|=1<<Reel;
        G.NudgeSteps[Reel]=Direction;
    }
    FSlatroMachineEvent Move(ESlatroHook::ReelMoved,ESlatroCause::Cartridge);
    Move.Reel=Reel;
    Move.Direction=Direction;
    Move.From=G.ReelIndices[Reel];
    Move.Before=G.Cell(Reel);
    const int32 Size=G.ReelStrips[Reel].Num();
    G.Drive.TempEnhancements.Remove(Reel);
    G.Copies.Remove(Reel);
    Move.To=G.ReelIndices[Reel]=(Move.From+Direction+Size)%Size;
    Move.After=G.Cell(Reel);
    const uint64 Stop=Dispatch(G,Move);
    G.CommitCell(Move.Cause,Reel,Move.To,Move.Before,Move.After,Stop);
    return true;
}

bool FSlatroMachine::Transfer(ESlatroHook Hook,int64 Amount,TFunctionRef<bool()> Commit)
{
    if (!Current || !Current->Actor || Amount<=0 ||
        (Hook!=ESlatroHook::PowerProduced && Hook!=ESlatroHook::PowerConsumed &&
         Hook!=ESlatroHook::HeatGenerated && Hook!=ESlatroHook::HeatConsumed)) return false;
    const auto& Source=*Current->Actor;
    if (Transfers.ContainsByPredicate([&](const FTransfer& T)
        {return T.Card==Source.Card && T.Index==Source.AbilityIndex && T.Kind==Hook;}))
    {
        const FActive Notification{Current->Game,Current->Event,nullptr,Current};
        TGuardValue<const FActive*> Guard(Current,&Notification);
        OnTrace.Broadcast(Current->Event,ESlatroTrace::DuplicateBlocked,Source);
        return false;
    }
    const int32 Index=Transfers.Add({Source.Card,Source.AbilityIndex,Hook});
    if (!Commit()) {Transfers.RemoveAt(Index); return false;}
    FSlatroMachineEvent Child(Hook,ESlatroCause::Cartridge);
    Child.Amount=Amount;
    Child.Reel=Current->Event.Reel;
    Dispatch(Current->Game,Child);
    return true;
}

void FSlatroMachine::RecordScore(USlatroGameSubsystem& Game,ESlatroHook Hook,uint64 Parent,int32 Reel,const FSlatroEffectSource& Source)
{
    const uint64 Id=++State.Sequence;
    if (!OnTrace.IsBound()) return;
    FSlatroMachineEvent Event(Hook,ESlatroCause::Cartridge,Parent);
    Event.Id=Id;
    Event.Root=Parent;
    Event.Origin=Source;
    Event.Reel=Reel;
    const FActive Frame{Game,Event,nullptr,Current};
    TGuardValue<const FActive*> Guard(Current,&Frame);
    OnTrace.Broadcast(Event,ESlatroTrace::ScoreEffect,Source);
}

void USlatroGameSubsystem::CommitCell(ESlatroCause Cause,int32 Reel,int32 Index,const FReelCell& Before,
    const FReelCell& After,uint64 Parent,FName Detail,uint64 Root)
{
    if (Before.SymbolId==After.SymbolId && Before.EnhancementId==After.EnhancementId && Before.bWild==After.bWild) return;
    FSlatroMachineEvent Event(ESlatroHook::SymbolCommitted,Cause,Parent);
    Event.Reel=Reel;
    Event.To=Index;
    Event.Before=Before;
    Event.After=After;
    Event.Detail=Detail;
    Event.Root=Root;
    Machine.Dispatch(*this,Event);
}
