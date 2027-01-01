#include "SlatroHUDWidget.h"
#include "SlatroRunSaveGame.h"
#include "SlatroAudioSubsystem.h"
#include "SlatroAudioFXSubsystem.h"
#include "SlotDrumActor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/SlateFontInfo.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SLeafWidget.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#if !UE_BUILD_SHIPPING
#include "AudioDevice.h"
#include "Input/HittestGrid.h"
#endif
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"

using EPlay = ESlatroGamePhase;
using Sfx = ESlatroSfx;

ASlatroGameMode::ASlatroGameMode()
{
    DefaultPawnClass=nullptr;
    HUDClass=nullptr;
}

void ASlatroGameMode::BeginPlay()
{
    Super::BeginPlay();
    auto* PC=GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->IsLocalPlayerController()) return;
    auto* State=GetGameInstance()->GetSubsystem<USlatroGameSubsystem>();
    if (State->ReelStrips.IsEmpty()) return;
    UClass* HudClass=LoadClass<USlatroHUDWidget>(nullptr,TEXT("/Game/SLATRO/UI/WBP_MainHUD.WBP_MainHUD_C"));
    Screen=CreateWidget<USlatroHUDWidget>(PC,HudClass?HudClass:USlatroHUDWidget::StaticClass());
    Screen->Drum=Cast<ASlotDrumActor>(UGameplayStatics::GetActorOfClass(this,ASlotDrumActor::StaticClass()));
    if (!Screen->Drum) Screen->Drum=GetWorld()->SpawnActor<ASlotDrumActor>();
    Screen->SetIsFocusable(true);
    Screen->SetVisibility(ESlateVisibility::Visible);
    Screen->AddToViewport();
    Screen->AttachPanels();
    PC->bShowMouseCursor=true;
    PC->SetInputMode(FInputModeGameAndUI().SetWidgetToFocus(Screen->TakeWidget()).SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    Screen->SetKeyboardFocus();
    UE_LOG(LogTemp,Display,TEXT("SLATRO ready. 5 drums, %d symbols, %d cartridges"),State->Symbols->GetRowNames().Num(),State->Jokers->GetRowNames().Num());
}

// Only this focus target can turn a keyboard action into a pull.
class SSlatroLever final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SSlatroLever) {}
    SLATE_END_ARGS()
    void Construct(const FArguments&,USlatroHUDWidget* Owner) { Host=Owner; }
    virtual FVector2D ComputeDesiredSize(float) const override {return FVector2D::ZeroVector;}
    virtual bool SupportsKeyboardFocus() const override {return Host.IsValid() && Host->CanPull();}
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry&,const FSlateRect&,FSlateWindowElementList&,int32 Layer,const FWidgetStyle&,bool) const override
    {
        // The cabinet draws both the handle and focus ring using the same scale as its reels.
        return Layer;
    }
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
    {
        if(!HasKeyboardFocus() || !Host.IsValid()) return FReply::Unhandled();
        if(Event.GetKey()==EKeys::SpaceBar)
        {
            if(!Event.IsRepeat() && !Event.IsControlDown() && !Event.IsAltDown() && !Event.IsShiftDown() && !Event.IsCommandDown()) Host->PullLever();
            return FReply::Handled();
        }
        if(Event.GetKey()==EKeys::Escape)
            return FReply::Handled().SetUserFocus(Host->TakeWidget(),EFocusCause::SetDirectly);
        return FReply::Unhandled();
    }
private:
    TWeakObjectPtr<USlatroHUDWidget> Host;
};

TSharedRef<SWidget> USlatroHUDWidget::RebuildWidget()
{
    return SNew(SBox)
        .Padding(TAttribute<FMargin>::CreateLambda([this]()
        {
            const FVector2f Size=GetCachedGeometry().GetLocalSize();
            float Scale=CabinetScale(Size);
            const FVector2f Origin=(Size-FVector2f(1920,1080)*Scale)*.5f;
            return FMargin(Origin.X+1756*Scale,Origin.Y+354*Scale,Origin.X+56*Scale,Origin.Y+166*Scale);
        }))
        [ SAssignNew(LeverKey,SSlatroLever,this) ];
}

void USlatroHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    CancelCardPress();
    Glide={};
    Super::ReleaseSlateResources(bReleaseChildren);
    LeverKey.Reset();
}

bool USlatroHUDWidget::CanPull() const
{
    return Game && !Game->bAtMenu && !Game->Busy() && !bQuitAfterWrite && !bSwapping && !bSettings &&
           Modal.IsNone() && Game->Phase==EPlay::Ready && Game->SpinsLeft>0;
}

bool USlatroHUDWidget::LeverFocused() const
{
    return LeverKey && LeverKey->HasKeyboardFocus();
}

void USlatroHUDWidget::FocusLever()
{
    if(CanPull() && LeverKey) FSlateApplication::Get().SetKeyboardFocus(LeverKey,EFocusCause::SetDirectly);
}

float USlatroHUDWidget::SeatPhase() const
{
    const UWorld* World=GetWorld();
    if(!World || SeatStart<0.) return 1.f;
    return FMath::Clamp(float((World->GetTimeSeconds()-SeatStart)/.22),0.f,1.f);
}

void USlatroHUDWidget::SeatCartridge(FGuid Id)
{
    const int32 BayIndex=Game->ActiveBag.IndexOfByPredicate([Id](const auto& Item){return Item.InstanceUid==Id;});
    if(BayIndex==INDEX_NONE) return;
    bStash=false;
    Page=Game->BaySlot(BayIndex)/FSlatroBayLayout::PerPage;
    SeatedCartridge=Id;
    SeatStart=GetWorld()->GetTimeSeconds();
    // The ratchet click already follows the machine sound class and mute control.
    FX->Play(Sfx::Nudge,.32f);
}

void USlatroHUDWidget::PullLever()
{
    if(!CanPull()) return;
    if(LeverFocused()) SetKeyboardFocus();
    Game->Spin();
}

float USlatroHUDWidget::LeverPhase() const
{
    // Slate may tick several times for a single world frame during capture or window resizing.
    const UWorld* World=GetWorld();
    if(!World || LeverStartedAt<0.) return 1.f;
    return FMath::Clamp(float((World->GetTimeSeconds()-LeverStartedAt)/LeverDuration),0.f,1.f);
}

FSlateFontInfo USlatroHUDWidget::InterfaceStyle(float Points, bool bBold) const
{
    static const FName RegularName(TEXT("Regular")), BoldName(TEXT("Bold"));
    return FSlateFontInfo(InterfaceFont,Points,bBold?BoldName:RegularName);
}

void USlatroHUDWidget::NativeConstruct()
{
    Super::NativeConstruct();
    FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this,&USlatroHUDWidget::ApplicationActive);
    Game=GetGameInstance()->GetSubsystem<USlatroGameSubsystem>();
    FX=GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>();
    FX->LoadEffects();
    Game->OnScoringStepTriggered.AddUniqueDynamic(this,&USlatroHUDWidget::Scored);
    Game->OnScorePaid.AddUniqueDynamic(this,&USlatroHUDWidget::Paid);
    Game->OnMachineOverload.AddUniqueDynamic(this,&USlatroHUDWidget::Overloaded);
    Game->OnLethalSpinFire.AddUniqueDynamic(this,&USlatroHUDWidget::Fire);
    Game->OnFusion.AddUniqueDynamic(this,&USlatroHUDWidget::Fused);
    Game->OnPhaseChanged.AddUniqueDynamic(this,&USlatroHUDWidget::PhaseChanged);
    const FString Root=FPaths::ProjectContentDir()/TEXT("SLATRO/Fonts");
    auto Family=[&Root](FTypeface& Type,const TCHAR* RegularFile,const TCHAR* BoldFile)
    {
        Type.Fonts.Emplace(FName("Regular"),Root/RegularFile,EFontHinting::Default,EFontLoadingPolicy::LazyLoad);
        Type.Fonts.Emplace(FName("Bold"),Root/BoldFile,EFontHinting::Default,EFontLoadingPolicy::LazyLoad);
    };
    InterfaceFont=MakeShared<FCompositeFont>();
    Family(InterfaceFont->DefaultTypeface,TEXT("Silkscreen-Regular.ttf"),TEXT("Silkscreen-Bold.ttf"));
    FCompositeSubFont& Hangul=InterfaceFont->SubTypefaces.AddDefaulted_GetRef();
    Family(Hangul.Typeface,TEXT("Galmuri11.ttf"),TEXT("Galmuri11-Bold.ttf"));
    Hangul.ScalingFactor=.85f;
    Hangul.CharacterRanges={FInt32Range::Inclusive(0xAC00,0xD7AF),
        FInt32Range::Inclusive(0x1100,0x11FF),FInt32Range::Inclusive(0x3130,0x318F)};
    // The reel editor also needs a right arrow missing from Silkscreen.
    Hangul.CharacterRanges.Add(FInt32Range::Inclusive(0x2192,0x2192));
    bFontProof=Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroFontProof"));
    for (const FString& Id : TArray<FString>{"MI_Felt_Normal","MI_Felt_Boss","MI_Felt_Endless"})
        Themes.Add(LoadObject<UMaterialInterface>(nullptr,*(TEXT("/Game/SLATRO/Materials/")+Id+TEXT(".")+Id)));
    Felt=UMaterialInstanceDynamic::Create(Themes[0],this);
    TitleFelt=UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SLATRO/Materials/M_BalatroFelt.M_BalatroFelt")),this);
    bReducedMotion=Game->Settings->bReduced;
    Mixer=GetGameInstance()->GetSubsystem<USlatroAudioSubsystem>();
    Mixer->Apply(*Game->Settings);
    if(Game->bNoSave && !GIsEditor && FParse::Param(FCommandLine::Get(),TEXT("SlatroBayProof"))) SessionMode="BayProof";
    else if(Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroScoreProof"))) SessionMode="ScoreProof";
    else if(Game->bNoSave && !GIsEditor && FParse::Param(FCommandLine::Get(),TEXT("SlatroLeverProof"))) SessionMode="LeverProof";
    else if(Game->bSessionQA)
    {
        FString Mode;
        FParse::Value(FCommandLine::Get(),TEXT("SessionMode="),Mode);
        SessionMode=*Mode;
    }
#if !UE_BUILD_SHIPPING
    bCheckFlow=Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroFlow"));
    bLayout=Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroLayout"));
#endif
}

