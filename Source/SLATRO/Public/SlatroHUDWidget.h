#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/GameModeBase.h"
#include "SlatroGameSubsystem.h"
#include "SlatroScorePops.h"
#include "SlatroHUDWidget.generated.h"

class USlatroHUDWidget;
class SEditableText;

// The search field is the only focusable child of the painted reference screen.
UCLASS()
class SLATRO_API USlatroKeywordSearch : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY() TObjectPtr<USlatroHUDWidget> Host;
    TSharedPtr<SEditableText> Field;
    FVector2f LastSize=FVector2f::ZeroVector;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
};

struct FSlatroHint
{
    FName Context, Action, Modal;
    int32 Index=INDEX_NONE;
    FGuid Card;
    FSlateRect Anchor{}, Bounds{};
    double Started=0, Last=0;
    bool bVisible=false, bStash=false;
};

UCLASS(Blueprintable)
class SLATRO_API USlatroPanelWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly) TObjectPtr<USlatroHUDWidget> Host;
    FName PageId;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geo,const FSlateRect& Bounds,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
    UFUNCTION(BlueprintCallable) void Dispatch(FName Action,int32 Index=0);
};

class ASlotDrumActor;
class USlatroAudioFXSubsystem;
class UMaterialInstanceDynamic;

UCLASS()
class SLATRO_API ASlatroGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ASlatroGameMode();
    virtual void BeginPlay() override;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<class USlatroHUDWidget> Screen;
};

struct FSlatroHit
{
    FSlateRect Rect;
    FName Action;
    int32 Index;
};

// The tray is a single painted Slate surface, with no per-card UWidget.
// Use the same cabinet coordinates for paint, hit testing and capture.
struct FSlatroBayLayout
{
    static constexpr int32 PerPage=5;
    int32 Capacity;
    int32 Pages() const { return (Capacity+PerPage-1)/PerPage; }
    float Pitch() const { return Pages()>1?135.f:720.f/FMath::Max(1,Capacity); }
    FSlateRect Socket(int32 Slot) const
    {
        const float X=786+Pitch()*(Slot%PerPage);
        return FSlateRect(X,161,X+Pitch()-14,304);
    }
    int32 At(int32 Page,FVector2f Point) const
    {
        const int32 Start=Page*PerPage;
        for (int32 I=Start;I<FMath::Min(Capacity,Start+PerPage);++I)
            if (Socket(I).ContainsPoint(Point)) return I;
        return INDEX_NONE;
    }
};

struct FSlatroCardDrag
{
    static constexpr float Distance=8.f, Buffer=12.f;
    static constexpr double TabDelay=.25, PageDelay=.45;
    FGuid Session, Card;
    FSlatroCardSlot From, Target;
    int32 User=0, Capacity=0, StashCapacity=0, StartPage=0;
    uint32 Pointer=0;
    ESlatroGamePhase Phase=ESlatroGamePhase::Ready;
    // No card instances or widget pointers in the session. Check both lists,
    // including changes to the abilities of a card that kept its GUID.
    struct FStamp
    {
        FGuid Id;
        int32 Upgrades;
        bool Cursed;
        TArray<FJokerAbilityInstance> Abilities;
        bool Matches(const FJokerCardInstance& Item) const;
    };
    TArray<FStamp> Order;
    int32 EquippedCount=0;
    TArray<int32> Slots, StoredSlots;
    FVector2f Press{}, Grab{}, Size{};
    float Scale=1, Width=0;
    double PageHover=-1, SwitchAt=-1;
    bool bMoving=false, bOpenedStash=false, bPageLatched=false;
    bool Active() const { return Session.IsValid(); }
    bool Owns(const FPointerEvent& E) const { return int32(E.GetUserIndex())==User && E.GetPointerIndex()==Pointer; }
};

struct FSlatroCardGlide
{
    FGuid Card, Other;
    FVector2f Start{}, OtherStart{};
    float Time=-1;
    FSlatroCardSlot From{}, To{};
    bool Crossed() const { return From.Container!=To.Container; }
};

