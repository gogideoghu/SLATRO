#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/GameModeBase.h"
#include "SlatroGameSubsystem.h"
#include "SlatroHUDWidget.generated.h"

class USlatroHUDWidget;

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
    FName SessionMode;
    int SessionErrors=0;
    mutable bool bProofHovered=false;
    mutable bool bLayoutWarning=false;
    mutable TArray<FSlatroHit> Hits;
    FVector2f Mouse={-100,-100};
    FGuid Selected, Second;
    FName Modal, StationId;
    FSlatroStationPlan StationPlan;
    int32 WildReel=INDEX_NONE, WildPulseReel=INDEX_NONE;
    int32 GearLink=0, GearSwapFrom=INDEX_NONE;
    int32 DriveReel=2, DriveOption=0;
    FName DrivePick;
    float WildPulseAt=-1.f;
    int32 Page=0, ReelPick=0, ComboPick=6, KeyboardReel=2;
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
    int32 JokerSoundIndex=0;
    ESlatroGamePhase LastPhase=ESlatroGamePhase::Ready;
    static float CabinetScale(FVector2f S)
    {
        const float Fit=FMath::Min(S.X/1920.f,S.Y/1080.f);
        return Fit*(Fit<.7f?.966f:.931f);
    }
    bool bReducedMotion=false;
    double FlowSeconds=0;
    static constexpr double FlowPeriod=24.;
    int32 CurrentBackground=INDEX_NONE;
    FLinearColor CurrentA,CurrentB,TargetA,TargetB;
    virtual void NativeConstruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geo,const FSlateRect& Bounds,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geo,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geo,const FPointerEvent& Event) override;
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