void USlatroHUDWidget::ResetSelection()
{
    if (Modal=="keywords") CloseBook();
    Hint={}; Inspected=NAME_None; InspectedCard.Invalidate();
    CancelCardPress();
    Glide={};
    Selected.Invalidate(); Second.Invalidate(); bSwapping=false;
    Modal=StationId=NAME_None; Page=0; StationPlan={};
    MapFocus=INDEX_NONE;
    WildReel=GearSwapFrom=INDEX_NONE;
    DrivePick=NAME_None; DriveOption=0;
}

void USlatroHUDWidget::PhaseChanged(EPlay Phase)
{
    ScorePops.Reset();
    ResetSelection();
    bStash=bEvents=false;
    WildPulseReel=INDEX_NONE;
    if (Phase==EPlay::Spinning)
    {
        // Start once per accepted spin. Latch the rate so a speed change cannot jump the grip.
        LeverStartedAt=GetWorld()->GetTimeSeconds();
        LeverDuration=bReducedMotion?.38f:(Game->Speed>=4.f?.5f:Game->Speed>=2.f?.64f:.84f);
        JokerSoundIndex=0;
        KeyboardReel=2;
        FX->Play(Sfx::LeverPull);
    }
    if (Phase==EPlay::Ready && Game->Boss!=ESlatroBossGimmick::None && Game->Hand.IsNone())
        FX->Play(Sfx::BossIntro);
    if (LastPhase==EPlay::Scoring && (Phase==EPlay::Reward || Phase==EPlay::MapSelect || Phase==EPlay::VictoryEndlessPrompt))
        FX->Play(Sfx::WinBlind);
    if (Phase==EPlay::GameOver) FX->Play(Sfx::Fail);
    LastPhase=Phase;
}

void USlatroHUDWidget::Scored(FScoringStep Step)
{
    ScorePops.Step(*Game,Step,Clock,bReducedMotion);
#if !UE_BUILD_SHIPPING
    if (Step.JokerIndex>=0) ++CheckJokerEvents;
#endif
    if (Step.bBroken) FX->Play(Sfx::GlassShatter);
    else if (Step.JokerIndex>=0) FX->PlayJokerPop(JokerSoundIndex++);
    else if (Step.Reel>=0) FX->PlayChipPop(Step.Reel+1);
    else if (Game->Cursor==1) FX->PlayChipPop(0);
    else FX->PlayMultHit(float(FMath::Min(40.,Step.Mult)));
    Spark=1;
    StartParticles(0);
}
void USlatroHUDWidget::Paid()
{
    ScorePops.Finish(*Game,Clock,bReducedMotion);
}
void USlatroHUDWidget::Overloaded()
{
    ScorePops.Reset();
    OverloadStart=Clock;
    FX->TriggerCameraShake(4);
    FX->Play(Sfx::FusionForge,.33f);
#if !UE_BUILD_SHIPPING
    ++CheckOverloads;
    if (Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroScreens")))
        UE_LOG(LogTemp,Display,TEXT("SLATRO OVERLOAD shown=%d fast=%d count=%d"),CheckJokerEvents,Game->FastJokers,CheckOverloads);
#endif
}

void USlatroHUDWidget::Fire()
{
    Flame=1;
    FX->Play(Sfx::ScoreFire);
    StartParticles(2);
    FX->TriggerCameraShake(6);
}
void USlatroHUDWidget::Fused()
{
    Fusion=1;
    StartParticles(1);
    FX->TriggerCameraShake(5);
    FX->Play(StationId=="fusion_forge"?Sfx::FusionForge:Sfx::DuplicateMerge);
}

void USlatroHUDWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    if (!Game || !FX) return;
    // Slate includes PNG write time in its delta. Match the isolated film's
    // simulation clock so the crank and the drum advance together.
    if (Game->bNoSave && SessionMode=="ScoreProof" && FApp::UseFixedTimeStep()
        && FParse::Param(FCommandLine::Get(),TEXT("CabinetFilm")))
        Delta=float(FApp::GetFixedDeltaTime());
    if (Modal=="keywords") UpdateSearchGeometry(Geometry.GetLocalSize());
    if (Drag.Active() && !DragValid(Geometry)) CancelCardPress();
    if (Drag.bMoving) AdvanceDrag(FPlatformTime::Seconds());
    if(LeverFocused() && !CanPull()) SetKeyboardFocus();
    SyncPanels();
    if(bQuitAfterWrite && !Game->Writing())
    {
        bQuitAfterWrite=false;
        if(Game->bAtMenu || Game->Phase==EPlay::GameOver)
            UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);
    }
    const float Before=Clock;
    Clock+=Delta;
    ScorePops.Expire(Clock);
    if (Drum && !Game->bAtMenu && !Game->IsService() && Game->Phase!=EPlay::MapSelect)
    {
        const float T=LeverPhase();
        float Pull=FMath::SmoothStep(0.f,.34f,T)-FMath::SmoothStep(.51f,bReducedMotion?1.f:.85f,T);
        const float Seat=FMath::SmoothStep(.85f,1.f,T);
        Pull=bReducedMotion?.11f*Pull:Pull+.11f*Seat*(1.f-Seat);
        FSlatroBayLayout Layout{bStash?Game->MaxStashSlots:Game->MaxBagSlots};
        const int32 Start=FMath::Clamp(Page,0,Layout.Pages()-1)*5;
        const int32 Count=FMath::Min(Layout.Capacity-Start,5);
        int32 Mask=0;
        for(int I=0;I<Count;I++)
        {
            const FSlatroCardSlot Address{TrayContainer(),Start+I};
            if (Game->CardOrder(Address)!=INDEX_NONE && !(Drag.bMoving && Drag.From.Container==Address.Container && Drag.From.Index==Address.Index))
                Mask|=1<<I;
        }
        Drum->SetCabinet(Pull,Game->Gears.Installed() || Game->Rule(ESlatroBossGimmick::Clutch),
            Layout.Pitch(),Count,Mask,Game->CanSettle() && !Game->Busy() && !bSettings && Modal.IsNone() && !bSwapping,bReducedMotion);
    }
    if (bFontProof)
    {
        // Same no-save visual check in the editor and the packaged game.
        auto Crossed=[&](float At){return Before<At && Clock>=At;};
        auto Capture=[](const TCHAR* Name)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots")/(FString(Name)+TEXT(".png")),true,false);
        };
        if(Crossed(2)) Capture(TEXT("TypeSample"));
        if(Crossed(3))
        {
            Game->AddCard("neon_overdrive");
            Game->AddCard("compound_wizard");
            Game->AddCard("lemon_battery");
            Game->Records.BestSpinScore=1.23e12;
            Game->Notice.Reset();
        }
        if(Crossed(4)) Capture(TEXT("TypeTable"));
        if(Crossed(5)) Mouse=FVector2f(855,220);
        if(Crossed(6)) Capture(TEXT("TypePart"));
        if(Crossed(7)) { Mouse=FVector2f(-1,-1); Act("help"); }
        if(Crossed(8)) Capture(TEXT("TypeHelp"));
        if(Crossed(9))
        {
            ResetSelection();
            Game->Phase=EPlay::HubShopAndEvents; Game->GenerateHubOffers();
            Game->Offers[0]="stash_hoarder"; Game->Offers[1]="neon_overdrive";
            Game->Offers[2]="compound_wizard"; Game->Offers[3]="curse_eater";
            Game->ChangePhase(EPlay::HubShopAndEvents);
        }
        if(Crossed(10)) Capture(TEXT("TypeShop"));
        if(Crossed(11)) Mouse=FVector2f(1200,578);
        if(Crossed(12)) Capture(TEXT("TypeOffer"));
        if(Clock>=13) Act("exit");
    }
    if (Game->bNoSave && FParse::Param(FCommandLine::Get(),TEXT("SlatroPreview")))
    {
        if (Before<3 && Clock>=3)
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/Windows.png"),true,false);
        if (Before<4 && Clock>=4) { FocusLever(); if(LeverFocused()) PullLever(); }
        if (Before<6 && Clock>=6) Act("settle");
        if (Before<7 && Clock>=7)
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/WindowsScore.png"),true,false);
        if (Clock>=10) Act("exit");
    }
    Shake=bReducedMotion?0.f:FMath::Max(0.f,1.f-float(FPlatformTime::Seconds()-FX->ShakeStart)*5.f)*FX->ShakeAmount;
    Flame=FMath::Max(0.f,Flame-Delta*.68f);
    Fusion=FMath::Max(0.f,Fusion-Delta*1.2f);
    Spark=FMath::Max(0.f,Spark-Delta*3.8f);
    if (Spark<=0 && Fusion<=0 && Flame<=0) StopParticles();
    if (Felt)
    {
        const int Theme=Game->Boss!=ESlatroBossGimmick::None ? 1 : (Game->Ante>=4 ? 2 : 0);
        if (Theme!=CurrentBackground)
        {
            Themes[Theme]->GetVectorParameterValue(FMaterialParameterInfo("ColorA"),TargetA);
            Themes[Theme]->GetVectorParameterValue(FMaterialParameterInfo("ColorB"),TargetB);
            if(CurrentBackground==INDEX_NONE) {CurrentA=TargetA; CurrentB=TargetB;}
            CurrentBackground=Theme;
        }
        const float Alpha=bReducedMotion?1.f:FMath::Min(1.f,Delta*3.5f);
        CurrentA=FMath::Lerp(CurrentA,TargetA,Alpha);
        CurrentB=FMath::Lerp(CurrentB,TargetB,Alpha);
        Felt->SetVectorParameterValue("ColorA",CurrentA);
        Felt->SetVectorParameterValue("ColorB",CurrentB);
        if(!bReducedMotion)
        {
            FlowSeconds=FMath::Fmod(FlowSeconds+double(Delta),FlowPeriod);
            Felt->SetScalarParameterValue("FlowPhase",float(FlowSeconds/FlowPeriod));
            if(TitleFelt && Game->bAtMenu) TitleFelt->SetScalarParameterValue(TEXT("FlowPhase"),float(FlowSeconds/FlowPeriod));
        }
    }