UCLASS(Blueprintable)
class SLATRO_API USlatroHUDWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly) TObjectPtr<USlatroGameSubsystem> Game;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<ASlotDrumActor> Drum;
    UPROPERTY() TObjectPtr<USlatroAudioFXSubsystem> FX;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Felt;
    UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Themes;
    TSharedPtr<FCompositeFont> InterfaceFont;
    FSlateFontInfo InterfaceStyle(float Points, bool bBold=false) const;
    bool bFontProof=false;
    UPROPERTY() TObjectPtr<class USlatroAudioSubsystem> Mixer;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TitleFelt;
    UPROPERTY() TArray<TObjectPtr<USlatroPanelWidget>> Panels;
    void AttachPanels();
    void SyncPanels();
    bool bQuitAfterWrite=false;
    bool bSettings=false;
    void ChangeVolume(int Index,int Value);
    void TestSession();
    int SessionStep=0;
    float SessionNext=2.f;
    FName SessionMode, PendingMenuTest;
    FGuid ProofDragSession;
    TOptional<FVector2f> ProofHover;
    int SessionErrors=0;
    mutable bool bProofHovered=false;
    mutable bool bLayoutWarning=false;
    mutable TArray<FSlatroHit> Hits;
    UPROPERTY() TObjectPtr<USlatroKeywordSearch> KeywordSearch;
    mutable FSlatroHint Hint;
    FString Query;
    TArray<FName> Matches;
    int32 Filter=0, BookPage=0;
    FName BookEntry, BookReturn;
    mutable FName Inspected;
    mutable FGuid InspectedCard;
    void FilterBook(const FString& Text,int32 Category,FName Jump=NAME_None);
    void BookAction(FName Action,int32 Index);
    void CloseBook();
    void UpdateSearchGeometry(FVector2f Size);
    FVector2f Mouse={-100,-100};
    FGuid Selected, Second;
    FSlatroCardDrag Drag;
    FSlatroCardGlide Glide;
    ESlatroCardContainer TrayContainer() const {return bStash?ESlatroCardContainer::Stash:ESlatroCardContainer::Equipped;}
    float GlideProgress() const;
    FName Modal, StationId;
    FSlatroStationPlan StationPlan;
    int32 WildReel=INDEX_NONE, WildPulseReel=INDEX_NONE;
    int32 GearLink=0, GearSwapFrom=INDEX_NONE;
    int32 DriveReel=2, DriveOption=0;
    FName DrivePick;
    float WildPulseAt=-1.f;
    int32 Page=0, ReelPick=0, ComboPick=6, KeyboardReel=2;
    int32 MapFocus=INDEX_NONE;
    FName EditType, EditSymbol;
    int32 EditIndex=-1, StatsPage=0;
    bool bStash=false, bEvents=false, bSwapping=false;
    double LeverStartedAt=-1.;
    float LeverDuration=.84f;
    float LeverPhase() const;
    FGuid SeatedCartridge;
    double SeatStart=-1.;
    float SeatPhase() const;
    void SeatCartridge(FGuid Id);
    float Clock=0, Shake=0, Flame=0, Fusion=0, Spark=0;
    FSlatroScorePops ScorePops;
    int32 JokerSoundIndex=0;
    ESlatroGamePhase LastPhase=ESlatroGamePhase::Ready;
    bool bWorkshopView=false;
    float CabinetScale(FVector2f S) const
    {
        const float Fit=FMath::Min(S.X/1920.f,S.Y/1080.f);
        return Fit*(bWorkshopView?.836f:Fit<.7f?.966f:.931f);
    }
    bool bReducedMotion=false;
    double FlowSeconds=0;
    static constexpr double FlowPeriod=24.;
    int32 CurrentBackground=INDEX_NONE;
    FLinearColor CurrentA,CurrentB,TargetA,TargetB;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geo,const FSlateRect& Bounds,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geo,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geo,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geo,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geo,const FPointerEvent& Event) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;
    virtual void NativeOnFocusLost(const FFocusEvent& Event) override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geo,const FKeyEvent& Event) override;
    void Act(FName Action, int32 Index=0);
    bool LeverFocused() const;
    bool CanPull() const;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
    friend class SSlatroLever;
    TSharedPtr<class SSlatroLever> LeverKey;
    void FocusLever();
    void PullLever();
    bool CanDragCard() const;
    bool DragValid(const FGeometry& Geo) const;
    void BeginCardPress(int32 Order,const FGeometry& Geo,const FPointerEvent& Event);
    void TrackCard(const FGeometry& Geo,const FPointerEvent& Event);
    void AdvanceDrag(double Now);
    void CancelCardPress(bool bReturn=false);
    void ApplicationActive(bool bActive);
public:
    void Back();
    void MoveMouse(const FGeometry& Geo,const FPointerEvent& Event);
    void ResetSelection();
    UFUNCTION() void PhaseChanged(ESlatroGamePhase Phase);
    UPROPERTY() TObjectPtr<class USceneCaptureComponent2D> ParticleView;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ParticleImage;
    UPROPERTY() TObjectPtr<class UNiagaraComponent> Emitter;
    UPROPERTY() TArray<TObjectPtr<class UNiagaraSystem>> Systems;
    int32 ParticleType=-1;
    void StartParticles(int Index);
    void StopParticles();
    float OverloadStart=0;
    UFUNCTION() void Overloaded();
    UFUNCTION() void Fire();
    UFUNCTION() void Fused();
    UFUNCTION() void Scored(FScoringStep Step);
    UFUNCTION() void Paid();
#if !UE_BUILD_SHIPPING
    void CheckPlay();
    void CheckMotion();
    bool bCheckFlow=false, bLayout=false;
    int32 MotionFrame=0;
    double LastFrameTime=0;
    TArray<float> FrameSamples;
    int32 CheckIndex=0;
    int32 CheckJokerEvents=0, CheckOverloads=0;
    float NextCheck=3.f;
#endif
};

