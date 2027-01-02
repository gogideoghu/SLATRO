#include "SlatroBakeCommandlet.h"
#include "SlatroDataTypes.h"
#include "SlatroAudioFXSubsystem.h"
#include "EditorFramework/AssetImportData.h"
#include "Audio.h"
#include "Sound/SoundWave.h"
#include "Memory/SharedBuffer.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionVertexColor.h"

void BakeSlatroBench(UMaterial* Finish);
void BakeSlatroFascia(UMaterial* Finish);
void BakeSlatroCabinet(UMaterial* Finish);
void BakeSlatroLever(UMaterial* Finish);
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTime.h"
#include "UObject/SavePackage.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"

USlatroBakeCommandlet::USlatroBakeCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
}

namespace SlatroBake
{
    using Edit = UMaterialEditingLibrary;

    template<typename T> T* Asset(const FString& Folder, const FString& Name)
    {
        auto* P = CreatePackage(*(TEXT("/Game/SLATRO/") + Folder / Name));
        P->FullyLoad();
        T* Obj = NewObject<T>(P, FName(*Name), RF_Public|RF_Standalone|RF_Transactional);
        FAssetRegistryModule::AssetCreated(Obj);
        return Obj;
    }

    void Save(UObject* Obj)
    {
        UPackage* P = Obj->GetOutermost();
        P->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        const FString File = FPackageName::LongPackageNameToFilename(P->GetName(), FPackageName::GetAssetPackageExtension());
        if (!UPackage::SavePackage(P, Obj, *File, Args))
            UE_LOG(LogTemp, Error, TEXT("Failed to write %s"), *File);
    }

    FString Read(const FString& File)
    {
        FString Result;
        if (!FFileHelper::LoadFileToString(Result, *(FPaths::ProjectDir()/TEXT("Art")/File)))
            UE_LOG(LogTemp, Error, TEXT("Cannot load %s"), *File);
        return Result;
    }

    template<class T> T* Media(const FString& Folder,const FString& Name);