#if !UE_BUILD_SHIPPING
    if(bCheckFlow) CheckMotion();
    if (Game->bNoSave && Clock>NextCheck && FParse::Param(FCommandLine::Get(),TEXT("SlatroScreens")))
    {
        // Dispatch input between frames while the last Slate hit grid is complete.
        NextCheck=Clock+3;
        GetWorld()->GetTimerManager().SetTimerForNextTick(this,&USlatroHUDWidget::CheckPlay);
    }
#endif
    if(SessionMode=="BayProof")
    {
        Mouse=FVector2f(-1,-1);
        const bool Shop=SessionStep==16;
        if(SessionStep==5 || SessionStep==8 || Shop)
        {
            const auto* Hot=Hits.FindByPredicate([&](const FSlatroHit& H){
                return H.Action==(Shop?FName("buy"):FName("card")) && H.Index==(SessionStep==5?1:0);
            });
            if(Hot) Mouse=FVector2f(Hot->Rect.GetCenter());
        }
    }
    if(SessionMode=="MapStart" && (SessionStep==10 || SessionStep==11))
    {
        // Keep the test pointer on the selected shop through the screenshot frame.
        const auto* ShopHit=Hits.FindByPredicate([&](const FSlatroHit& H)
        {
            return H.Action=="node" && Game->Route.Nodes.IsValidIndex(H.Index) &&
                Game->Route.Nodes[H.Index].Type==ESlatroMapNodeType::Shop;
        });
        if(ShopHit)
        {
            const FVector2f Size=Geometry.GetLocalSize();
            const float Zoom=CabinetScale(Size);
            const FVector2f At=FVector2f(Geometry.LocalToAbsolute((Size-FVector2f(1920,1080)*Zoom)*.5f+FVector2f(ShopHit->Rect.GetCenter())*Zoom));
            NativeOnMouseMove(Geometry,FPointerEvent(FSlateApplication::CursorPointerIndex,At,At,TSet<FKey>(),EKeys::Invalid,0,FModifierKeysState()));
        }
    }
    if (ProofHover.IsSet() && (SessionMode=="KeywordsWrite" || SessionMode=="KeywordsRead" || SessionMode=="MapBrief"))
    {
        // Hold a synthetic pointer for the whole dwell, including scaled offscreen frames.
        const FVector2f Size=Geometry.GetLocalSize();
        const float Zoom=CabinetScale(Size);
        const FVector2f At=FVector2f(Geometry.LocalToAbsolute((Size-FVector2f(1920,1080)*Zoom)*.5f+ProofHover.GetValue()*Zoom));
        NativeOnMouseMove(Geometry,FPointerEvent(FSlateApplication::CursorPointerIndex,At,At,TSet<FKey>(),EKeys::Invalid,0,FModifierKeysState()));
    }
    if(SessionMode=="ScoreProof" && SessionStep==22)
    {
        // A headless viewport synthesizes mouse moves between frames. Hold the test pointer over the record.
        const FVector2f Size=Geometry.GetLocalSize();
        const float Zoom=CabinetScale(Size);
        const FVector2f At=FVector2f(Geometry.LocalToAbsolute((Size-FVector2f(1920,1080)*Zoom)*.5f+FVector2f(239,900)*Zoom));
        NativeOnMouseMove(Geometry,FPointerEvent(FSlateApplication::CursorPointerIndex,At,At,TSet<FKey>(),EKeys::Invalid,0,FModifierKeysState()));
    }
    if(!SessionMode.IsNone() && Clock>=SessionNext)
    {
        SessionNext=Clock+3;
        GetWorld()->GetTimerManager().SetTimerForNextTick(this,&USlatroHUDWidget::TestSession);
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

void USlatroHUDWidget::Back()
{
    FX->Play(Sfx::UIClick,.17f);
    if(Game->Busy() || bQuitAfterWrite) return;
    if (Modal=="keywords") CloseBook();
    else if (!Modal.IsNone() || bSwapping) ResetSelection();
    else if(bSettings) bSettings=false;
    else Modal="quit";
}

void USlatroHUDWidget::Act(FName Action,int32 Index)
{
    if (!Game) return;
    if (Drag.Active()) CancelCardPress();
    auto& G=*Game;
    if(G.Busy() || bQuitAfterWrite) return;
    if (Action=="keywords" || Modal=="keywords") { BookAction(Action,Index); return; }
    if (Modal=="facility" && Action!="close")
    {
        auto& P=StationPlan;
        if (Action=="commitstation")
        {
            const int32 Before=G.ActiveBag.Num(), Hole=G.FirstFreeBay();
            if (G.ApplyStation(StationId,P))
            {
                if (G.ActiveBag.Num()>Before) SeatCartridge(G.ActiveBag[Hole].InstanceUid);
                ResetSelection();
                FX->Play(Sfx::Buy);
            }
        }
        else if (Action=="grant") P.Offer=Index;
        else if (Action=="process") P.bModify=Index!=0;
        else if (Action=="sourcecard" || Action=="targetcard")
        {
            const int32 Count=G.ActiveBag.Num()+G.StorageStash.Num();
            if (!Count) return;
            const int32 I=(Index+Count)%Count;
            const auto Key=I<G.ActiveBag.Num()?G.ActiveBag[I].InstanceUid:G.StorageStash[I-G.ActiveBag.Num()].InstanceUid;
            if (Action=="sourcecard") {P.Source=Key;P.Ability=0;}
            else P.Target=Key;
        }
        else if (Action=="circuit") P.Ability=Index;
        else if (Action=="copytab") Page=Index;
        else if (Action=="facilityreel" && G.ReelStrips.IsValidIndex(Index))
        {
            if (StationId=="copy_factory" && Page) {P.Other=Index; P.Destination=-1;}
            else {P.Reel=Index; P.Index=-1; P.Cuts.Reset();}
        }
        else if (Action=="socket")
        {
            if (StationId=="reel_compress")
            {
                if (!P.Cuts.Remove(Index) && P.Cuts.Num()<3) P.Cuts.Add(Index);
            }
            else if (StationId=="copy_factory" && Page) P.Destination=Index;
            else P.Index=Index;
        }
        else if (Action=="undoadd" && !P.Inserts.IsEmpty()) P.Inserts.Pop();
        else if (Action=="material")
        {
            const auto Items=StationId=="special_mod"?TArray<FName>{"foil","mult","glass","gold","poly","holo"}:G.Symbols->GetRowNames();
            if (!Items.IsValidIndex(Index)) return;
            if (StationId=="special_mod") P.Enhancement=Items[Index];
            else if (StationId=="reel_expand") {if (P.Inserts.Num()<3) P.Inserts.Add(Items[Index]);}
            else P.Symbol=Items[Index];
        }
        if (Action!="commitstation") FX->Play(Sfx::UIClick,.16f);
        Hits.Reset();
        return;
    }
    if (Action=="energy")
    {
        if (!Modal.IsNone() || bSwapping || bSettings || G.bAtMenu || !G.EnergyVisible() ||
            (G.Phase!=EPlay::Ready && G.Phase!=EPlay::Nudging)) return;
        ResetSelection();
        Modal="energy";
        Hits.Reset(); FX->Play(Sfx::UIClick,.19f);
        return;
    }
    if (Modal=="energy" && Action!="close")
    {
        if (G.ToggleEnergy(Action)) FX->Play(Sfx::UIClick,.16f);
        Hits.Reset();
        return;
    }
    if (Action=="controls")
    {
        if (!Modal.IsNone() || bSwapping || bSettings || G.bAtMenu || !G.ControlAvailable()) return;
        ResetSelection();
        Modal="controls"; DriveReel=KeyboardReel;
        Hits.Reset(); FX->Play(Sfx::UIClick,.19f);
        return;
    }
    if (Modal=="controls" && Action!="close")
    {
        if (Action=="pickreel" && G.ReelIndices.IsValidIndex(Index))
        {
            DriveReel=Index;
            DrivePick=NAME_None;
        }
        else if (Action=="applydrive")
        {
            if (!DrivePick.IsNone() && G.DriveAction(DrivePick,DriveReel,DriveOption))
            {
                KeyboardReel=DriveReel;
                ResetSelection(); FX->Play(Sfx::DuplicateMerge,.22f);
            }
            else { G.Tell(TEXT("이 릴에는 적용할 수 없습니다")); DrivePick=NAME_None; }
        }
        else if (G.IsDriveId(Action) && G.HasDrive(Action))
        {
            DrivePick=Action;
            DriveOption=Index-1;
        }
        Hits.Reset();
        FX->Play(Sfx::UIClick,.16f);
        return;
    }
    if (Action=="gears")
    {
        if (!Modal.IsNone() || bSwapping || bSettings || G.bAtMenu || !G.Gears.Links.IsValidIndex(Index) ||
            !(G.Phase==EPlay::Ready || G.Phase==EPlay::Nudging || G.AtService(EPlay::Workshop) || G.Phase==EPlay::Event)) return;
        ResetSelection();
        if (G.Phase==EPlay::Event && !G.bLegacyGear)
        {
            Act("station",G.ActiveEventStations.IndexOfByKey("gear_forge"));
            return;
        }
        StationPlan.Link=INDEX_NONE;
        Modal="gears"; GearLink=Index;
        Hits.Reset();
        FX->Play(Sfx::UIClick,.18f);
        return;
    }
    if (Action=="clutch" && (Modal=="gears" || Modal.IsNone()))
    {
        if (G.ToggleClutch(Index)) { FX->Play(Sfx::UIClick,.23f); Hits.Reset(); }
        return;
    }
    if (Modal=="gears" && Action!="close")
    {
        bool Changed=false;
        if (G.Phase==EPlay::Event)
        {
            // Only a link click commits. The pending offer belongs to this modal,
            // including when an older run still has a separate forge.
            if (G.Gears.bClaimed) return;
            if (Action=="pickgear" && G.Gears.Offers.IsValidIndex(Index))
                StationPlan.Offer=Index;
            else if (Action=="gearlink" && G.Gears.Offers.IsValidIndex(StationPlan.Offer) &&
                G.Gears.Links.IsValidIndex(Index))
            {
                auto Pick=StationPlan;
                Pick.Link=Index;
                Changed=G.bLegacyGear?G.ClaimGear(Pick.Offer,Index):G.ApplyStation("gear_forge",Pick);
                if (Changed) StationPlan=Pick;
            }
            else return;
        }
        else if (Action=="gearlink" && G.Gears.Links.IsValidIndex(Index))
        {
            if (GearSwapFrom!=INDEX_NONE) Changed=G.SwapGears(GearSwapFrom,Index);
            GearSwapFrom=INDEX_NONE;
            GearLink=Index;
        }
        else if (Action=="swapgear") GearSwapFrom=GearSwapFrom==INDEX_NONE?GearLink:INDEX_NONE;
        else if (Action=="fitgear" && Index>=0 && Index<=FSlatroGearTrain::Count)
            Changed=G.FitGear(GearLink,ESlatroGear(Index));
        Hits.Reset();
        FX->Play(Changed?Sfx::DuplicateMerge:Sfx::UIClick,.22f);
        return;
    }
    if (Action=="wild")
    {
        if (Modal.IsNone() && !bSettings && !bSwapping && G.CanChooseWild(Index))
        {
            WildReel=KeyboardReel=Index;
            Modal="wild";
            Hits.Reset();
            FX->Play(Sfx::UIClick,.22f);
        }
        return;
    }
    if (Action=="wildpick")
    {
        if (Modal!="wild" || !G.CanChooseWild(WildReel)) return;
        const auto Ids=G.Symbols->GetRowNames();
        if (Index!=INDEX_NONE && !Ids.IsValidIndex(Index)) return;
        if (G.ChooseWild(WildReel,Index==INDEX_NONE?NAME_None:Ids[Index]))
        {
            WildPulseReel=WildReel;
            WildPulseAt=Clock;
            FX->Play(Sfx::DuplicateMerge,.27f);
            Hits.Reset();
            ResetSelection();
        }
        return;
    }
    if (Modal=="wild" && Action!="close") return;
    if(Action=="optionsmenu") { ResetSelection(); Modal="optionsmenu"; FX->Play(Sfx::UIClick,.17f); return; }
    if(Action=="menu")
    {
        bSettings=false; ResetSelection();
        if(G.Phase==EPlay::GameOver || G.bNoSave) G.bAtMenu=true;
        else G.SaveRun(false,true);
        return;
    }
    if(Action=="resume") { if(G.ResumeRun()) { ResetSelection(); FX->Play(Sfx::UIClick,.17f); } return; }
    if(Action=="play") { if(G.bHasSlot) Modal="new"; else G.BeginRun(); return; }
    if(Action=="settings" && (G.bAtMenu || (G.Phase!=EPlay::Scoring && G.Phase!=EPlay::Spinning))) { ResetSelection(); bSettings=true; FX->Play(Sfx::UIClick,.17f); return; }
    if(Action=="done") { bSettings=false; ResetSelection(); return; }
    if(Action=="erase") { Modal="erase";return; }
    if(Action=="eraseyes" && Modal=="erase") { bSettings=false; ResetSelection(); G.DeleteRun(); return; }
    if(Action=="manual") {G.SaveRun(true);return;}
    if(Action=="testaudio") {Mixer->Test();return;}
    if(Action=="crt") {G.Settings->bCRT=!G.Settings->bCRT; G.SaveSettings();return;}
    if(Action=="volume") {ChangeVolume(Index,FMath::RoundToInt((Mouse.X-820.f)/4.6f));return;}
    if(Action=="less" || Action=="more")
    {
        const auto& S=*G.Settings;
        const int Value=Index==0?S.Master:Index==1?S.Machine:S.Scoring;
        ChangeVolume(Index,Value+(Action=="more"?1:-1)); return;
    }
    if (Action=="close" || Action=="speed" || Action=="new" || Action=="hands" || Action=="reels" ||
        Action=="help" || Action=="quit" || Action=="bag" || Action=="stash" || Action=="page" ||
        Action=="shop" || Action=="events" || Action=="cycle" || Action=="reelpick" || Action=="station" ||
        (Action=="card" && !bSwapping) || (Action=="move" && !bStash) || Action=="swap" || Action=="sell")
        FX->Play(Sfx::UIClick,.17f);
    if (Action=="close") { ResetSelection(); return; }
    if (Action=="motion")
    {
        bReducedMotion=!bReducedMotion;
        LeverStartedAt=-1.;
        G.Settings->bReduced=bReducedMotion;
        G.SaveSettings();
        return;
    }
    if (Action=="sound") { FX->ToggleMute(); return; }
    if (Action=="speed") { G.Speed=G.Speed>=4?1:G.Speed*2; G.SaveSettings(); return; }
    if (Action=="stats") {ResetSelection(); Modal="stats"; StatsPage=G.BlindIndex/9; return;}
    if (Action=="statpage") {StatsPage=FMath::Max(0,StatsPage+Index); return;}
    if (Action=="reels")
    {
        ResetSelection(); Modal="reels"; EditIndex=-1; EditType="replace"; EditSymbol=NAME_None;
        return;
    }
    if (Action=="new" || Action=="hands" || Action=="help" || Action=="quit")
    {
        ResetSelection(); Modal=Action; return;
    }
    if (Action=="exit")
    {
        if(!G.bNoSave && (!G.bAtMenu || G.Writing()))
        {
            bQuitAfterWrite=true;
            ResetSelection();
            if(!G.bAtMenu && G.Phase!=EPlay::GameOver) G.SaveRun(false,true);
        }
        else UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);
        return;
    }
    if (Action=="restart") { ResetSelection(); G.BeginRun(); return; }
    if (Action=="next") { G.ContinueRun(); return; }
    if(Action=="details" && !bSettings && Modal.IsNone() && !bSwapping) {Modal="scores";return;}
    if(Action=="settle")
    {
        if(!G.bAtMenu && !bSettings && Modal.IsNone() && !bSwapping && G.CanSettle()) G.Settle();
        return;
    }
    if (Action=="up" || Action=="down") { KeyboardReel=Index; G.NudgeReel(Index,Action=="up"?1:-1); return; }
    if (Action=="ticket") { if (G.UseTicket(Index)) FX->Play(Sfx::CashIn); return; }
    if (!G.CanManage()) return;
    if (Action=="bag" || Action=="stash") { bStash=Action=="stash"; Page=0; return; }
    if (Action=="page") { Page=Index; return; }
    if (Action=="shop" || Action=="events") { bEvents=Action=="events"; return; }
    if (Action=="node") { if (G.EnterNode(Index)) FX->Play(Sfx::UIClick); return; }
    if (Action=="reward" || Action=="skip")
    {
        if (G.ClaimReward(Action=="skip"?INDEX_NONE:Index)) FX->Play(Sfx::Buy);
        return;
    }
    if (Action=="buy")
    {
        const bool Dupe=Index<5 && G.Offers.IsValidIndex(Index) && G.UpgradeLevel(G.Offers[Index])>0;
        const int Before=G.ActiveBag.Num(), Hole=G.FirstFreeBay();
        if (G.Buy(Index))
        {
            FX->Play(Dupe?Sfx::DuplicateMerge:Sfx::Buy);
            if(G.ActiveBag.Num()>Before) SeatCartridge(G.ActiveBag[Hole].InstanceUid);
        }
        return;
    }
    if (Action=="upgrade") { if (G.ComboOffers.IsValidIndex(Index) && G.UpgradeCombo(G.ComboOffers[Index])) FX->Play(Sfx::Buy); return; }
    if (Action=="mod")
    {
        if(G.ModOffers.IsValidIndex(Index))
        {
            FName Type=G.ModOffers[Index];
            if(G.BuyMod(Index))
            {
                FX->Play(Sfx::Buy);
                if(Type=="inject" || Type=="compress" || Type=="diamond_pack")
                {
                    Act("reels");
                    EditType=Type=="compress"?"cut":"add";
                    EditSymbol=Type=="compress"?NAME_None:Type=="inject"?FName("seven"):FName("diamond");
                }
            }
        }
        return;
    }
    if (Action=="pickcell")
    {
        ReelPick=Index%5; EditIndex=Index/5;
        FX->Play(Sfx::UIClick,.2f);
        return;
    }
    if(Action=="editmode")
    {
        const FName Types[]={"replace","add","cut","enhance"};
        if(Index>=0 && Index<4) {EditType=Types[Index]; EditSymbol=NAME_None;}
        return;
    }
    if(Action=="picktype")
    {
        const auto Ids=EditType=="enhance"?TArray<FName>{"foil","mult","glass","gold","poly","holo"}:G.Symbols->GetRowNames();
        if(Ids.IsValidIndex(Index)) EditSymbol=Ids[Index];
        FX->Play(Sfx::UIClick,.2f);
        return;
    }
    if(Action=="applyedit")
    {
        if(G.EditReel(ReelPick,EditIndex,EditType,EditSymbol))
        {
            FX->Play(Sfx::Buy);
            if(EditType=="add") ++EditIndex;
            if(EditType=="cut") EditIndex=-1;
            EditSymbol=NAME_None;
        }
        return;
    }
    if (Action=="station")
    {
        ResetSelection();
        if (!G.AtService(EPlay::Event) || !G.ActiveEventStations.IsValidIndex(Index)) return;
        if (G.Phase==EPlay::Event && G.ActiveEventStations[Index]=="gear_forge")
        {
            StationPlan.Link=INDEX_NONE;
            Modal="gears";
            Hits.Reset();
            return;
        }
        if (G.ResolvedChoices.Contains(G.ActiveEventStations[Index])) return;
        StationId=G.ActiveEventStations[Index];
        Modal=G.Facility(StationId)?"facility":"station";
        if (Modal=="facility") Hits.Reset();
        return;
    }
    if (Action=="card")
    {
        auto& List=bStash?G.StorageStash:G.ActiveBag;
        if (!List.IsValidIndex(Index)) return;
        FGuid Id=List[Index].InstanceUid;
        if (bSwapping)
        {
            const FGuid Incoming=bStash?Id:Selected;
            if(G.SwapCards(Selected,Id)) SeatCartridge(Incoming);
            ResetSelection();
            return;
        }
        if (Modal=="station")
        {
            if (Id==Selected) { Selected=Second; Second.Invalidate(); }
            else if (Id==Second) Second.Invalidate();
            else if (StationId=="fusion_forge" && Selected.IsValid()) Second=Id;
            else Selected=Id;
        }
        else { Selected=Id; Modal="card"; }
        return;
    }
    if (Action=="choice" && Modal=="station")
    {
        const int32 Before=G.ActiveBag.Num(), Hole=G.FirstFreeBay();
        if (G.ChooseEvent(StationId,Index,Selected))
        {
            if (G.ActiveBag.Num()>Before) SeatCartridge(G.ActiveBag[Hole].InstanceUid);
            FX->Play(Index==2?Sfx::UIClick:StationId=="overclock_bench"?Sfx::UpgradeAltar:Sfx::CashIn);
            ResetSelection();
        }
        return;
    }
    auto* Card=G.FindCard(Selected);
    if (!Card) return;
    if (Action=="move")
    {
        if (G.MoveJokerBetweenBagAndStash(Selected))
        {
            if(bStash) SeatCartridge(Selected);
            ResetSelection();
        }
        else { Modal=NAME_None; bSwapping=true; bStash=!bStash; Page=0; }
    }
    if (Action=="swap") { Modal=NAME_None; bSwapping=true; bStash=!bStash; Page=0; }
    if (Action=="order")
    {
        int i=G.ActiveBag.IndexOfByPredicate([&](auto& X){return X.InstanceUid==Selected;});
        if (G.ReorderActiveBag(i,i+Index)) SeatCartridge(Selected);
    }
    if (Action=="merge" && G.MergeIdenticalJokers(G.Match(*Card),Selected)) ResetSelection();
    if (Action=="sell" && !Card->bIsCursed) Modal="sell";
    if (Action=="confirm" && G.Sell(Selected)) { FX->Play(Sfx::CashIn); ResetSelection(); }
    if (Action=="service")
    {
        bool Ok=false;
        if (StationId=="fusion_forge") Ok=G.UseFusionForge(Selected,Second);
        if (StationId=="upgrade_altar") Ok=G.UseUpgradeAltar(Selected);
        if (StationId=="gambler_anvil") Ok=G.UseGamblersAnvil(Selected);
        if (StationId=="dismantle_bench") Ok=G.UseDismantleBench(Selected,Index!=0);
        if (!Ok) return;
        if (StationId=="fusion_forge") SeatCartridge(Selected);
        if (StationId=="upgrade_altar") FX->Play(Sfx::UpgradeAltar);
        if (StationId=="gambler_anvil") FX->Play(G.bLastAnvilCursed?Sfx::GamblersAnvil_Curse:Sfx::GamblersAnvil_Win);
        if (StationId=="dismantle_bench") FX->Play(Sfx::DismantleBench);
        if (StationId!="upgrade_altar") ResetSelection();
    }
}

