#include "SlatroHUDWidget.h"
#include "SlatroRunSaveGame.h"
#include "SlatroAudioSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Widgets/Layout/SSpacer.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetSystemLibrary.h"

TSharedRef<SWidget> USlatroPanelWidget::RebuildWidget()
{
    return SNew(SSpacer);
}

void USlatroPanelWidget::Dispatch(FName Action,int32 Index)
{
    if(Host && IsVisible()) Host->Act(Action,Index);
}

void USlatroHUDWidget::AttachPanels()
{
    if(!Panels.IsEmpty()) return;
    for(const TCHAR* Name:{TEXT("WBP_MainMenu"),TEXT("WBP_SettingsModal"),TEXT("WBP_ReelCustomizer")})
    {
        FString Path=FString(TEXT("/Game/SLATRO/UI/"))+Name+TEXT(".")+Name+TEXT("_C");
        auto* Type=LoadClass<USlatroPanelWidget>(nullptr,*Path);
        if(!Type) {UE_LOG(LogTemp,Error,TEXT("Missing SLATRO panel %s"),Name); continue;}
        auto* Panel=CreateWidget<USlatroPanelWidget>(GetOwningPlayer(),Type);
        Panel->Host=this;
        Panel->PageId=Name;
        Panels.Add(Panel);
        Panel->SetVisibility(ESlateVisibility::Collapsed);
        Panel->AddToViewport(10+Panels.Num());
        UE_LOG(LogTemp,Display,TEXT("SLATRO bound %s"),*Panel->GetClass()->GetName());
    }
    SyncPanels();
}

void USlatroHUDWidget::SyncPanels()
{
    for(const auto& P:Panels)
    {
        if(!P) continue;
        bool Visible=P->PageId=="WBP_MainMenu"?Game->bAtMenu:P->PageId=="WBP_SettingsModal"?bSettings:Modal=="reels";
        const auto Want=Visible?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
        if(P->GetVisibility()!=Want) {P->SetVisibility(Want); Hits.Reset();}
        if(Visible) if(auto Widget=P->GetCachedWidget()) Widget->Invalidate(EInvalidateWidgetReason::Paint);
    }
}

void USlatroHUDWidget::ChangeVolume(int Index,int Value)
{
    auto& S=*Game->Settings;
    int32& Channel=Index==0?S.Master:Index==1?S.Machine:S.Scoring;
    Value=FMath::Clamp(Value,0,100);
    if(Channel==Value) return;
    Channel=Value;
    Mixer->Apply(S);
    Game->SaveSettings();
}