    void Table(const FString& Name, UScriptStruct* Row)
    {
        UDataTable* T = Media<UDataTable>(TEXT("Data"), TEXT("DT_")+Name);
        if (!T) return;
        if (T->RowStruct) T->EmptyTable();
        T->RowStruct = Row;
        for (const FString& Issue : T->CreateTableFromCSVString(Read(TEXT("Data/DT_")+Name+TEXT(".csv"))))
            UE_LOG(LogTemp, Error, TEXT("%s: %s"), *Name, *Issue);
        if (Row==FSlatroJokerRow::StaticStruct())
        {
            for (FName Id:T->GetRowNames())
            {
                auto& Item=*T->FindRow<FSlatroJokerRow>(Id,TEXT("Cartridge bounds"));
                const FString Path=FPaths::ProjectDir()/TEXT("Art/Textures")/(Item.TextureName+TEXT(".png"));
                FImage Pixels;
                if (!FImageUtils::LoadImage(*Path,Pixels) || Pixels.SizeX!=512 || Pixels.SizeY!=512)
                {
                    UE_LOG(LogTemp,Error,TEXT("Missing 512px cartridge source %s"),*Path);
                    return;
                }
                int32 Left=512,Top=512,Right=0,Bottom=0;
                for (int32 Y=0;Y<512;++Y) for (int32 X=0;X<512;++X)
                {
                    if (Pixels.GetOnePixelLinear(X,Y).A<=0.f) continue;
                    Left=FMath::Min(X,Left); Right=FMath::Max(X+1,Right);
                    Top=FMath::Min(Y,Top); Bottom=FMath::Max(Y+1,Bottom);
                }
                if (Right<=Left || Bottom<=Top)
                {
                    UE_LOG(LogTemp,Error,TEXT("Empty cartridge source %s"),*Path);
                    return;
                }
                Item.IconBounds=FVector4(Left,Top,Right,Bottom);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("%s: %d rows"), *Name, T->GetRowNames().Num());
        Save(T);
    }

    template<class T> T* Media(const FString& Folder,const FString& Name)
    {
        const FString Path=TEXT("/Game/SLATRO/")+Folder+TEXT("/")+Name;
        if (!FPackageName::DoesPackageExist(Path)) return Asset<T>(Folder,Name);
        T* Existing=LoadObject<T>(nullptr,*(Path+TEXT(".")+Name));
        if (!Existing) UE_LOG(LogTemp,Error,TEXT("Cannot update %s"),*Path);
        return Existing;
    }

    UTexture2D* ImportImage(const FString& Path,const FString& Name,int32 Width,int32 Height)
    {
        FImage Image;
        if (!FImageUtils::LoadImage(*Path,Image) || Image.SizeX!=Width || Image.SizeY!=Height)
        {
            UE_LOG(LogTemp,Error,TEXT("Expected %dx%d image: %s"),Width,Height,*Path);
            return nullptr;
        }
        UTexture2D* T=Media<UTexture2D>(TEXT("Textures"),Name);
        if (!T) return nullptr;
        T->PreEditChange(nullptr);
        T->Source.Init(FImageView(Image));
        T->CompressionSettings=TC_EditorIcon;
        T->MipGenSettings=TMGS_NoMipmaps;
        T->LODGroup=TEXTUREGROUP_UI;
        if (Width==512 || Width==1536 || Name==TEXT("T_Cabinet"))
            T->Filter=Name.StartsWith(TEXT("T_Sym_"))?TF_Nearest:TF_Bilinear;
        T->SRGB=true;
        T->NeverStream=true;
        T->AddressX=T->AddressY=TA_Clamp;
        if (!T->AssetImportData) T->AssetImportData=NewObject<UAssetImportData>(T);
        T->AssetImportData->Update(Path);
        T->PostEditChange();
        Save(T);
        return T;
    }

    UTexture2D* Cabinet()
    {
        return ImportImage(FPaths::ProjectDir()/TEXT("Art/Cabinet.png"),TEXT("T_Cabinet"),1920,1080);
    }

    UTexture2D* Textures(bool IconsOnly=false)
    {
        const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Art"));
        UTexture2D* Default=nullptr;
        for (bool Background : {false,true})
        {
            if (IconsOnly && Background) continue;
            const FString Path=Root/(Background?TEXT("Backgrounds"):TEXT("Textures"));
            TArray<FString> Files;
            IFileManager::Get().FindFiles(Files,*(Path/TEXT("*.png")),true,false);
            for (const auto& File:Files)
            {
                const FString Name=FPaths::GetBaseFilename(File);
                auto* T=ImportImage(Path/File,Name,Background?1920:512,Background?1080:512);
                if (!T) return nullptr;
                if (Name==TEXT("T_Sym_cherry")) Default=T;
            }
            UE_LOG(LogTemp,Display,TEXT("SLATRO imported %d images from %s"),Files.Num(),*Path);
        }
        if (!Cabinet() || !ImportImage(Root/TEXT("SpriteAtlas.png"),TEXT("T_SLATRO_SpriteAtlas_6x6"),1536,1536) ||
            !ImportImage(Root/TEXT("PanelAtlas.png"),TEXT("T_SLATRO_PanelAtlas_6x6"),1536,1536)) return nullptr;
        return Default;
    }

    void SoundEffects()
    {
        const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Art/Audio"));
        int32 Imported=0;
        for (int32 i=0;i<int32(ESlatroSfx::Count);i++)
        {
            const FString Name=USlatroAudioFXSubsystem::EffectName(ESlatroSfx(i));
            const FString Path=Root/(Name+TEXT(".wav"));
            TArray<uint8> File;
            FWaveModInfo Info;
            if (!FFileHelper::LoadFileToArray(File,*Path) || !Info.ReadWaveInfo(File.GetData(),File.Num())
                || *Info.pFormatTag!=1 || *Info.pSamplesPerSec!=44100 || *Info.pChannels!=1
                || *Info.pBitsPerSample!=16 || !Info.SampleDataSize || (Info.SampleDataSize%2))
            {
                UE_LOG(LogTemp,Error,TEXT("Expected mono 44.1kHz PCM16: %s"),*Path);
                continue;
            }
            auto* Wave=Media<USoundWave>(TEXT("Audio/SFX"),Name);
            if (!Wave) continue;
            Wave->PreEditChange(nullptr);
            Wave->RawData.UpdatePayload(FSharedBuffer::Clone(File.GetData(),File.Num()));
            Wave->SetImportedSampleRate(*Info.pSamplesPerSec);
            Wave->SetSampleRate(*Info.pSamplesPerSec);
            Wave->NumChannels=1;
            Wave->TotalSamples=Info.SampleDataSize/sizeof(int16);
            Wave->Duration=float(Wave->TotalSamples)/float(*Info.pSamplesPerSec);
            Wave->SoundGroup=SOUNDGROUP_UI;
            Wave->bLooping=false;
            Wave->SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM);
            if (Wave->AssetImportData) Wave->AssetImportData->Update(Path);
            Wave->InvalidateCompressedData();
            Wave->PostEditChange();
            Save(Wave);
            ++Imported;
        }
        UE_LOG(LogTemp,Display,TEXT("SLATRO imported %d sound effects"),Imported);
    }

