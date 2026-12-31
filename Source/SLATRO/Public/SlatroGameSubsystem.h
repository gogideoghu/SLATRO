#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "SlatroDataTypes.h"
#include "SlatroMachine.h"
#include "SlatroGears.h"
#include "SlatroDrive.h"
#include "SlatroEnergy.h"
#include "SlatroGameSubsystem.generated.h"

class USlatroRunSaveGame;
class USlatroUserSettings;
class UTexture2D;
struct FSlatroScoreContext;

enum class ESlatroCardContainer : uint8 { Equipped, Stash };
// One notification per committed change. Invalid GUID means no card on that side.
DECLARE_MULTICAST_DELEGATE_TwoParams(FSlatroEquipmentChanged,FGuid /* Equipped */,FGuid /* Unequipped */);

struct FSlatroCardSlot
{
    ESlatroCardContainer Container=ESlatroCardContainer::Equipped;
    int32 Index=INDEX_NONE;
};

UCLASS()
class SLATRO_API USlatroSaveGame : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY(SaveGame) FSlatroHighScoreData Records;
    UPROPERTY(SaveGame) int32 FormatVersion=1;
    FSlatroHighScoreData ReadRecords() const
    {
        auto Result=Records;
        if(FormatVersion==1)
        {
            Result.BestSpinScore=double(Records.BestSingleSpin);
            Result.bLegacySaturated=Records.BestSingleSpin==MAX_int64;
        }
        return Result;
    }
};

USTRUCT(BlueprintType)
struct SLATRO_API FScoringStep
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FString Caption;
    UPROPERTY(BlueprintReadOnly) int32 Reel = -1;
    UPROPERTY(BlueprintReadOnly) int32 JokerIndex = -1;
    UPROPERTY(BlueprintReadOnly) double Chips = 0;
    UPROPERTY(BlueprintReadOnly) double Mult = 1;
    UPROPERTY(BlueprintReadOnly) int32 Money = 0;
    UPROPERTY(BlueprintReadOnly) bool bBroken = false;
    int32 Row=0;
    bool bTemporary=false;
    // Presentation only. Line starts and score conversions replace the running totals.
    bool bRebase=false;
    double AppliedFactor=1.;
    uint64 BreakCause=0; // Playback only. No pending score steps are saved.
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSlatroSignal);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSlatroPhaseSignal, ESlatroGamePhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSlatroStepSignal, FScoringStep, Step);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSlatroNudgeSignal, int32, Reel, int32, Direction);

UCLASS()
class SLATRO_API USlatroGameSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    bool LoadCatalog();
#if WITH_EDITOR
    bool CheckExpansion();
    bool CheckBayOrder();
    bool CheckStashDrag();
    bool CheckMachine();
    bool CheckGears();
    bool CheckDrive();
    bool CheckEnergy();
    bool CheckStations();
    bool CheckBosses();
    bool CheckStrategies();
    bool MeasureGears();
    int32 GearPreviews=0, GearSaveRequests=0;
    bool CheckWild();
    bool MeasureWild();
    bool AutoWild();
    bool SimulateRuns(int32 Runs,int32 Reserve,bool bChooseWild=false,bool bChooseGears=false,bool bPreferDrive=false,int32 EnergyPolicy=0,bool bFacilities=false);