void USlatroHUDWidget::MoveMouse(const FGeometry& Geo,const FPointerEvent& Event)
{
    const FVector2f Size=Geo.GetLocalSize();
    const float Scale=CabinetScale(Size);
    // Slate also refreshes stationary pointers when the layout changes.
    if (!Event.GetCursorDelta().IsNearlyZero() || Event.GetEffectingButton()==EKeys::LeftMouseButton) MapFocus=INDEX_NONE;
    Mouse=(FVector2f(Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()))-(Size-FVector2f(1920,1080)*Scale)*.5f-FVector2f(FMath::Sin(Clock*175),FMath::Cos(Clock*122))*Shake)/FMath::Max(Scale,.001f);
}
void USlatroHUDWidget::NativeOnMouseLeave(const FPointerEvent& Event)
{
    Super::NativeOnMouseLeave(Event);
    Mouse=FVector2f(-100.f,-100.f);
}

FReply USlatroHUDWidget::NativeOnMouseMove(const FGeometry& Geo,const FPointerEvent& Event)
{
    if (Drag.Active())
    {
        if (Drag.Owns(Event) && Event.IsMouseButtonDown(EKeys::LeftMouseButton)) TrackCard(Geo,Event);
        return FReply::Handled();
    }
    MoveMouse(Geo,Event);
    if(bSettings && Modal.IsNone() && Event.IsMouseButtonDown(EKeys::LeftMouseButton))
        for(const auto& H:Hits) if(H.Action=="volume" && H.Rect.ContainsPoint(Mouse)) { Act("volume",H.Index); break; }
    return FReply::Handled();
}
FReply USlatroHUDWidget::NativeOnMouseButtonDown(const FGeometry& Geo,const FPointerEvent& Event)
{
    if (Drag.Active()) return FReply::Handled();
    MoveMouse(Geo,Event);
    // Only the button that caused this event may activate a cabinet control.
    // In particular, holding left while pressing another button is not a second click.
    if (Event.GetEffectingButton()==EKeys::LeftMouseButton)
    {
        // Another drop may have completed since the last paint. Resolve the
        // current socket from the model instead of using a stale draw index.
        if (CanDragCard())
        {
            const FSlatroBayLayout Layout{Game->CardCapacity(TrayContainer())};
            const int32 SocketIndex=Layout.At(FMath::Clamp(Page,0,Layout.Pages()-1),Mouse);
            if (SocketIndex!=INDEX_NONE)
            {
                const int32 Order=Game->CardOrder({TrayContainer(),SocketIndex});
                if (Order==INDEX_NONE) return FReply::Handled();
                BeginCardPress(Order,Geo,Event);
                return FReply::Handled().SetUserFocus(TakeWidget(),EFocusCause::Mouse).CaptureMouse(TakeWidget());
            }
        }
        for (int i=Hits.Num()-1;i>=0;--i)
            if (Hits[i].Rect.ContainsPoint(Mouse))
            {
                if(Hits[i].Action=="lever") PullLever();
                else Act(Hits[i].Action,Hits[i].Index);
                break;
            }
    }
    FReply Reply=FReply::Handled();
    if (Event.GetEffectingButton()!=EKeys::RightMouseButton)
        Reply.SetUserFocus(TakeWidget(),EFocusCause::Mouse);
    return Reply;
}
FReply USlatroHUDWidget::NativeOnKeyDown(const FGeometry& Geo,const FKeyEvent& Event)
{
    if (Event.IsRepeat() || !Game) return FReply::Handled();
    FKey K=Event.GetKey();
    if (Drag.Active())
    {
        if (K==EKeys::Escape) CancelCardPress(true);
        return FReply::Handled();
    }
    if(Game->Busy() || bQuitAfterWrite) return FReply::Handled();
    if (K==EKeys::Escape) Back();
    else if (!Modal.IsNone() || bSwapping)
    {
        if (K==EKeys::K && (Modal=="card" || Modal=="help")) Act("keywords");
        else if (Modal=="wild")
        {
            const FKey Numbers[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven};
            for (int32 I=0;I<7;++I) if (K==Numbers[I]) Act("wildpick",I);
            if (K==EKeys::BackSpace) Act("wildpick",INDEX_NONE);
        }
        else if (K==EKeys::Enter && Modal=="erase") Act("eraseyes");
        else if (K==EKeys::Enter && Modal=="new") Act("restart");
        else if (K==EKeys::Enter && Modal=="quit") Act("exit");
    }
    else if(bSettings || Game->bAtMenu)
    {
        if(K==EKeys::M) Act("sound");
        else if(K==EKeys::Enter && !bSettings) Act(Game->SavedRun?"resume":"play");
    }
    // Only the focused lever's own OnKeyDown can turn Space into a pull.
    else if(K==EKeys::SpaceBar) return FReply::Handled();
    else if (Game->Phase==EPlay::MapSelect && (K==EKeys::Up || K==EKeys::Down || K==EKeys::Left || K==EKeys::Right))
    {
        const auto& R=Game->Route;
        if (!R.Nodes.IsValidIndex(MapFocus))
        {
            // Begin at an open port, including on old maps with multiple starts.
            for (int32 I=0;I<R.Nodes.Num();++I)
                if (R.CanEnter(I)) {MapFocus=I;break;}
        }
        else
        {
            const int32 Step=K==EKeys::Left?-1:K==EKeys::Right?1:0;
            const int32 Floor=R.Nodes[MapFocus].Floor+Step;
            TArray<int32,TInlineAllocator<3>> Column;
            for (int32 I=0;I<R.Nodes.Num();++I)
                if (R.Nodes[I].Floor==Floor) Column.Add(I);
            if (Step==0)
            {
                const int32 Delta=K==EKeys::Up?-1:1;
                MapFocus=Column[(Column.Find(MapFocus)+Delta+Column.Num())%Column.Num()];
            }
            else if (!Column.IsEmpty())
            {
                MapFocus=Column[0];
                for (int32 I:Column)
                    if (R.CanEnter(I) || R.Path.Contains(I)) {MapFocus=I;break;}
            }
        }
    }
    else if (K==EKeys::K) Act("keywords");
    else if (K==EKeys::P) Act("energy");
    else if (K==EKeys::C) Act("controls");
    else if (K==EKeys::G && (Game->Gears.Installed() || Game->AtService(EPlay::Workshop) ||
        !Game->Gears.Offers.IsEmpty())) Act("gears",FMath::Min(3,KeyboardReel));
    else if (K==EKeys::W) Act("wild",KeyboardReel);
    else if (K==EKeys::L) FocusLever();
    else if (K==EKeys::I && Game->Phase!=EPlay::GameOver && Game->Phase!=EPlay::VictoryEndlessPrompt) Act("details");
    else if (K==EKeys::Enter)
    {
        if (Game->Phase==EPlay::MapSelect && Game->Route.CanEnter(MapFocus)) Act("node",MapFocus);
        else if (Game->Phase==EPlay::GameOver) Act("restart");
        else if (Game->Phase==EPlay::Nudging) Act("settle");
        else if(Game->IsService() || Game->Phase==EPlay::VictoryEndlessPrompt) Act("next");
    }
    else if (K==EKeys::Left) KeyboardReel=(KeyboardReel+4)%5;
    else if (K==EKeys::Right) KeyboardReel=(KeyboardReel+1)%5;
    else if (K==EKeys::Up) Act("up",KeyboardReel);
    else if (K==EKeys::Down) Act("down",KeyboardReel);
    else if (K==EKeys::M) Act("sound");
    else if (K==EKeys::Tab) Act("speed");
    else if (K==EKeys::H) Act("help");
    else return Super::NativeOnKeyDown(Geo,Event);
    return FReply::Handled();
}

