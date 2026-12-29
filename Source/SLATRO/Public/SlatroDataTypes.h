#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SlatroDataTypes.generated.h"

/**
 * SLATRO v8 — Unreal Engine 5 DataTable & Runtime Struct Definitions
 * ------------------------------------------------------------------
 * 사용법:
 * 1. 프로젝트의 Source/<ProjectName>/Public/SlatroDataTypes.h 로 복사
 * 2. 빌드 후 Content Browser에서 assets/data_csv/DT_*.csv 파일 드래그 앤 드롭
 * 3. Row Struct로 아래 해당 FSlatro*Row 구조체를 선택하여 DataTable 임포트
 */

UENUM(BlueprintType)
enum class ESlatroRarity : uint8
{
    Common      UMETA(DisplayName = "일반"),
    Uncommon    UMETA(DisplayName = "고급"),
    Rare        UMETA(DisplayName = "희귀"),
    Legendary   UMETA(DisplayName = "전설"),
    Invalid     UMETA(Hidden)
};

UENUM(BlueprintType)
enum class ESlatroGamePhase : uint8
{
    Ready,
    Spinning,
    Nudging,
    Scoring,
    HubShopAndEvents UMETA(Hidden), // v1/v2 saves only
    GameOver,
    VictoryEndlessPrompt,
    MapSelect,
    Reward,
    Shop,
    Workshop,
    Event
};

UENUM(BlueprintType)
enum class ESlatroMapNodeType : uint8
{
    Battle, Elite, Shop, Workshop, Event, Boss
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroMapNode
{
    GENERATED_BODY()
    UPROPERTY(SaveGame, BlueprintReadOnly) int32 Floor = 1;
    UPROPERTY(SaveGame, BlueprintReadOnly) ESlatroMapNodeType Type = ESlatroMapNodeType::Battle;
    UPROPERTY(SaveGame, BlueprintReadOnly) TArray<int32> Next;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroRoute
{
    GENERATED_BODY()
    // Array indices are stable node IDs. The path includes the current node.
    UPROPERTY(SaveGame, BlueprintReadOnly) TArray<FSlatroMapNode> Nodes;
    UPROPERTY(SaveGame, BlueprintReadOnly) int32 Current = INDEX_NONE;
    UPROPERTY(SaveGame, BlueprintReadOnly) TArray<int32> Path;
    void Generate(int32 Seed);
    bool Valid() const;
    bool HasSingleStart() const;
    bool CanEnter(int32 Id) const;
    void TraceTo(int32 Id);
    bool SameAs(const FSlatroRoute& Other) const;
};

UENUM(BlueprintType)
enum class ESlatroBossGimmick : uint8
{
    None,
    HeavyLever, NoCherry, LessSpin, TaxMan, EdgeLock,
    Overheat, StaticNoise, HighVoltage, LockedReel,
    Magnet, Mirror, Generator, Furnace, Clock, Echo, Mutator, Switch, Clutch, Resonance, Chameleon, Overdrive
};

USTRUCT()
struct SLATRO_API FSlatroBossState
{
    GENERATED_BODY()
    UPROPERTY(SaveGame) int32 Turn=0;
    UPROPERTY(SaveGame) int32 Link=INDEX_NONE;
    UPROPERTY(SaveGame) int32 EchoReel=INDEX_NONE;
    UPROPERTY(SaveGame) int32 EchoAt=INDEX_NONE;
    UPROPERTY(SaveGame) int32 PendingEcho=INDEX_NONE;
    UPROPERTY(SaveGame) FName EchoSymbol;
    UPROPERTY(SaveGame) FName Mark;
    UPROPERTY(SaveGame) bool bManualRow=false;
};

// ============================================================================
// 1. DataTable Row Structs (CSV 1:1 매핑)
// ============================================================================

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroSymbolRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString ColorGroup; // red, yellow, green, purple, gold
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseChips = 10;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TextureName;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroEnhancementRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Label;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString StyleClass;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Chips = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Mult = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Factor = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Gold = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BreakChance = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroComboRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseChips = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseMult = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AddChipsPerLevel = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AddMultPerLevel = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroJokerRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Rarity;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseCost = 4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Hooks; // onSymbol, onEnd, onBlindClear, special, isBlueprint
    UPROPERTY(EditAnywhere, BlueprintReadWrite) double Value = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) double Extra = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RetriggerReel = -1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bRetriggerAll = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsBlueprint = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) double InitialStoredMult = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DescLv1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DescLv2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DescLv3;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DescPattern;
    // Derived during import from the nontransparent source pixels, in 512px coordinates.
    UPROPERTY(meta=(DataTableImportOptional)) FVector4 IconBounds = FVector4(0,0,512,512);

    ESlatroRarity Tier() const
    {
        if (Rarity==TEXT("일반")) return ESlatroRarity::Common;
        if (Rarity==TEXT("고급")) return ESlatroRarity::Uncommon;
        if (Rarity==TEXT("희귀")) return ESlatroRarity::Rare;
        if (Rarity==TEXT("전설")) return ESlatroRarity::Legendary;
        return ESlatroRarity::Invalid;
    }
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TextureName;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroTicketRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseCost = 4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TextureName;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroVoucherRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BaseCost = 8;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroBlindRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Ante = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int64 TargetScore = 750;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RewardGold = 4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString BossGimmickId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString BossRule;
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroEventStationRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0",ClampMax="1")) float WildChance=0.f;
    UPROPERTY(EditAnywhere) FName Pool;
    UPROPERTY(EditAnywhere) int32 Weight=10;
    UPROPERTY(EditAnywhere) FName Affinity;
    UPROPERTY(EditAnywhere) int32 Boost=0;
    UPROPERTY(EditAnywhere) FString TextureName;
};