#endif
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Symbols;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Enhancements;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Combos;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Jokers;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Tickets;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Vouchers;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> Blinds;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UDataTable> EventStations;
    UPROPERTY() TObjectPtr<UDataTable> EventOdds;
    UPROPERTY() TObjectPtr<UDataTable> Keywords;
    UPROPERTY() TObjectPtr<UDataTable> KeywordLinks;
    const FSlatroKeywordRow* Keyword(FName Id) const;
    TArray<FName> TermsFor(FName Context) const;
    TArray<FName> SearchTerms(const FString& Query,int32 Category=0) const;
    bool ValidateKeywords() const;
    FString KeywordValue(FName Metric) const;
    FString CircuitPreview(const FJokerAbilityInstance& Ability,int32 Slot=INDEX_NONE) const;
    double ResourceEffect(FName Id,int32 Level,int64 Amount) const;
    bool ConnectedReel(int32 Reel) const;
    TArray<FSlatroStationStock> StationStock;
    bool bLegacyGear=false;
    bool Facility(FName Id) const;
    bool StationCard(FName StationId,FName CardId) const;
    void DrawStations();
    void StockStations(int32 Seed);
    const TArray<FName>& StationOffers(FName Id) const;
    FSlatroStationPreview PreviewStation(FName Id,const FSlatroStationPlan& Plan) const;
    bool ApplyStation(FName Id,const FSlatroStationPlan& Plan);
    UPROPERTY() TMap<FName,TObjectPtr<UTexture2D>> Textures;
    UPROPERTY() TObjectPtr<UTexture2D> PanelAtlas;
    TMap<FName,FVector4> CartridgeBounds;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> Backgrounds;
    UPROPERTY(BlueprintAssignable) FSlatroSignal OnStateChanged;
    UPROPERTY(BlueprintAssignable) FSlatroPhaseSignal OnPhaseChanged;
    UPROPERTY(BlueprintAssignable) FSlatroSignal OnLethalSpinFire;
    UPROPERTY(BlueprintAssignable) FSlatroSignal OnMachineOverload;
    UPROPERTY(BlueprintAssignable) FSlatroSignal OnFusion;
    UPROPERTY(BlueprintAssignable) FSlatroStepSignal OnScoringStepTriggered;
    FSlatroSignal OnScorePaid;
    UPROPERTY(BlueprintAssignable) FSlatroNudgeSignal OnNudge;

    UPROPERTY(BlueprintReadOnly) ESlatroGamePhase Phase = ESlatroGamePhase::Ready;
    UPROPERTY(BlueprintReadOnly) ESlatroBossGimmick Boss = ESlatroBossGimmick::None;
    UPROPERTY(BlueprintReadOnly) int32 Ante = 1;
    UPROPERTY(BlueprintReadOnly) int32 BlindIndex = 0;
    UPROPERTY(BlueprintReadOnly) double RoundScore = 0;
    UPROPERTY(BlueprintReadOnly) double TargetScore = 750;
    UPROPERTY(BlueprintReadOnly) double LastGain = 0;
    UPROPERTY(BlueprintReadOnly) int32 Gold = 6;
    UPROPERTY(BlueprintReadOnly) int32 SpinsLeft = 4;
    UPROPERTY(BlueprintReadOnly) int32 MaxSpins = 4;
    UPROPERTY(BlueprintReadOnly) int32 NudgesLeft = 4;
    UPROPERTY(BlueprintReadOnly) int32 MaxNudges = 4;
    UPROPERTY(BlueprintReadOnly) int32 MaxBagSlots = 4;
    UPROPERTY(BlueprintReadOnly) int32 MaxStashSlots = 4;
    UPROPERTY(BlueprintReadOnly) TArray<FJokerCardInstance> ActiveBag;
    // ActiveBag stays dense and in firing order. Empty mapping means slots 0..N-1.
    TArray<int32> BaySlots;
    TArray<int32> StashSlots;
    FSlatroEquipmentChanged OnEquipmentChanged;
    int32 CardCapacity(ESlatroCardContainer Container) const;
    int32 CardSlot(ESlatroCardContainer Container,int32 Order) const;
    int32 CardOrder(FSlatroCardSlot Address) const;
    const FJokerCardInstance* CardAt(FSlatroCardSlot Address) const;
    int32 BaySlot(int32 Order) const;
    int32 BayOrder(int32 Slot) const;
    int32 FirstFreeBay() const;
    bool CanMoveCard(FGuid Id,FSlatroCardSlot From,FSlatroCardSlot To) const;
    bool MoveCard(FGuid Id,FSlatroCardSlot From,FSlatroCardSlot To);
    UPROPERTY(BlueprintReadOnly) TArray<FJokerCardInstance> StorageStash;
    UPROPERTY(BlueprintReadOnly) TArray<FName> OwnedTickets;
    UPROPERTY(BlueprintReadOnly) TSet<FName> OwnedVouchers;
    UPROPERTY(BlueprintReadOnly) TMap<FName,int32> ComboLevels;
    UPROPERTY(BlueprintReadOnly) TMap<FName,int32> JokerUpgradePurchases;
    UPROPERTY(BlueprintReadOnly) TArray<int32> ReelIndices;
    UPROPERTY(BlueprintReadOnly) FSlatroHighScoreData Records;
    UPROPERTY(BlueprintReadOnly) FScoringStep Display;
    UPROPERTY(BlueprintReadOnly) float Speed = 1.f;
    UPROPERTY(BlueprintReadOnly) FString BlindName;
    UPROPERTY(BlueprintReadOnly) FString BossText;
    UPROPERTY(BlueprintReadOnly) TArray<FName> ActiveEventStations;
    UPROPERTY(BlueprintReadOnly) TArray<FName> Offers;
    TArray<TArray<FReelCell>> ReelStrips;
    TMap<int32,FReelCell> Copies;
    UPROPERTY(BlueprintReadOnly) int32 ScoredSpinsThisRound = 0;
    // Round history survives an intervening save or a pending spin.
    FName LastHandId = NAME_None;
    int32 NudgesThisSpin = 0;
    int32 BlindReward = 0, Payout = 0, Cleared = 0, UsedNudges = 0;
    int32 ExtraChips = 0, ExtraMult = 0, Boost = 1;
    int32 AltarUseCount = 0, Cursor = 0;
    int32 LuckMeter=20, SampleCount=0, GambleUses=0, Interest=0, RunSpins=0;
    double RunBest=0;
    bool bDismantled=false;
    FName BossTicket;
    TArray<FName> ComboOffers, ModOffers;
    UFUNCTION(BlueprintPure) static double GetEffectiveLevel(int32 Level);
    static double EffectiveLevel(int32 Level) {return GetEffectiveLevel(Level);}
    bool bAtMenu=true, bReturnPending=false, bDeleting=false;
    bool bHasSlot=false;
    UPROPERTY() TObjectPtr<USlatroUserSettings> Settings;
    UPROPERTY() TObjectPtr<USlatroRunSaveGame> SavedRun;
    FString Slot(const TCHAR* Name) const;
    void LoadProfile();
    void SaveSettings();
    bool ResumeRun();
    void BeginRun();
    void SaveRun(bool bManual=false,bool bReturn=false);
    void DeleteRun();
    bool Busy() const {return bReturnPending || bDeleting;}
    bool Writing() const {return bSaving || bWritingRun || bDirty || Busy();}
    bool bSessionQA=false;
    FString Describe(FName Id,int32 Level) const;
    static double ExpectedSamples(int32 Meter);
    int32 LuckScore(const TArray<int32>& Positions) const;
    void ChooseStops();
    bool ScoresReel(int32 Reel) const;
    int32 UpgradeLevel(FName Id) const;
    int32 ModPrice(FName Type) const;
    bool BuyMod(int32 Slot);
    int32 PaidReplacements=0;
    int64 ReplacementPrice(int32 Paid) const;
    int64 EditCost(FName Mode,FName Id) const;
    bool EditReel(int32 Reel,int32 Index,FName Mode,FName Id);
    int32 FreeAdds=0,FreeCuts=0;
    int32 StationCost(FName Id) const;
    bool bOverkill = false, bNoSave = false;
    bool bLastAnvilCursed=false;
    FRandomStream Dice;
    FString Notice;
    double NoticeUntil = 0;
    static constexpr int32 JokerAnimationLimit=100;
    static constexpr float OverloadSeconds=.68f;
    int32 ShownJokers=0, FastJokers=0;
    bool bOverloading=false;
    FSlatroMachine Machine;
    FSlatroGearTrain Gears;
    FSlatroEnergy Energy;
    bool EnergyVisible() const;
    bool ToggleEnergy(FName Id);
    FSlatroDrive Drive;
    bool HasDrive(FName Id) const;
    bool ControlAvailable() const;
    int32 Capacity(FName Id) const;
    int32 UsesLeft(FName Id);
    bool DriveAction(FName Id,int32 Reel,int32 Option=0);
    bool LinkActive(int32 Link) const;
    int32 ReadRow(int32 Reel) const;
    FReelCell ReadFace(int32 Reel) const;
    bool EligibleFace(int32 Reel) const;
    bool FreeNudge() const;
    int32 PendingPower(FName Id) const;
    int32 HeldThisSpin=0;
    bool IsDriveId(FName Id) const;
    bool ClaimGear(int32 Offer,int32 Link);
    bool FitGear(int32 Link,ESlatroGear Kind);
    bool SwapGears(int32 A,int32 B);
    bool ToggleClutch(int32 Link);
    bool BlockedLink(int32 Link) const;
    int32 NudgeSteps[5]={};
    void ResetPlayback();
    TArray<FScoringStep> Queue;
    FName Hand;
    TArray<FName> ComboOrder;

    const FSlatroSymbolRow& Symbol(FName Id) const;
    const FSlatroComboRow& Combo(FName Id) const;
    const FSlatroJokerRow& Joker(FName Id) const;
    static bool MatchesSymbol(FName Id,FName SymbolId);
    const FSlatroEnhancementRow& Enhancement(FName Id) const;
    FReelCell Cell(int32 Reel, int32 Offset=0) const;
    // Strip positions cannot change in the middle of a spin. Store the choice
    // by physical cell so nudging away and back leaves both choices intact.
    TMap<int32,FName> WildSelections;
    int32 WildKey(int32 Reel) const {return ReelIndices[Reel]*5+Reel;}
    UFUNCTION(BlueprintPure) bool CanChooseWild(int32 Reel) const;
    UFUNCTION(BlueprintCallable) bool ChooseWild(int32 Reel,FName SymbolId);
    FName EvaluateWith(int32 Reel,FName SymbolId) const;
    UFUNCTION(BlueprintPure) TArray<FReelCell> GetVisible3x5Grid() const;
    UFUNCTION(BlueprintPure) double ComputeTargetScore(int32 InAnte, int32 BlindInAnte) const;
    int32 ComputeBlindReward(int32 InAnte, int32 BlindInAnte) const;
    UFUNCTION(BlueprintCallable) void StartNewRun();
    UFUNCTION(BlueprintCallable) void StartBlind(int32 Index);
    bool CanSettle() const;
    UFUNCTION(BlueprintCallable) bool NudgeReel(int32 Reel, int32 Direction);
    UFUNCTION(BlueprintCallable) bool Settle();
    UFUNCTION(BlueprintCallable) bool UseTicket(int32 Index);
    UFUNCTION(BlueprintCallable) void ContinueRun();
    UFUNCTION(BlueprintPure) FName EvaluatePayline() const;
    void BuildQueue();
    void FinishSpin();
    void AdvanceScore();
    void FinishScore();
    void ChangePhase(ESlatroGamePhase Next);
    bool CanNudge(int32 Reel) const;
    bool CanManage() const;
    bool Tell(const FString& Message, bool Result=false);
    void ShowPreview();
    UPROPERTY(BlueprintReadOnly) FSlatroRoute Route;
    UPROPERTY(BlueprintReadOnly) TArray<FName> RewardChoices;
    TArray<FName> ReserveTickets;
    int32 PurchasedMask = 0;
    bool Sold(int32 Slot) const {return Slot>=0 && Slot<8 && (PurchasedMask & (1<<Slot))!=0;}
    void OpenMap(int32 NewAnte);
    void MigrateRoute(int32 Seed);
    UFUNCTION(BlueprintCallable) bool EnterNode(int32 Id);
    UFUNCTION(BlueprintCallable) bool ClaimReward(int32 Index);
    void CompleteNode();
    void GenerateHubOffers();
    static constexpr int32 BossCount=21;
    int32 BossBase=0;
    FSlatroBossState Circuit;
    bool Rule(ESlatroBossGimmick Kind) const;
    void BeginBossSpin();
    void FinishBossStops();
    FReelCell BossFace(int32 Reel,int32 At,FReelCell Face) const;
    double EncounterTarget(int32 Stage,int32 Blind,ESlatroBossGimmick Kind,int32 Turn=1) const;
    bool ReverseRead() const;
    FName BossIcon(ESlatroBossGimmick Kind) const;
    FString RuleHint() const;
    bool TimedLink(int32 Link) const;
    TArray<ESlatroBossGimmick> BossDeck;
    int32 BossCycle=INDEX_NONE;
    int32 NoiseReel=INDEX_NONE;
    int32 PendingSpinPenalty=0;
    TArray<FName> ResolvedChoices;
    void PrepareBossDeck(int32 Seed,bool bLegacy=false);
    ESlatroBossGimmick UpcomingBoss() const;
    const FSlatroBlindRow& BossRow(ESlatroBossGimmick Kind) const;
    bool DisabledCard(int32 Slot) const;
    bool LockedForNudge(int32 Reel) const;
    bool Noisy(int32 Reel) const;
    void RollNoise();
    static bool IsChoice(FName Id);
    UFUNCTION(BlueprintCallable) bool ChooseEvent(FName StationId,int32 Choice,FGuid Target);
    bool IsService() const;
    bool AtService(ESlatroGamePhase Kind) const;
    TArray<FName> DrawPool(int32 Count, bool bEliteReward, int32 MinimumFirst);
    UFUNCTION(BlueprintCallable) TArray<FName> DrawCartridges(int32 Count, bool bEliteReward);
    int32 Price(int32 Cost) const;
    int32 OfferPrice(int32 Slot) const;
    int32 LevelPrice(FName Id) const;
    UFUNCTION(BlueprintCallable) bool Buy(int32 Slot);
    UFUNCTION(BlueprintCallable) bool UpgradeCombo(FName Id);
    UFUNCTION(BlueprintCallable) bool EnhanceReel(int32 Reel, FName Id);

    FJokerCardInstance* FindCard(FGuid Id);
    FGuid Match(const FJokerCardInstance& Card) const;
    FJokerCardInstance CreateJokerInstance(FName Id) const;
    FGuid AddCard(FName Id);
    int32 SellPrice(const FJokerCardInstance& Card) const;
    UFUNCTION(BlueprintCallable) bool Sell(FGuid Id);
    UFUNCTION(BlueprintCallable) bool MoveJokerBetweenBagAndStash(FGuid Id);
    UFUNCTION(BlueprintCallable) bool SwapCards(FGuid First, FGuid Second);
    UFUNCTION(BlueprintCallable) bool ReorderActiveBag(int32 From, int32 To);
    UFUNCTION(BlueprintCallable) bool MergeIdenticalJokers(FGuid Source, FGuid Target);
    UFUNCTION(BlueprintCallable) bool UseFusionForge(FGuid Primary, FGuid Secondary);
    UFUNCTION(BlueprintCallable) bool UseUpgradeAltar(FGuid Id);
    UFUNCTION(BlueprintCallable) bool UseGamblersAnvil(FGuid Id);
    UFUNCTION(BlueprintCallable) bool UseDismantleBench(FGuid Id, bool bCash);
    void UpdateRecords();