#if !UE_BUILD_SHIPPING
void USlatroHUDWidget::CheckMotion()
{
    // Capture real-time frames on each side of the wrap. Exclude capture I/O from timings.
    const double Now=FPlatformTime::Seconds();
    if(Clock>=9 && Clock<14 && LastFrameTime>0)
        FrameSamples.Add(float((Now-LastFrameTime)*1000.));
    LastFrameTime=Now;
    if(Clock<14) return;
    if (!FrameSamples.IsEmpty())
    {
        FrameSamples.Sort();
        double Total=0; for(float Ms:FrameSamples) Total+=Ms;
        const int32 Count=FrameSamples.Num();
        UE_LOG(LogTemp,Display,TEXT("SLATRO TIMING samples=%d mean=%.2fms p50=%.2fms p95=%.2fms fps=%.1f"),
            Count,Total/Count,FrameSamples[Count/2],FrameSamples[Count*95/100],1000*Count/Total);
        FrameSamples.Reset();
    }
    if(Clock<14.2f+.2f*MotionFrame || FScreenshotRequest::IsScreenshotRequested()) return;
    if(MotionFrame==126 || MotionFrame==142) Act("motion");
    if(MotionFrame==152) {Act("exit"); return;}
    const FString File=FString::Printf(TEXT("Screenshots/Flow/Flow%03d.png"),MotionFrame);
    FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/File,true,false);
    UE_LOG(LogTemp,Display,TEXT("SLATRO FLOW n=%d clock=%.4f phase=%.7f reduced=%d"),
           MotionFrame,Clock,FlowSeconds/FlowPeriod,int(bReducedMotion));
    ++MotionFrame;
}

