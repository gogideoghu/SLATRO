#pragma once

#include "CoreMinimal.h"
#include "SlatroDataTypes.h"
#include "SlatroGears.h"
#include "SlatroMachine.generated.h"

class USlatroGameSubsystem;

// Only committed run state crosses a save boundary. Dispatch is synchronous.
// Zero is an unknown parent (new run or a v1-v5 save), never a replay request.
USTRUCT()
struct SLATRO_API FSlatroMachineState
{
    GENERATED_BODY()

    UPROPERTY(SaveGame) uint64 Sequence=0;
    UPROPERTY(SaveGame) uint64 BlindId=0;
    UPROPERTY(SaveGame) uint64 SpinId=0;
    UPROPERTY(SaveGame) TMap<FName,int64> Registers;

    bool Valid() const
    {
        return BlindId<=Sequence && SpinId<=Sequence && (!SpinId || SpinId>BlindId)
            && Sequence<MAX_uint64 && !Registers.Contains(NAME_None);
    }
};

enum class ESlatroHook : uint8
{
    BlindStarted, BeforeSpin, SpinEnded, ReelMoved, NudgeUsed, GearLinked, SymbolCommitted,
    ScoreStarted, SymbolScored, SymbolRetriggered, EndModifiers, ClearBonuses, ScoreEnded,
    PowerProduced, PowerConsumed, HeatGenerated, HeatConsumed, BlindEnded
};

enum class ESlatroCause : uint8
{
    Blind, Lever, Nudge, Ticket, Workshop, Station, Settlement, Breakage, Cartridge, WildSelection, Gear
};

// Slot owns the animation. Card + AbilityIndex owns persistent growth, including
// when several Blueprint paths resolve to the same ability in a fused card.
struct FSlatroEffectSource
{
    FGuid Card;
    FName Id;
    int32 Slot=INDEX_NONE, OwnerSlot=INDEX_NONE, AbilityIndex=INDEX_NONE, Level=0;
    int32 Visit=0;
    bool Copied() const {return OwnerSlot!=Slot;}
};

struct FSlatroTrigger
{
    FSlatroEffectSource Source;
    FJokerAbilityInstance* Ability;
    const FSlatroJokerRow* Row;
};

struct FSlatroMachineEvent
{
    ESlatroHook Hook;
    ESlatroCause Cause;
    uint64 Id=0, Parent=0, Root=0;
    FSlatroEffectSource Origin;
    FName Detail;
    int32 Reel=INDEX_NONE, From=INDEX_NONE, To=INDEX_NONE, Direction=0, Repeat=0;
    // For a nudge, the masks on NudgeUsed describe the whole input. Future
    // producers can credit the popcount in one guarded Transfer per owner.
    int32 Link=INDEX_NONE, SourceReel=INDEX_NONE;
    uint8 LinkedMask=0, GeneratorMask=0;
    ESlatroGear Gear=ESlatroGear::None;
    FReelCell Before, After;
    int64 Amount=0;
    bool bWon=false;

    FSlatroMachineEvent(ESlatroHook InHook,ESlatroCause InCause,uint64 InParent=0)
        : Hook(InHook),Cause(InCause),Parent(InParent) {}
};

enum class ESlatroTrace : uint8 { Event, MachineEffect, ScoreEffect, CycleBlocked, DuplicateBlocked };
DECLARE_MULTICAST_DELEGATE_ThreeParams(FSlatroTraceSignal,const FSlatroMachineEvent&,ESlatroTrace,const FSlatroEffectSource&);

// Native machine handlers are keyed by the same row IDs as score handlers.
// A handler sees a read-only game and may emit synchronous children only.
// Never retain callback references, change inventory or schedule delayed effects.
class SLATRO_API FSlatroMachine
{
public:
    using FHandler=TFunction<void(const USlatroGameSubsystem&,const FSlatroMachineEvent&,const FSlatroEffectSource&,FSlatroMachine&)>;
    bool Bind(ESlatroHook Hook,FName Ability,FHandler Handler);
    bool SignalGear(int32 Reel,int32 Direction);
    bool MoveReel(int32 Reel,int32 Direction);
    // One transfer of each kind per physical ability and causal root. The
    // mutation runs only after admission. Failed transfers publish nothing.
    bool Transfer(ESlatroHook Hook,int64 Amount,TFunctionRef<bool()> Commit);
    const FSlatroMachineState& Snapshot() const {return State;}
    bool SetRegister(FName Name,int64 Value)
    {
        if (!Current || !Current->Actor || Name.IsNone()) return false;
        State.Registers.Add(Name,Value);
        return true;
    }
    bool IsDispatching() const {return Current!=nullptr;}
    FSlatroTraceSignal OnTrace;

private:
    friend class USlatroGameSubsystem;
    friend class USlatroRunSaveGame;
    struct FActive
    {
        USlatroGameSubsystem& Game;
        const FSlatroMachineEvent& Event;
        const FSlatroEffectSource* Actor;
        const FActive* Parent;
    };
    struct FTransfer
    {
        FGuid Card;
        int32 Index;
        ESlatroHook Kind;
    };
    FSlatroMachineState State;
    TMap<ESlatroHook,TMap<FName,FHandler>> Handlers;
    const FActive* Current=nullptr;
    TArray<FTransfer> Transfers;
    uint64 Dispatch(USlatroGameSubsystem& Game,FSlatroMachineEvent Event);
    void RecordScore(USlatroGameSubsystem& Game,ESlatroHook Hook,uint64 Parent,int32 Reel,const FSlatroEffectSource& Source);
};
