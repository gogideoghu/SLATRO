#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GameFramework/GameModeBase.h"
#include "ImageUtils.h"
#include "Fonts/CompositeFont.h"
#include "Widgets/Layout/SBorder.h"
#include "Interfaces/IMainFrameModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "PlayInEditorDataTypes.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Styling/AppStyle.h"
#include "Engine/Texture2D.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

namespace SlatroReview
{
const FName TabName(TEXT("SlatroDesignReview"));
const FLinearColor Ink(0.008f,0.014f,0.025f);
const FLinearColor Face(0.022f,0.039f,0.060f);
const FLinearColor Mint(0.15f,0.92f,0.69f);
const FLinearColor Muted(0.48f,0.62f,0.71f);
const FLinearColor Gold(1.f,0.64f,0.18f);

struct FVersion
{
    FString Id, SHA, Title, Description;
    FString Dir, GameHash, EditorHash, PreviewHash;
    TStrongObjectPtr<UTexture2D> Texture;
    FSlateBrush Image;
};

// Check the actual worktree and its built modules again on every open.
// No branch changes, rebuilds or operations on the user's active editor.
bool FileMatches(const FString& File, const FString& Expected)
{
    TArray<uint8> Data;
    return !Expected.IsEmpty() && FFileHelper::LoadFileToArray(Data,*File)
        && FSHA1::HashBuffer(Data.GetData(),Data.Num()).ToString().Equals(Expected,ESearchCase::IgnoreCase);
}

class FReviewModule : public IModuleInterface
{
    TArray<TSharedPtr<FVersion>> Versions;
    FString PluginDir, DataDir, Git, Message, PlayId, Proof;
    FProcHandle Child;
    TArray<TSharedPtr<SButton>> Picks;
    TSharedPtr<SButton> Play;
    TWeakPtr<SDockTab> Panel;
    TStrongObjectPtr<ULevelEditorPlaySettings> PlaySettings;
    FTSTicker::FDelegateHandle TickHandle;
    int32 Current=0, TestIndex=0, Retries=0;
    bool bLoaded=false, bHub=false, bQA=false, bOpened=false, bTestSelected=false, bEnding=false;
    double Started=0, NextAction=0;
    FString ImagePath(const FVersion& V) const { return DataDir/TEXT("Images")/(V.SHA+TEXT(".png")); }

    bool ReadCatalog()
    {
        FString Text;
        TArray<TSharedPtr<FJsonValue>> Rows;
        if (!FFileHelper::LoadFileToString(Text,*(PluginDir/TEXT("Versions.json"))) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Rows)) return false;