void USlatroHUDWidget::CheckPlay()
{
    NextCheck=Clock+.85f;
    auto& App=FSlateApplication::Get();
    auto Press=[&](FKey Key)
    {
        FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
        App.ProcessKeyDownEvent(Event);
        App.ProcessKeyUpEvent(Event);
    };
    auto Click=[&](FName Name,int Index,bool HoverOnly=false)
    {
        const auto* Match=Hits.FindByPredicate([&](const auto& H){return H.Action==Name && H.Index==Index;});
        if (!Match) {UE_LOG(LogTemp,Error,TEXT("Missing input %s"),*Name.ToString()); return;}
        const auto& Geo=GetCachedGeometry();
        const FVector2f Size=Geo.GetLocalSize();
        const float Scale=CabinetScale(Size);
        const FVector2f Point=FVector2f(Geo.LocalToAbsolute((Size-FVector2f(1920,1080)*Scale)*.5f+FVector2f(Match->Rect.GetCenter())*Scale));
        TSet<FKey> Buttons;
        if(HoverOnly)
        {
            NativeOnMouseMove(Geo,FPointerEvent(FSlateApplication::CursorPointerIndex,Point,Point,Buttons,EKeys::Invalid,0,FModifierKeysState()));
            return;
        }
        Buttons.Add(EKeys::LeftMouseButton);
        auto Window=App.FindWidgetWindow(TakeWidget());
        if (!Window) { UE_LOG(LogTemp,Error,TEXT("Missing game window")); return; }
        auto Items=Window->GetHittestGrid().GetBubblePath(Point,0.f,false,0);
        FWidgetPath Path(Items);
        UE_LOG(LogTemp,Display,TEXT("SLATRO Pointer (%.0f, %.0f) visible %d, window %d, hit path %d"),Point.X,Point.Y,int(GetVisibility()),Window->IsVisible(),Path.Widgets.Num());
        for (int32 i=0;i<Path.Widgets.Num();++i)
            UE_LOG(LogTemp,Display,TEXT("SLATRO Hit %s"),*Path.Widgets[i].Widget->ToString());
        App.RoutePointerDownEvent(Path,FPointerEvent(FSlateApplication::CursorPointerIndex,Point,Point,Buttons,EKeys::LeftMouseButton,0,FModifierKeysState()));
        Buttons.Reset();
        App.RoutePointerUpEvent(Path,FPointerEvent(FSlateApplication::CursorPointerIndex,Point,Point,Buttons,EKeys::LeftMouseButton,0,FModifierKeysState()));
    };
    auto Shot=[&](FString Name)
    {
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots")/(Name+TEXT(".png")),true,false);
        UE_LOG(LogTemp,Display,TEXT("SLATRO SNAP %s | phase %d, gold %d, score %.17g, hits %d"),*Name,int(Game->Phase),Game->Gold,Game->RoundScore,Hits.Num());
    };
    if(FParse::Param(FCommandLine::Get(),TEXT("SlatroHover")))
    {
        NextCheck=Clock+.42f;
        switch(CheckIndex++)
        {
        case 0:
        {
            Game->StartNewRun(); Game->EnterNode(0);
            Game->AddCard("lemon_battery");
            Game->ActiveBag[0].Abilities[0].Level=2;
            Game->AddCard("compound_wizard");
            auto& J=Game->ActiveBag[1];
            J.Abilities[0].StoredMult=1.95;
            J.Abilities.Add(Game->CreateJokerInstance("vampire_reel").Abilities[0]);
            J.Abilities.Last().Level=2;
            J.Abilities.Add(Game->CreateJokerInstance("classic").Abilities[0]);
            Game->StorageStash.Add(Game->CreateJokerInstance("clover_luck"));
            Game->StorageStash.Last().bIsCursed=true;
            break;
        }
        case 1: Click("card",0,true); break;
        case 2: Shot(TEXT("HoverEquipped")); break;
        case 3: Click("card",1,true); break;
        case 4: Shot(TEXT("HoverFused")); break;
        case 5: Click("stash",0); break;
        case 6: Click("card",0,true); break;
        case 7: Shot(TEXT("HoverStash")); break;
        case 8: Click("card",0); break;
        case 9:
            if (Modal!="card") { UE_LOG(LogTemp,Error,TEXT("Part click blocked by hover")); }
            Shot(TEXT("HoverDialog")); break;
        case 10:
            ResetSelection(); Game->Phase=EPlay::HubShopAndEvents; Game->GenerateHubOffers();
            Game->Gold=50;
            Game->Offers[0]="lemon_battery"; Game->Offers[3]="compound_wizard";
            Game->ChangePhase(EPlay::HubShopAndEvents); break;
        case 11: Click("buy",3,true); break;
        case 12: Shot(TEXT("HoverShopNew")); break;
        case 13: Click("buy",0,true); break;
        case 14:
            if(Game->Gold!=50 || Game->UpgradeLevel("lemon_battery")!=2) { UE_LOG(LogTemp,Error,TEXT("Hover changed inventory")); }
            Shot(TEXT("HoverShop")); break;
        case 15: Click("buy",0); break;
        case 16:
            if(Game->UpgradeLevel("lemon_battery")!=3 || !Game->Sold(0)) { UE_LOG(LogTemp,Error,TEXT("Purchase blocked")); }
            Shot(TEXT("HoverSold")); break;
        case 17: Click("card",0,true); break;
        case 18: Shot(TEXT("HoverUpgraded")); break;
        case 19: Click("bag",0,true); break;
        case 20: Shot(TEXT("HoverOff")); break;
        default: Act("exit"); break;
        }
        return;
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("SlatroHardware")))
    {
        NextCheck=Clock+.38f;
        switch(CheckIndex++)
        {
        case 0:
            Game->StartNewRun(); Game->EnterNode(0);
            Game->MaxBagSlots=5;
            Game->AddCard("blueprint");
            Game->AddCard("all_in_jackpot");
            Game->OwnedTickets.Add("golden_lever");
            Game->StartBlind(4);
            Game->Gold=4;
            Game->Records.BestSpinScore=1.23e12;
            Game->Notice.Reset();
            break;
        case 1: Shot(TEXT("HardwareReady")); break;
        case 2: Click("lever",0,true); break;
        case 3: Shot(TEXT("HardwareHover")); break;
        case 4: Click("lever",0); break;
        case 5:
            if(Game->Phase!=EPlay::Spinning) { UE_LOG(LogTemp,Error,TEXT("Hardware spin failed")); }
            Shot(TEXT("HardwarePull")); NextCheck=Clock+1.25f; break;
        case 6: Click("down",1,true); break;
        case 7: Shot(TEXT("HardwareNudge")); break;
        case 8: Click("down",1); break;
        case 9:
            if(Game->NudgesLeft!=3) { UE_LOG(LogTemp,Error,TEXT("Hardware down nudge failed")); }
            Game->StartBlind(4);
            Act("motion");
            break;
        case 10: Press(EKeys::L); Press(EKeys::SpaceBar); break;
        case 11:
            if(!bReducedMotion || Game->Phase!=EPlay::Spinning) { UE_LOG(LogTemp,Error,TEXT("Hardware reduced motion failed")); }
            Shot(TEXT("HardwareReduced")); break;
        default: Act("exit"); break;
        }
        return;
    }
    if(bLayout)
    {
        switch(CheckIndex++)
        {
        case 0: Shot(TEXT("Layout")); break;
        case 1: Act("motion"); break;
        case 2:
            if(!bReducedMotion) { UE_LOG(LogTemp,Error,TEXT("Reduced motion failed")); }
            Act("help"); break;
        case 3: Shot(TEXT("LayoutHelp")); break;
        case 4: Click("close",0); Game->Phase=EPlay::HubShopAndEvents; Game->GenerateHubOffers(); Game->ChangePhase(EPlay::HubShopAndEvents); break;
        case 5: Shot(TEXT("LayoutShop")); break;
        case 6: Click("reels",0); break;
        case 7: Click("pickcell",0); break;
        case 8: Click("picktype",Game->Symbols->GetRowNames().IndexOfByKey(FName("lemon"))); break;
        case 9: Shot(TEXT("LayoutCustom")); break;
        case 10: Click("applyedit",0); break;
        case 11:
            if(Game->Cell(0).SymbolId!="lemon" || Game->Gold!=3) { UE_LOG(LogTemp,Error,TEXT("Resized click failed")); }
            Act("exit"); break;
        }
        return;
    }
    switch(CheckIndex++)
    {
    case 0:
        if (auto Device=GetWorld()->GetAudioDevice()) Device->SetTransientPrimaryVolume(0.f);
        Shot(TEXT("Table")); break;
    case 1: Game->Dice.Initialize(51); Press(EKeys::L); Press(EKeys::SpaceBar); NextCheck=Clock+1.8f; break;
    case 2:
        if (Game->Phase!=EPlay::Nudging) { UE_LOG(LogTemp,Error,TEXT("Focused lever input failed")); }
        Click("up",2);
        if (Game->NudgesLeft!=3) { UE_LOG(LogTemp,Error,TEXT("Nudge click failed")); }
        break;
    case 3: Shot(TEXT("Nudge")); break;
    case 4:
        Press(EKeys::Enter);
        if (Game->Phase!=EPlay::Scoring) { UE_LOG(LogTemp,Error,TEXT("Enter input failed")); }
        break;
    case 5: Shot(TEXT("Scoring")); NextCheck=Clock+2.5f; break;
    case 6:
        if (Game->Phase==EPlay::Ready)
        {
            for(int r=0;r<5;r++) for (auto& C:Game->ReelStrips[r]) C.SymbolId="seven";
            Press(EKeys::L); Press(EKeys::SpaceBar);
            NextCheck=Clock+1.7f;
        }
        break;
    case 7: Act("settle"); NextCheck=Clock+1.78f; break;
    case 8: Shot(TEXT("Jackpot")); NextCheck=Clock+1.2f; break;
    case 9:
        if (Game->Phase!=EPlay::Reward || Game->Gold!=6+Game->Payout) { UE_LOG(LogTemp,Error,TEXT("Hub payout failed")); Act("exit"); return; }
        Game->ClaimReward(0); Game->Phase=EPlay::HubShopAndEvents; Game->GenerateHubOffers(); Shot(TEXT("Shop")); break;
    case 10: Game->Gold=50; Act("buy",0); Act("buy",1); Act("buy",2); Act("buy",3); Act("events"); Game->Notice.Reset(); break;
    case 11: Shot(TEXT("Events")); break;
    case 12: Act("station",0); Act("card",0); break;
    case 13: Shot(TEXT("Station")); break;
    case 14: ResetSelection(); Act("next"); Act("hands"); break;
    case 15: Shot(TEXT("Hands")); break;
    case 16: ResetSelection(); Game->StartNewRun(); Game->EnterNode(0); Act("reels"); break;
    case 17: Shot(TEXT("Reels")); break;
    case 18: ResetSelection(); Game->AddCard("classic"); Game->AddCard("lucky_seven"); Game->AddCard("blueprint"); Game->OwnedTickets.Add("golden_lever"); Game->StartBlind(2); break;
    case 19: Shot(TEXT("Boss")); break;
    case 20: Act("card",0); break;
    case 21: Shot(TEXT("Card")); break;
    case 22: ResetSelection(); Game->StartBlind(9); break;
    case 23: Shot(TEXT("Endless")); break;
    case 24:
    {
        Game->StartNewRun(); Game->EnterNode(0);
        Game->AddCard("lemon_battery");
        Game->AddCard("vampire_reel");
        Game->ActiveBag[1].Abilities.Add(Game->CreateJokerInstance("compound_wizard").Abilities[0]);
        Game->ActiveBag[1].Abilities[0].Level=2;
        Game->AddCard("fusion_reactor");
        Game->AddCard("first_strike");
        Game->ReelStrips[0][0].EnhancementId="foil";
        Game->ReelStrips[3][0].EnhancementId="gold";
        Game->BuildQueue();
        Game->OnStateChanged.Broadcast();
        break;
    }
    case 25: Shot(TEXT("V8Jokers")); break;
    case 26: Act("card",1); break;
    case 27: Shot(TEXT("V8Hybrid")); break;
    case 28:
        ResetSelection(); Game->StartNewRun(); Game->EnterNode(0); Game->Gold=30;
        Game->AddCard("lemon_battery"); Game->Phase=EPlay::HubShopAndEvents; Game->GenerateHubOffers(); Game->ChangePhase(EPlay::HubShopAndEvents);
        Game->ReelStrips[0][0].EnhancementId="foil";
        break;
    case 29: Click("reels",0); break;
    case 30: Click("pickcell",0); break;
    case 31: Click("picktype",Game->Symbols->GetRowNames().IndexOfByKey(FName("lemon"))); break;
    case 32: Shot(TEXT("Customize")); break;
    case 33: Click("applyedit",0); break;
    case 34:
        if(Game->Cell(0).SymbolId!="lemon" || Game->Cell(0).EnhancementId!="foil" || Game->Gold!=27)
        { UE_LOG(LogTemp,Error,TEXT("Custom lemon click failed")); }
        Game->Notice.Reset(); Shot(TEXT("AfterEdit")); break;
    case 35: Click("close",0); break;
    case 36: Act("stats"); break;
    case 37: Shot(TEXT("Stats")); break;
    case 38: ResetSelection(); Game->StartBlind(1); Game->ReelIndices.Init(0,5); Game->ChangePhase(EPlay::Ready); Game->ChangePhase(EPlay::Nudging); Game->ShowPreview(); break;
    case 39: Shot(TEXT("LemonPair")); break;
    case 40: Press(EKeys::Enter); NextCheck=Clock+1.49f; break;
    case 41:
        if (Game->RoundScore!=888 || Game->Display.Chips!=74 || Game->Display.Mult!=12)
        { UE_LOG(LogTemp,Error,TEXT("Lemon pair settlement failed")); }
        Shot(TEXT("LemonScore")); NextCheck=Clock+1.f; break;
    case 42: Click("lever",0); NextCheck=Clock+.38f; break;
    case 43:
        if (Game->Phase!=EPlay::Spinning) { UE_LOG(LogTemp,Error,TEXT("Lever input failed")); }
        Shot(TEXT("Lever")); break;
    case 44:
        ResetSelection();
        Game->StartNewRun(); Game->EnterNode(0);
        Game->MaxBagSlots=6;
        for (int i=0;i<5;++i)
        {
            Game->AddCard("blueprint");
            Game->ActiveBag[i].Abilities[0].Level=2;
            Game->ReelStrips[i][0].SymbolId="lemon";
        }
        Game->AddCard("lemon_battery");
        Game->ShowPreview();
        Game->ChangePhase(EPlay::Nudging);
        Game->Speed=4;
        break;
    case 45: Shot(TEXT("Parts")); break;
    case 46:
        CheckJokerEvents=CheckOverloads=0;
        Game->Settle();
        NextCheck=Clock+.1f;
        break;
    case 47:
        if (!Game->bOverloading && Game->Phase==EPlay::Scoring && Game->RoundScore==0)
        { --CheckIndex; NextCheck=Clock+.04f; break; }
        if (!Game->bOverloading || CheckJokerEvents!=100 || CheckOverloads!=1 || Game->FastJokers!=215)
        { UE_LOG(LogTemp,Error,TEXT("Overload entry failed")); }
        NextCheck=Clock+.24f;
        break;
    case 48: Shot(TEXT("Overload")); NextCheck=Clock+.085f; break;
    case 49:
        if (Game->bOverloading) { --CheckIndex; NextCheck=Clock+.05f; break; }
        if (Game->RoundScore!=380880 || CheckJokerEvents!=100 || CheckOverloads!=1)
        { UE_LOG(LogTemp,Error,TEXT("Overload result failed")); }
        UE_LOG(LogTemp,Display,TEXT("SLATRO OVERLOAD result=%.17g shown=%d transitions=%d"),Game->RoundScore,CheckJokerEvents,CheckOverloads);
        Shot(TEXT("OverloadResult")); break;
    default: Act("exit"); break;
    }
}
#endif