// Row names are stable IDs. The links table uses cartridge IDs directly and
// scoped IDs for other contexts (boss_*, event_*, gear_*, slot_*).
USTRUCT()
struct SLATRO_API FSlatroKeywordRow : public FTableRowBase
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) FString Korean;
    UPROPERTY(EditAnywhere) FString English;
    UPROPERTY(EditAnywhere) int32 Category=0;
    UPROPERTY(EditAnywhere) FString Summary;
    UPROPERTY(EditAnywhere) FString Detail;
    UPROPERTY(EditAnywhere) FString Condition;
    UPROPERTY(EditAnywhere) FString Timing;
    UPROPERTY(EditAnywhere) FString Target;
    UPROPERTY(EditAnywhere) FString Duration;
    UPROPERTY(EditAnywhere) FString Reset;
    UPROPERTY(EditAnywhere) FString Stacking;
    UPROPERTY(EditAnywhere) FString Related;
    UPROPERTY(EditAnywhere) FName Icon;
    UPROPERTY(EditAnywhere) FString Tint;
    UPROPERTY(EditAnywhere) FString Aliases;
    UPROPERTY(EditAnywhere) FName Metric;
};

USTRUCT()
struct SLATRO_API FSlatroKeywordLinkRow : public FTableRowBase
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) FString Terms;
    UPROPERTY(EditAnywhere) FString Hook;
    UPROPERTY(EditAnywhere) FName Preview;
};

USTRUCT()
struct SLATRO_API FSlatroEventOddsRow : public FTableRowBase
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) int32 Legacy=0;
    UPROPERTY(EditAnywhere) int32 Facility=0;
};

USTRUCT()
struct SLATRO_API FSlatroStationStock
{
    GENERATED_BODY()
    UPROPERTY(SaveGame) FName Id;
    UPROPERTY(SaveGame) TArray<FName> Cards;
};

// Selections are transient. Only a confirmed change and the consumed
// station are stored together. Card references survive bag reordering.
struct FSlatroStationPlan
{
    int32 Reel=0,Index=-1,Other=1,Destination=-1,Offer=-1,Link=0,Ability=0;
    FGuid Source,Target;
    FName Symbol,Enhancement;
    TArray<int32> Cuts;
    TArray<FName> Inserts;
    bool bModify=false;
};

struct FSlatroStationPreview
{
    FString Before,After,Note,Blocked;
    bool Allowed() const {return Blocked.IsEmpty();}
};

// ============================================================================
// 2. Runtime Gameplay Structs (장착 카트리지/창고/융합 + 슬롯 릴)
// ============================================================================

USTRUCT(BlueprintType)
struct SLATRO_API FReelCell
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName SymbolId = TEXT("cherry");
    UPROPERTY(SaveGame, BlueprintReadOnly) bool bWild=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName EnhancementId = TEXT("none"); // none, foil, mult, glass, gold
};

USTRUCT(BlueprintType)
struct SLATRO_API FJokerAbilityInstance
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName JokerId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Level = 1;
    UPROPERTY(SaveGame) TArray<FName> Learned;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) double StoredMult = 0.0; // 시작 배율과 누적 성장을 포함
};

USTRUCT(BlueprintType)
struct SLATRO_API FJokerCardInstance
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FGuid InstanceUid;
    /** 최대 3개까지 융합 대장간으로 합칠 수 있는 하이브리드 능력 목록 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FJokerAbilityInstance> Abilities;
    /** 도박사의 모루 실패 시 부여되는 저주 플래그 (판매가 반감, 동일합성 제한) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsCursed = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 UpgradeCount = 0;

    bool IsFused() const { return Abilities.Num() > 1; }
    bool CanAcceptMoreFusion() const { return Abilities.Num() < 3; }
};

USTRUCT(BlueprintType)
struct SLATRO_API FSlatroHighScoreData
{
    GENERATED_BODY()

    UPROPERTY(SaveGame) TMap<int32,int32> Attempts;
    UPROPERTY(SaveGame) TMap<int32,int32> Wins;
    // Retain the v1 tagged integer verbatim, including 2^63-1. New scoring uses only BestSpinScore.
    UPROPERTY(SaveGame) int64 BestSingleSpin=0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) double BestSpinScore = 0;
    UPROPERTY() bool bLegacySaturated = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BestAnte = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BestBlindsCleared = 0;
};