private:
    friend class USlatroHUDWidget;
    friend class FSlatroMachine;
    bool bCommittingCards=false;
    int32 FirstFreeSlot(ESlatroCardContainer Container) const;
    void InsertCard(FSlatroCardSlot To,FJokerCardInstance&& Card);
    FJokerCardInstance TakeCard(ESlatroCardContainer Container,int32 Order,bool bKeepHole);
    bool CommitCards(FGuid Equipped={},FGuid Removed={},const FString& Message={});
    bool UpgradeEventCell(FName Station,int32 Reel,int32 Index,FName EnhancementId);
    static constexpr int32 BlueprintReach=5;
    void VisitAbilities(TFunctionRef<void(const FSlatroTrigger&)> Accept);
    void CommitCell(ESlatroCause Cause,int32 Reel,int32 Index,const FReelCell& Before,
        const FReelCell& After,uint64 Parent,FName Detail=NAME_None,uint64 Root=0);
    uint64 ScoreId=0;
    bool bScoreCommitted=false, bAdvancing=false;
    TArray<int32> PreviousStops;
    TArray<FReelCell> PreviousFaces;
    bool Spin();
    static constexpr int32 PrimaryRows=9;
    int32 ReadOverride=PrimaryRows, ExtraSamples=0;
    bool bLinkedJackpot=false;
    void RouteEnergy(const FSlatroMachineEvent& E);
    void BindDrive();
    void SanitizeControls();
    void StartDriveSpin();
    TArray<FReelCell> PendingLine;
    void CopyGearStops();
    bool bLinking=false;
    uint8 MovedMask=0, CopiedStops=0;
    void ExecuteJokerAbility(FJokerAbilityInstance& Ability, const FSlatroJokerRow& Data,
        const FReelCell* Face, FSlatroScoreContext& Context, FScoringStep& Score) const;
    void CombineAbility(FJokerAbilityInstance& Target, const FJokerAbilityInstance& Source) const;
    bool RemoveCard(FGuid Id);
    bool Station(FName Id, int32 Cost);
    bool FuseTwoJokers(FGuid Primary, FGuid Secondary);
    void RecordResult(bool Won);
    void SaveRecords();
    FTimerHandle Flow;
    int32 ClearBonus = 0;
    double NextNudge = 0;
    void PumpRun();
    void ReloadSlot();
    UPROPERTY() TObjectPtr<USlatroRunSaveGame> NextRun;
    UPROPERTY() TObjectPtr<USlatroRunSaveGame> WritingRun;
    bool bWritingRun=false, bManualPending=false;
    uint64 RunEpoch=0;
    bool bSaving = false, bDirty = false;
};