void USlatroHUDWidget::StartParticles(int Index)
{
    if (!Drum || Index<0 || Index>=3) return;
    if (!ParticleView)
    {
        ParticleView=NewObject<USceneCaptureComponent2D>(Drum);
        ParticleView->bCaptureEveryFrame=false;
        ParticleView->bCaptureOnMovement=false;
        ParticleView->ProjectionType=ECameraProjectionMode::Orthographic;
        ParticleView->CaptureSource=ESceneCaptureSource::SCS_SceneColorHDR;
        ParticleView->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        ParticleView->ShowFlags.SetFog(false);
        ParticleView->ShowFlags.SetAtmosphere(false);
        ParticleView->ShowFlags.SetPostProcessing(false);
        ParticleView->ShowFlags.SetLighting(false);
        ParticleView->RegisterComponent();
        auto* Target=NewObject<UTextureRenderTarget2D>(Drum);
        Target->ClearColor=FLinearColor::Black;
        Target->InitCustomFormat(480,480,PF_FloatRGBA,true);
        ParticleView->TextureTarget=Target;
        auto* Overlay=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SLATRO/Materials/M_Overlay.M_Overlay"));
        ParticleImage=UMaterialInstanceDynamic::Create(Overlay,this);
        if (ParticleImage) ParticleImage->SetTextureParameterValue("Particles",Target);
        for (const auto& Name:TArray<FString>{"NS_ChipBurst","NS_FusionSpark","NS_ScoreFire"})
            Systems.Add(LoadObject<UNiagaraSystem>(nullptr,*(TEXT("/Game/SLATRO/VFX/")+Name+TEXT(".")+Name)));
    }
    if (IsValid(Emitter)) Emitter->DestroyComponent();
    const FVector Center(0,0,-5000);
    ParticleView->SetWorldLocationAndRotation(Center+FVector(-800,0,Index==2?100:0),FRotator::ZeroRotator);
    ParticleView->OrthoWidth=Index==2?330:690;
    Emitter=UNiagaraFunctionLibrary::SpawnSystemAtLocation(this,Systems[Index],Center,FRotator::ZeroRotator,FVector::OneVector,false,true,ENCPoolMethod::None,false);
    ParticleView->ClearShowOnlyComponents();
    if (Emitter)
    {
        ParticleView->ShowOnlyComponent(Emitter);
        ParticleView->bCaptureEveryFrame=true;
        ParticleType=Index;
    }
}

void USlatroHUDWidget::StopParticles()
{
    if (!ParticleView || !ParticleView->bCaptureEveryFrame) return;
    ParticleView->bCaptureEveryFrame=false;
    if (IsValid(Emitter)) Emitter->DestroyComponent();
    Emitter=nullptr;
    ParticleType=-1;
}