        TSharedPtr<FJsonObject> Installation;
        const TArray<TSharedPtr<FJsonValue>>* Targets=nullptr;
        if (!FFileHelper::LoadFileToString(Text,*(DataDir/TEXT("Targets.json"))) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Installation) ||
            !Installation->TryGetStringField(TEXT("git"),Git) ||
            !Installation->TryGetArrayField(TEXT("targets"),Targets)) return false;
        for (auto& Row : Rows)
        {
            auto V=MakeShared<FVersion>();
            auto Obj=Row->AsObject();
            V->Id=Obj->GetStringField(TEXT("id"));
            V->SHA=Obj->GetStringField(TEXT("sha"));
            V->Title=Obj->GetStringField(TEXT("title"));
            V->Description=Obj->GetStringField(TEXT("caption"));
            if (V->SHA.Len()!=40 || V->Id.IsEmpty() || Versions.ContainsByPredicate([&](auto& A){return A->SHA==V->SHA || A->Id==V->Id;})) return false;
            for (auto& Target : *Targets)
            {
                auto T=Target->AsObject();
                if (V->Id==T->GetStringField(TEXT("id")) && V->SHA==T->GetStringField(TEXT("sha")))
                {
                    V->Dir=T->GetStringField(TEXT("dir"));
                    V->GameHash=T->GetStringField(TEXT("game"));
                    V->EditorHash=T->GetStringField(TEXT("editor"));
                    V->PreviewHash=T->GetStringField(TEXT("image"));
                    break;
                }
            }
            if (bHub && FileMatches(ImagePath(*V),V->PreviewHash))
            {
                V->Texture.Reset(FImageUtils::ImportFileAsTexture2D(ImagePath(*V)));
                if (V->Texture.IsValid())
                {
                    V->Image.SetResourceObject(V->Texture.Get());
                    V->Image.DrawAs=ESlateBrushDrawType::Image;
                    V->Image.ImageSize=FVector2D(1280,720);
                }
            }
            Versions.Add(V);
            if (V->Id==TEXT("Upright")) Current=Versions.Num()-1;
        }
        return Versions.Num()>0;
    }

    bool ValidSnapshot(const FVersion& V)
    {
        if (V.Dir.IsEmpty() || V.Dir.Contains(TEXT("\"")) || !FPaths::FileExists(V.Dir/TEXT("SLATRO.uproject")) ||
            !FPaths::FileExists(V.Dir/TEXT(".git")) || FPaths::GetCleanFilename(Git)!=TEXT("git.exe")) return false;
        auto Check=[&](const TCHAR* Args, const FString& Expected)
        {
            int32 Code=-1;
            FString Out,Err;
            const FString Cmd=FString::Printf(TEXT("-C \"%s\" %s"),*V.Dir,Args);
            return FPlatformProcess::ExecProcess(*Git,*Cmd,&Code,&Out,&Err) && Code==0 && Out.TrimStartAndEnd()==Expected;
        };
        return Check(TEXT("rev-parse HEAD"),V.SHA) && Check(TEXT("branch --show-current"),TEXT(""))
            && Check(TEXT("status --porcelain --untracked-files=normal"),TEXT(""))
            && FileMatches(V.Dir/TEXT("Binaries/Win64/UnrealEditor-SLATRO.dll"),V.GameHash)
            && FileMatches(V.Dir/TEXT("Binaries/Win64/UnrealEditor-SlatroEditor.dll"),V.EditorHash);
    }

    FReply Open(bool bQuick)
    {
        if (Child.IsValid() || GEditor->PlayWorld) return FReply::Handled();
        const auto& V=*Versions[Current];
        if (!ValidSnapshot(V))
        {
            Message=TEXT("버전이나 빌드가 달라졌습니다. 검수 폴더를 확인하세요.");
            UE_LOG(LogTemp,Error,TEXT("Review | snapshot mismatch %s"),*V.Id);
            return FReply::Handled();
        }
        const FString Project=V.Dir/TEXT("SLATRO.uproject");
        const FString Module=PluginDir/TEXT("SlatroReview.uplugin");
        const FString Profile=DataDir/TEXT("Profiles")/V.SHA;
        FString Args=FString::Printf(TEXT("\"%s\" /Game/SLATRO/Maps/Arcade -nop4 -NoLiveCoding -DisablePlugins=AndroidFileServer -d3d11 \"-UserDir=%s\" ")
            TEXT("\"-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False\""),*Project,*Profile);
        if (bQuick)
        {
            Args+=FString::Printf(TEXT(" -SlatroTest -PLUGIN=\"%s\" -EnablePlugins=SlatroReview -ReviewPlay=%s"),*Module,*V.SHA);
        }
        if (bQA)
        {
            Args+=FString::Printf(TEXT(" -ReviewAutomation -RenderOffscreen -unattended -nosound -NoSplash -NoCrashDialog -LogCmds=\"LogAutomationTest Log\" \"-ReviewProof=%s\" \"-abslog=%s\""),
                *Proof,*(Proof/(V.Id+TEXT(".log"))));
        }
        const FString Exe=FPaths::ConvertRelativePathToFull(FPaths::EngineDir()/TEXT("Binaries/Win64/UnrealEditor.exe"));
        Child=FPlatformProcess::CreateProc(*Exe,*Args,true,bQA,false,nullptr,0,*V.Dir,nullptr);
        Message=Child.IsValid() ? (V.Title+TEXT(" 실행 중  ·  다른 버전을 보려면 해당 에디터를 닫으세요.")) : TEXT("에디터를 열지 못했습니다.");
        UE_LOG(LogTemp,Display,TEXT("Review | launch %s %s quick=%d started=%d"),*V.Id,*V.SHA,bQuick,Child.IsValid());
        return FReply::Handled();
    }

    TSharedPtr<FCompositeFont> Typeface;
    TSharedRef<STextBlock> Label(const FString& Text, int Size, FLinearColor Color, bool Bold=false)
    {
        return SNew(STextBlock).Text(FText::FromString(Text)).ColorAndOpacity(Color)
            .Font(FSlateFontInfo(Typeface,Size,Bold ? FName("Bold"):FName("Regular")));
    }
    TSharedRef<SBorder> Block(FLinearColor Color, FMargin Margin)
    {
        return SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(Color).Padding(Margin);
    }

    TSharedRef<SDockTab> MakeTab(const FSpawnTabArgs&)
    {
        TSharedRef<SDockTab> Tab=SNew(SDockTab).TabRole(ETabRole::NomadTab);
        Panel=Tab;
        Picks.Reset();
        Typeface=MakeShared<FCompositeFont>();
        const FString Fonts=FPaths::ProjectContentDir()/TEXT("SLATRO/Fonts");
        Typeface->DefaultTypeface.Fonts.Emplace("Regular",Fonts/TEXT("Pretendard-SemiBold.ttf"),EFontHinting::Default,EFontLoadingPolicy::LazyLoad);
        Typeface->DefaultTypeface.Fonts.Emplace("Bold",Fonts/TEXT("Pretendard-ExtraBold.ttf"),EFontHinting::Default,EFontLoadingPolicy::LazyLoad);
        auto Body=Block(Ink,FMargin(22,16));
        TSharedRef<SVerticalBox> List=SNew(SVerticalBox);
        for (int I=0; I<Versions.Num(); ++I)
        {
            auto V=Versions[I];
            TSharedPtr<SButton> Pick;
            List->AddSlot().FillHeight(1).Padding(0,0,0,6)
            [
                SAssignNew(Pick,SButton).ContentPadding(0).ButtonStyle(FAppStyle::Get(),"NoBorder")
                .HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(FText::FromString(V->SHA))
                .OnClicked_Lambda([this,I](){Current=I;return FReply::Handled();})
                [
                    SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).Padding(2)
                    .BorderBackgroundColor_Lambda([this,I](){return FSlateColor(Current==I?Mint:Picks.IsValidIndex(I) && (Picks[I]->IsHovered() || Picks[I]->HasKeyboardFocus())?Muted:Face);})
                    [
                        SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(Face).Padding(FMargin(9,6))
                        [
                            SNew(SHorizontalBox)
                            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [SNew(SBox).WidthOverride(120).HeightOverride(67.5)[SNew(SImage).Image(&V->Image)]]
                            +SHorizontalBox::Slot().Padding(13,0,0,0).VAlign(VAlign_Center)
                            [
                                SNew(SVerticalBox)
                                +SVerticalBox::Slot().AutoHeight()[Label(V->Title,13,FLinearColor::White,true)]
                                +SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)[Label(V->SHA.Left(8),11,Muted)]
                            ]
                        ]
                    ]
                ]
            ];
            Picks.Add(Pick);
        }
        auto Description=Label(TEXT(""),12,Muted);
        Description->SetText(TAttribute<FText>::CreateLambda([this](){return FText::FromString(Versions[Current]->Description);}));
        auto Key=Label(TEXT(""),11,Muted);
        Key->SetText(TAttribute<FText>::CreateLambda([this](){return FText::FromString(TEXT("SHA   ")+Versions[Current]->SHA);}));
        auto Head=Label(TEXT(""),20,FLinearColor::White,true);
        Head->SetText(TAttribute<FText>::CreateLambda([this](){return FText::FromString(Versions[Current]->Title);}));
        auto Status=Label(TEXT(""),11,Gold);
        Status->SetText(TAttribute<FText>::CreateLambda([this](){return FText::FromString(Message);}));
        auto Action=[this](bool Quick)
        {
            auto Cap=Block(Quick?Mint:FLinearColor(.07f,.12f,.16f),FMargin(12,9));
            Cap->SetHAlign(HAlign_Center);
            Cap->SetVAlign(VAlign_Center);
            Cap->SetContent(Label(Quick?TEXT("바로 플레이   PIE"):TEXT("에디터에서 열기"),14,Quick?Ink:FLinearColor::White,true));
            TSharedRef<SButton> Button=SNew(SButton).ContentPadding(1).HAlign(HAlign_Fill).VAlign(VAlign_Fill)
                .IsEnabled_Lambda([this](){return !Child.IsValid() && GEditor && !GEditor->PlayWorld;})
                .OnClicked_Lambda([this,Quick](){return Open(Quick);})
                .ToolTipText(FText::FromString(Quick?TEXT("별도 에디터에서 전투 화면으로 바로 시작합니다. 진행 상황은 저장하지 않습니다."):
                    TEXT("선택한 프로젝트의 Arcade 레벨을 엽니다. Alt+P로 타이틀부터 플레이할 수 있습니다.")))[Cap];
            if (Quick) Play=Button;
            return Button;
        };
        Body->SetContent(
            SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,14)
            [
                SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("SLATRO"),19,Mint,true)]
                +SHorizontalBox::Slot().Padding(13,0,0,0).VAlign(VAlign_Center)[Label(TEXT("디자인 검수"),18,FLinearColor::White,true)]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(TEXT("버전을 선택하세요   ·   한 번에 한 버전만 실행됩니다"),11,Muted)]
            ]
            +SVerticalBox::Slot()
            [
                SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(300)[List]]
                +SHorizontalBox::Slot().Padding(22,0,0,6)
                [
                    SNew(SVerticalBox)
                    +SVerticalBox::Slot().AutoHeight()[Head]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,3,0,10)[Description]
                    +SVerticalBox::Slot().AutoHeight()
                    [SNew(SBox).WidthOverride(640).HeightOverride(360)[SNew(SImage).Image_Lambda([this](){return &Versions[Current]->Image;})]]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,7,0,9)[Key]
                    +SVerticalBox::Slot().FillHeight(1)
                    [
                        SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().Padding(0,0,5,0)[Action(true)]
                        +SHorizontalBox::Slot().Padding(5,0,0,0)[Action(false)]
                    ]
                ]
            ]
            +SVerticalBox::Slot().AutoHeight().Padding(0,7,0,0)[Status]
            +SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
            [Label(TEXT("Tab으로 이동   /   Enter로 선택   ·   바로 플레이는 저장 없이 전투부터 시작합니다.   ·   에디터에서 열고 Alt+P를 누르면 타이틀부터 시작합니다."),11,Muted)]
        );
        Tab->SetContent(SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
            [SNew(SBox).WidthOverride(1006).HeightOverride(640)[Body]]);
        return Tab;
    }

    // Captures are limited to the hub's own tab or the running PIE viewport.
    bool Capture(const TSharedRef<SWidget>& Widget,const FString& Name)
    {
        NextAction=FPlatformTime::Seconds()+.5;
        ++Retries;
        TArray<FColor> Pixels;
        FIntVector Size(0,0,0);
        if (!FSlateApplication::Get().TakeScreenshot(Widget,Pixels,Size) ||
            Size.X<500 || Size.Y<300 || Pixels.Num()!=Size.X*Size.Y)
        {
            UE_LOG(LogTemp,Warning,TEXT("Review | waiting for %s %dx%d pixels=%d"),*Name,Size.X,Size.Y,Pixels.Num());
            return false;
        }
        int32 Dark=0, Light=0;
        for (FColor& P:Pixels)
        {
            P.A=255;
            Dark+=P.G<60;
            Light+=P.G>160;
        }
        if (Dark<1000 || Light<300)
        {
            UE_LOG(LogTemp,Warning,TEXT("Review | blank frame %s dark=%d light=%d"),*Name,Dark,Light);
            return false;
        }
        Retries=0;
        TArray64<uint8> Bytes;
        FImageUtils::PNGCompressImageArray(Size.X,Size.Y,Pixels,Bytes);
        UE_LOG(LogTemp,Display,TEXT("Review | captured %s %dx%d"),*Name,Size.X,Size.Y);
        return FFileHelper::SaveArrayToFile(Bytes,*(Proof/(Name+TEXT(".png"))));
    }

    bool FinishTest(bool OK,const FString& Reason)
    {
        UE_LOG(LogTemp,Display,TEXT("Review | %s %s"),OK?TEXT("PASS"):TEXT("FAIL"),*Reason);
        if (bQA)
        {
            const FString Name= bHub ? TEXT("Hub") : PlayId;
            FFileHelper::SaveStringToFile(Reason,*(Proof/(Name+(OK?TEXT(".pass"):TEXT(".fail")))));
            IMainFrameModule::Get().RequestCloseEditor();
        }
        return false;
    }

    bool TickPlayer(double Now)
    {
        const auto* Found=Versions.FindByPredicate([&](const auto& V){return V->SHA==PlayId;});
        if (!Found) return FinishTest(false,TEXT("Unknown revision"));
        const FVersion& V=**Found;
        if (bEnding)
        {
            if (!GEditor->PlayWorld) return FinishTest(true,V.Id+TEXT(" ")+PlayId);
            return true;
        }
        if (!bOpened)
        {
            UWorld* Level=GEditor->GetEditorWorldContext().World();
            if (!Level || !Level->GetMapName().EndsWith(TEXT("Arcade"))) return true;
            if (!FPaths::IsSamePath(FPaths::GetProjectFilePath(),V.Dir/TEXT("SLATRO.uproject")) ||
                !ValidSnapshot(V) || GEditor->PlayWorld) return FinishTest(false,TEXT("Snapshot changed"));
            bOpened=true;
            PlaySettings.Reset(DuplicateObject<ULevelEditorPlaySettings>(GetDefault<ULevelEditorPlaySettings>(),GetTransientPackage()));
            PlaySettings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
            PlaySettings->SetRunUnderOneProcess(true);
            PlaySettings->SetPlayNumberOfClients(1);
            PlaySettings->NewWindowWidth=1280;
            PlaySettings->NewWindowHeight=720;
            PlaySettings->CenterNewWindow=true;
            FRequestPlaySessionParams Request;
            Request.EditorPlaySettings=PlaySettings.Get();
            Request.bAllowOnlineSubsystem=false;
            GEditor->RequestPlaySession(Request);
            UE_LOG(LogTemp,Display,TEXT("Review | request PIE %s %s %s Saved=%s"),*V.Id,*PlayId,*FPaths::GetProjectFilePath(),*FPaths::ProjectSavedDir());
            if (!bQA) return false;
            NextAction=Now+2;
            return true;
        }
        UWorld* World=GEditor->PlayWorld;
        if (!World || World->WorldType!=EWorldType::PIE || !World->GetGameViewport() || !World->GetAuthGameMode() ||
            World->GetTimeSeconds()<2.f || !World->GetMapName().EndsWith(TEXT("Arcade"))) return true;
        const FString Mode=World->GetAuthGameMode()->GetClass()->GetName();
        if (!Mode.Contains(TEXT("SlatroGameMode"))) return FinishTest(false,TEXT("Unexpected game mode ")+Mode);
        auto View=World->GetGameViewport()->GetGameViewportWidget();
        if (!View || !Capture(View.ToSharedRef(),V.Id+TEXT("-PIE"))) return true;
        UE_LOG(LogTemp,Display,TEXT("Review | PIE %s %s %s"),*World->GetMapName(),*Mode,*PlayId);
        GEditor->RequestEndPlayMap();
        bEnding=true;
        return true;
    }

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();

        if (!GEditor || !FSlateApplication::IsInitialized() || Now<NextAction) return true;
        auto* Main=FModuleManager::GetModulePtr<IMainFrameModule>("MainFrame");
        if (!Main || !Main->IsWindowInitialized()) return true;
        if (bQA && Retries>=12) return FinishTest(false,TEXT("Viewport was not ready"));
        if (bQA && Now-Started>180.) return FinishTest(false,TEXT("Timed out"));
        if (!bLoaded) return FinishTest(false,TEXT("Missing installation"));
        if (!bHub) return TickPlayer(Now);
        if (!bOpened)
        {
            FGlobalTabmanager::Get()->TryInvokeTab(TabName);
            bOpened=true;
            NextAction=Now+1;
            return true;
        }
        if (Child.IsValid())
        {
            if (FPlatformProcess::IsProcRunning(Child)) return true;
            int32 ExitCode=-1;
            FPlatformProcess::GetProcReturnCode(Child,&ExitCode);
            FPlatformProcess::CloseProc(Child);
            Child.Reset();
            Message=ExitCode==0?TEXT("에디터가 닫혔습니다. 다음 버전을 선택하세요."):TEXT("실행에 문제가 생겼습니다. 에디터 로그를 확인하세요.");
            if (bQA)
            {
                const auto& V=*Versions[TestIndex];
                UE_LOG(LogTemp,Display,TEXT("Review | child %s exit %d"),*V.Id,ExitCode);
                if (ExitCode!=0 || !FPaths::FileExists(Proof/(V.SHA+TEXT(".pass"))) ||
                    !FPaths::FileExists(Proof/(V.Id+TEXT("-PIE.png")))) return FinishTest(false,V.Id);
                ++TestIndex;
                bTestSelected=false;
                Started=Now;
                NextAction=Now+.5;
            }
            return true;
        }
        if (!bQA) return true;
        if (TestIndex>=Versions.Num()) return FinishTest(true,TEXT("All versions opened and played"));
        if (Picks.Num()!=Versions.Num() || !Panel.IsValid()) return true;
        if (!bTestSelected)
        {
            Picks[TestIndex]->SimulateClick();
            bTestSelected=true;
            NextAction=Now+.75;
            return true;
        }
        if (Current!=TestIndex || !Versions[Current]->Texture.IsValid()) return FinishTest(false,TEXT("Selection or preview failure"));
        if (!Capture(Panel.Pin()->GetContent(),Versions[Current]->Id+TEXT("-Hub"))) return true;
        Play->SimulateClick();
        if (!Child.IsValid()) return FinishTest(false,TEXT("Launch failed"));
        return true;
    }