    template<typename T> T* Node(UMaterial* M, int32 X, int32 Y)
    {
        return CastChecked<T>(Edit::CreateMaterialExpression(M, T::StaticClass(), X, Y));
    }

    void Plug(UMaterialExpressionCustom* Code, FName Pin, UMaterialExpression* Expression)
    {
        auto& P = Code->Inputs.AddDefaulted_GetRef();
        P.InputName = Pin;
        P.Input.Connect(0, Expression);
    }

    void Color(UMaterial* M, UMaterialExpressionCustom* Code, FName Pin, FLinearColor Value, int32 Y)
    {
        auto* Expr = Node<UMaterialExpressionVectorParameter>(M, -810, Y);
        Expr->ParameterName = Pin;
        Expr->DefaultValue = Value;
        Plug(Code, Pin, Expr);
    }

    void Material(bool bFelt, UTexture2D* Texture, bool Paper=false, bool Lit=false)
    {
        auto* M = Asset<UMaterial>(TEXT("Materials"), bFelt ? TEXT("M_SlatroFelt") : Lit ? TEXT("M_Backlight") : Paper ? TEXT("M_DrumPaper") : TEXT("M_ReelFace"));
        M->PreEditChange(nullptr);
        M->MaterialDomain = bFelt ? MD_UI : MD_Surface;
        M->SetShadingModel(MSM_Unlit);
        auto* Code = Node<UMaterialExpressionCustom>(M, -385, 0);
        Code->Inputs.Reset();
        Code->Code = Read(bFelt ? TEXT("Felt.hlsl") : Lit ? TEXT("Backlight.hlsl") : Paper ? TEXT("DrumPaper.hlsl") : TEXT("Face.hlsl"));
        Code->OutputType = CMOT_Float3;
        Plug(Code, TEXT("UV"), Node<UMaterialExpressionTextureCoordinate>(M, -810, -340));
        if (bFelt)
        {
            // Phase advances in the HUD, independently of game speed.
            Color(M, Code, TEXT("ColorA"), FLinearColor(.004f,.026f,.035f), 0);
            Color(M, Code, TEXT("ColorB"), FLinearColor(.014f,.108f,.105f), 220);
            Color(M, Code, TEXT("ColorC"), FLinearColor(.0015f,.014f,.016f), 440);
            auto* Rate = Node<UMaterialExpressionScalarParameter>(M, -810, 660);
            Rate->ParameterName = TEXT("FlowPhase");
            Rate->DefaultValue = 0.f;
            Plug(Code, TEXT("FlowPhase"), Rate);
        }
        else
        {
            auto* Pic = Node<UMaterialExpressionTextureObjectParameter>(M, -810, -120);
            Pic->Texture = Texture;
            Pic->ParameterName = TEXT("Icon");
            Pic->SamplerType = SAMPLERTYPE_Color;
            Plug(Code, TEXT("Icon"), Pic);
            Color(M, Code, TEXT("Rim"), FLinearColor(0,0,0), 180);
        }
        Code->PostEditChange();
        if (!Edit::ConnectMaterialProperty(Code, TEXT(""), MP_EmissiveColor))
            UE_LOG(LogTemp, Error, TEXT("Cannot connect %s"), *M->GetName());
        M->PostEditChange();
        Save(M);
        if (!bFelt) return;
        const TCHAR* Names[] = {TEXT("MI_Felt_Normal"),TEXT("MI_Felt_Boss"),TEXT("MI_Felt_Endless")};
        FLinearColor Dark[] = {{.004f,.026f,.035f},{.034f,.009f,.017f},{.014f,.009f,.036f}};
        FLinearColor Light[] = {{.014f,.108f,.105f},{.133f,.031f,.036f},{.067f,.039f,.133f}};
        for (int i=0; i<3; ++i)
        {
            auto* MI = Asset<UMaterialInstanceConstant>(TEXT("Materials"), Names[i]);
            Edit::SetMaterialInstanceParent(MI,M);
            Edit::SetMaterialInstanceVectorParameterValue(MI,TEXT("ColorA"),Dark[i]);
            Edit::SetMaterialInstanceVectorParameterValue(MI,TEXT("ColorB"),Light[i]);
            Edit::SetMaterialInstanceScalarParameterValue(MI,TEXT("FlowPhase"),0.f);
            MI->PostEditChange();
            Save(MI);
        }
    }
}