public:
    virtual void StartupModule() override
    {
        if (!GIsEditor || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;
        PluginDir=FPaths::ConvertRelativePathToFull(IPluginManager::Get().FindPlugin(TEXT("SlatroReview"))->GetBaseDir());
        DataDir=FPaths::ConvertRelativePathToFull(PluginDir/TEXT("../../Builds/ReviewData"));
        bHub=!FParse::Value(FCommandLine::Get(),TEXT("ReviewPlay="),PlayId);
        bQA=FParse::Param(FCommandLine::Get(),TEXT("ReviewAutomation")) && FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen")) && FApp::IsUnattended();
        if (bQA)
        {
            if (bHub) Proof=DataDir/TEXT("Proof")/FGuid::NewGuid().ToString();
            else if (!FParse::Value(FCommandLine::Get(),TEXT("ReviewProof="),Proof) ||
                !FPaths::IsUnderDirectory(Proof,DataDir/TEXT("Proof"))) return;
            IFileManager::Get().MakeDirectory(*Proof,true);
            UE_LOG(LogTemp,Display,TEXT("Review | proof %s"),*Proof);
        }
        bLoaded=ReadCatalog();
        if (!bLoaded)
        {
            UE_LOG(LogTemp,Warning,TEXT("Review | run Scripts/Prepare-Review.ps1 to set up the design snapshots."));
            if (bQA) TickHandle=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this,&FReviewModule::Tick),.5f);
            return;
        }
        Started=FPlatformTime::Seconds();
        NextAction=Started+2.;
        if (bHub)
        {
            FTabManager::RegisterDefaultTabWindowSize(TabName,FVector2D(1030,695));
            FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName,FOnSpawnTab::CreateRaw(this,&FReviewModule::MakeTab))
                .SetDisplayName(FText::FromString(TEXT("SLATRO 디자인 검수")))
                .SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
            bOpened=!FParse::Param(FCommandLine::Get(),TEXT("SlatroReviewHub"));
            Message=TEXT("검수용 저장은 기존 플레이 기록과 분리됩니다.");
        }
        TickHandle=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this,&FReviewModule::Tick),.1f);
    }

    virtual void ShutdownModule() override
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
        if (bHub && bLoaded && FSlateApplication::IsInitialized())
        {
            if (auto Tab=Panel.Pin()) Tab->RequestCloseTab();
            FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
            FTabManager::UnregisterDefaultTabWindowSize(TabName);
        }
        if (Child.IsValid()) FPlatformProcess::CloseProc(Child);
        PlaySettings.Reset();
        Versions.Reset();
    }
};
}
IMPLEMENT_MODULE(SlatroReview::FReviewModule,SlatroReview)