int32 USlatroBakeCommandlet::Main(const FString& Params)
{
    using namespace SlatroBake;
    if (FParse::Param(*Params,TEXT("Lever3D")))
    {
        auto* Finish=LoadObject<UMaterial>(nullptr,TEXT("/Game/SLATRO/Cabinet/M_Enamel.M_Enamel"));
        if (!Finish) return 1;
        BakeSlatroLever(Finish);
        return 0;
    }
    const bool Bench=FParse::Param(*Params,TEXT("Vault3D"));
    if (Bench && FParse::Param(*Params,TEXT("FasciaOnly")))
    {
        auto* Finish=LoadObject<UMaterial>(nullptr,TEXT("/Game/SLATRO/Cabinet/M_Bench.M_Bench"));
        if (!Finish) return 1;
        BakeSlatroFascia(Finish);
        return 0;
    }
    if (Bench || FParse::Param(*Params,TEXT("Cabinet3D")))
    {
        auto* Cherry=LoadObject<UTexture2D>(nullptr,TEXT("/Game/SLATRO/Textures/T_Sym_cherry.T_Sym_cherry"));
        if (!Cherry) return 1;
        Material(false,Cherry,true,Bench);
        auto* M=Asset<UMaterial>(TEXT("Cabinet"),Bench?TEXT("M_Bench"):TEXT("M_Enamel"));
        M->PreEditChange(nullptr);
        M->SetShadingModel(MSM_Unlit);
        M->TwoSided=true;
        auto* Code=Node<UMaterialExpressionCustom>(M,-300,0);
        Code->Inputs.Reset();
        Code->Code=Read(Bench?TEXT("Bench.hlsl"):TEXT("Enamel.hlsl"));
        if (Bench) Color(M,Code,"Tint",FLinearColor::White,440);
        Code->OutputType=CMOT_Float3;
        Plug(Code,"Pigment",Node<UMaterialExpressionVertexColor>(M,-650,0));
        Plug(Code,"UV",Node<UMaterialExpressionTextureCoordinate>(M,-650,220));
        Code->PostEditChange();
        if (!Edit::ConnectMaterialProperty(Code,TEXT(""),MP_EmissiveColor)) return 1;
        M->PostEditChange();
        Save(M);
        if (Bench) BakeSlatroBench(M);
        else BakeSlatroCabinet(M);
        return 0;
    }
    if (FParse::Param(*Params,TEXT("Cabinet"))) return Cabinet()?0:1;
    if (FParse::Param(*Params,TEXT("Artwork")))
    {
        if (!Textures(true)) return 1;
        Table(TEXT("Jokers"),FSlatroJokerRow::StaticStruct());
        Table(TEXT("EventStations"),FSlatroEventStationRow::StaticStruct());
        return 0;
    }
    if (FParse::Param(*Params,TEXT("Keywords")))
    {
        Table(TEXT("Keywords"),FSlatroKeywordRow::StaticStruct());
        Table(TEXT("KeywordLinks"),FSlatroKeywordLinkRow::StaticStruct());
        return 0;
    }
    const bool Bosses=FParse::Param(*Params,TEXT("Bosses"));
    if (Bosses || FParse::Param(*Params,TEXT("Facilities")))
    {
        const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Art/Textures"));
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files,*(Path/(Bosses?TEXT("T_Boss_*_512.png"):TEXT("T_Event_*_512.png"))),true,false);
        if (Files.Num()!=(Bosses?21:19)) return 1;
        for (const auto& File:Files)
            if (!ImportImage(Path/File,FPaths::GetBaseFilename(File),512,512)) return 1;
        if (Bosses) Table(TEXT("Blinds"),FSlatroBlindRow::StaticStruct());
        else
        {
            Table(TEXT("EventStations"),FSlatroEventStationRow::StaticStruct());
            Table(TEXT("EventOdds"),FSlatroEventOddsRow::StaticStruct());
        }
        return 0;
    }
    if (FParse::Param(*Params,TEXT("Encounters")) || FParse::Param(*Params,TEXT("Balance")))
    {
        Table(TEXT("Blinds"),FSlatroBlindRow::StaticStruct());
        if (!FParse::Param(*Params,TEXT("Balance"))) Table(TEXT("EventStations"),FSlatroEventStationRow::StaticStruct());
        return 0;
    }
    if (FParse::Param(*Params,TEXT("Cartridges")))
    {
        Table(TEXT("Jokers"),FSlatroJokerRow::StaticStruct());
        Table(TEXT("EventStations"),FSlatroEventStationRow::StaticStruct());
        Table(TEXT("Tickets"),FSlatroTicketRow::StaticStruct());
        return 0;
    }
    if (FParse::Param(*Params,TEXT("V8")))
    {
        Table(TEXT("Blinds"),FSlatroBlindRow::StaticStruct());
        Table(TEXT("Enhancements"),FSlatroEnhancementRow::StaticStruct());
        Table(TEXT("EventStations"),FSlatroEventStationRow::StaticStruct());
        Table(TEXT("Jokers"),FSlatroJokerRow::StaticStruct());
        return 0;
    }
    const bool bExpand=FParse::Param(*Params,TEXT("V146")) || FParse::Param(*Params,TEXT("V122")) || FParse::Param(*Params,TEXT("V90")) || FParse::Param(*Params,TEXT("V60"));
    if (bExpand || FParse::Param(*Params,TEXT("V6")))
    {
        const FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Art/Textures"));
        TArray<FString> Files;
        IFileManager::Get().FindFiles(Files,*(Path/TEXT("T_Joker_*_512.png")),true,false);
        if (Files.Num()!=146)
        {
            UE_LOG(LogTemp,Error,TEXT("Expected 146 cartridge PNGs, found %d"),Files.Num());
            return 1;
        }
        for (const auto& File:Files)
        {
            const FString Name=FPaths::GetBaseFilename(File);
            if (bExpand && FPaths::FileExists(FPaths::ProjectContentDir()/TEXT("SLATRO/Textures")/(Name+TEXT(".uasset")))) continue;
            if (!ImportImage(Path/File,Name,512,512)) return 1;
        }
        Table(TEXT("Jokers"),FSlatroJokerRow::StaticStruct());
        if (!bExpand) Table(TEXT("Blinds"),FSlatroBlindRow::StaticStruct());
        return 0;
    }
    if (Params.Contains(TEXT("MediaOnly")))
    {
        SoundEffects();
        return Textures()?0:1;
    }
    if (!Params.Contains(TEXT("OnlyMaterials")))
    {
        SoundEffects();
        Table(TEXT("Symbols"), FSlatroSymbolRow::StaticStruct());
        Table(TEXT("Keywords"),FSlatroKeywordRow::StaticStruct());
        Table(TEXT("KeywordLinks"),FSlatroKeywordLinkRow::StaticStruct());
        Table(TEXT("Enhancements"), FSlatroEnhancementRow::StaticStruct());
        Table(TEXT("Jokers"), FSlatroJokerRow::StaticStruct());
        Table(TEXT("Combos"), FSlatroComboRow::StaticStruct());
        Table(TEXT("Tickets"), FSlatroTicketRow::StaticStruct());
        Table(TEXT("Vouchers"), FSlatroVoucherRow::StaticStruct());
        Table(TEXT("Blinds"), FSlatroBlindRow::StaticStruct());
        Table(TEXT("EventStations"), FSlatroEventStationRow::StaticStruct());
        Table(TEXT("EventOdds"), FSlatroEventOddsRow::StaticStruct());
    }
    UTexture2D* Default = Params.Contains(TEXT("OnlyMaterials")) ?
        LoadObject<UTexture2D>(nullptr,TEXT("/Game/SLATRO/Textures/T_Sym_cherry.T_Sym_cherry")) : Textures();
    if (!Default) return 1;
    Material(true,Default);
    Material(false,Default);
    return 0;
}

