#include "SlatroAuthorCommandlet.h"
#include "SlatroHUDWidget.h"
#include "SlatroAudioFXSubsystem.h"
#include "SlotDrumActor.h"
#include "Editor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "NiagaraSystem.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/SavePackage.h"
#include "Audio.h"
#include "Sound/SoundWave.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundEngineNodesNames.h"
#include "MetasoundSource.h"
#include "Memory/SharedBuffer.h"

namespace SlatroAuthor
{
    void Write(UObject* Asset)
    {
        if (!Asset) { UE_LOG(LogTemp,Error,TEXT("Null authored asset")); return; }
        UPackage* Package=Asset->GetOutermost();
        Asset->SetFlags(RF_Public | RF_Standalone);
        Asset->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags=RF_Standalone | RF_Public;
        FString Path=FPackageName::LongPackageNameToFilename(Package->GetName(), Asset->IsA<UWorld>()?FPackageName::GetMapPackageExtension():FPackageName::GetAssetPackageExtension());
        if (!UPackage::SavePackage(Package,Asset,*Path,Args)) { UE_LOG(LogTemp,Error,TEXT("Save failed: %s"),*Path); }
        else UE_LOG(LogTemp,Display,TEXT("SLATRO asset: %s"),*Path);
    }

    UBlueprint* Blueprint(UClass* Base,const FString& Path,bool Widget=false)
    {
        if (FPackageName::DoesPackageExist(Path)) return LoadObject<UBlueprint>(nullptr,*Path);
        UPackage* Package=CreatePackage(*Path);
        UBlueprint* BP=FKismetEditorUtilities::CreateBlueprint(Base,Package,FName(*FPackageName::GetShortName(Path)),BPTYPE_Normal,
            Widget?UWidgetBlueprint::StaticClass():UBlueprint::StaticClass(),Widget?UWidgetBlueprintGeneratedClass::StaticClass():UBlueprintGeneratedClass::StaticClass());
        FAssetRegistryModule::AssetCreated(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        Write(BP);
        return BP;
    }

    void Level()
    {
        auto* BP=Blueprint(ASlotDrumActor::StaticClass(),TEXT("/Game/SLATRO/Blueprints/BP_SlotDrumActor"));
        auto* Mode=Blueprint(ASlatroGameMode::StaticClass(),TEXT("/Game/SLATRO/Blueprints/BP_SlatroGameMode"));
        Blueprint(USlatroHUDWidget::StaticClass(),TEXT("/Game/SLATRO/UI/WBP_MainHUD"),true);
        if (FPackageName::DoesPackageExist(TEXT("/Game/SLATRO/Maps/Arcade"))) return;
        UPackage* P=CreatePackage(TEXT("/Game/SLATRO/Maps/Arcade"));
        auto* World=UWorld::CreateWorld(EWorldType::Editor,false,TEXT("Arcade"),P);
        World->GetWorldSettings()->DefaultGameMode=Mode->GeneratedClass;
        auto* Actor=World->SpawnActor<ASlotDrumActor>(BP->GeneratedClass,FVector(450,0,120),FRotator(90,0,0));
        Actor->SetActorLabel(TEXT("SLATRO • Five Reels"));
        TMap<FName,UMaterialInstanceConstant*> Faces;
        auto* Base=LoadObject<UMaterial>(nullptr,TEXT("/Game/SLATRO/Materials/M_ReelFace.M_ReelFace"));
        auto* Instance=NewObject<UGameInstance>();
        auto* G=NewObject<USlatroGameSubsystem>(Instance);
        G->bNoSave=true;
        G->LoadCatalog();
        G->Dice.Initialize(2026);
        G->StartNewRun();
        for (auto Id:G->Symbols->GetRowNames())
        {
            FString Label=TEXT("MI_")+Id.ToString();
            auto* Mat=NewObject<UMaterialInstanceConstant>(CreatePackage(*(TEXT("/Game/SLATRO/Materials/")+Label)),FName(*Label),RF_Public|RF_Standalone);
            FAssetRegistryModule::AssetCreated(Mat);
            UMaterialEditingLibrary::SetMaterialInstanceParent(Mat,Base);
            UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(Mat,"Icon",G->Textures.FindRef(*G->Symbol(Id).TextureName));
            Mat->PostEditChange();
            Write(Mat);
            Faces.Add(Id,Mat);
        }
        for (int i=0;i<60;i++) Actor->Plates[i]->SetMaterial(0,Faces[G->ReelStrips[i/12][i%12].SymbolId]);
        FAssetRegistryModule::AssetCreated(World);
        Write(World);
        World->DestroyWorld(false);
    }

    void AudioAssets()
    {
        auto* Factory=GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>();
        auto* Tools=UMetaSoundBuilderSubsystem::Get();
        if (!Factory || !Tools) { UE_LOG(LogTemp,Error,TEXT("Editor sound builder unavailable")); return; }
        const auto Names=USlatroAudioFXSubsystem::Names();
        for (int i=0;i<Names.Num();++i)
        {
            const FString Folder=TEXT("/Game/SLATRO/Audio");
            if (FPackageName::DoesPackageExist(Folder/Names[i])) continue;
            FString WaveName=TEXT("S_")+Names[i].Mid(3);
            auto* Wave=NewObject<USoundWave>(CreatePackage(*(Folder/WaveName)),FName(*WaveName),RF_Public|RF_Standalone);
            FAssetRegistryModule::AssetCreated(Wave);
            const int SampleRate=32000;
            auto Samples=USlatroAudioFXSubsystem::Synthesize(static_cast<ESlatroCue>(i),SampleRate);
            TArray<uint8> File;
            SerializeWaveFile(File,reinterpret_cast<const uint8*>(Samples.GetData()),Samples.Num()*sizeof(int16),1,SampleRate);
            Wave->RawData.UpdatePayload(FSharedBuffer::Clone(File.GetData(),File.Num()));
            Wave->SetImportedSampleRate(SampleRate);
            Wave->SetSampleRate(SampleRate);
            Wave->NumChannels=1;
            Wave->TotalSamples=Samples.Num();
            Wave->Duration=float(Samples.Num())/SampleRate;
            Wave->SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM);
            Wave->InvalidateCompressedData();
            Wave->PostEditChange();
            Write(Wave);

            FMetaSoundBuilderNodeOutputHandle Start;
            FMetaSoundBuilderNodeInputHandle End;
            TArray<FMetaSoundBuilderNodeInputHandle> Outputs;
            EMetaSoundBuilderResult Result;
            auto* Builder=Tools->CreateSourceBuilder(*Names[i],Start,End,Outputs,Result);
            if (!Builder || Outputs.IsEmpty()) { UE_LOG(LogTemp,Error,TEXT("Builder creation failed")); return; }
            auto Node=Builder->AddNodeByClassName({Metasound::EngineNodes::Namespace,"Wave Player",Metasound::EngineNodes::MonoVariant},Result);
            Builder->SetNodeInputDefault(Node,"Wave Asset",static_cast<UObject*>(Wave),Result);
            FName DataType;
            auto Zero=Tools->CreateFloatMetaSoundLiteral(0.f,DataType);
            auto Pitch=Builder->AddGraphInputNode("Pitch",DataType,Zero,Result);
            auto Link=[&](const FMetaSoundBuilderNodeOutputHandle& Src,const FMetaSoundBuilderNodeInputHandle& Dst)
            {
                Builder->ConnectNodes(Src,Dst,Result);
                if (Result!=EMetaSoundBuilderResult::Succeeded) UE_LOG(LogTemp,Error,TEXT("MetaSound pin failure %s"),*Names[i]);
            };
            Link(Start,Builder->FindNodeInputByName(Node,"Play",Result));
            Link(Pitch,Builder->FindNodeInputByName(Node,"Pitch Shift",Result));
            Link(Builder->FindNodeOutputByName(Node,"Out Mono",Result),Outputs[0]);
            Link(Builder->FindNodeOutputByName(Node,"On Finished",Result),End);
            auto Audio=Factory->BuildToAsset(Builder,TEXT("SLATRO"),Names[i],Folder,Result);
            Write(Audio.GetObject());
        }
    }

    void VFX()
    {
        const FString Label[]={TEXT("NS_ChipBurst"),TEXT("NS_FusionSpark"),TEXT("NS_ScoreFire")};
        const FString Template[]={TEXT("RadialBurst"),TEXT("DirectionalBurstLightweight"),TEXT("FountainLightweight")};
        for(int i=0;i<3;i++)
        {
            FString Path=TEXT("/Game/SLATRO/VFX/")+Label[i];
            if (FPackageName::DoesPackageExist(Path)) continue;
            FString Src=TEXT("/Niagara/DefaultAssets/Templates/Systems/")+Template[i]+TEXT(".")+Template[i];
            auto* Original=LoadObject<UNiagaraSystem>(nullptr,*Src);
            if (!Original) { UE_LOG(LogTemp,Error,TEXT("Missing %s"),*Src); continue; }
            auto* System=DuplicateObject<UNiagaraSystem>(Original,CreatePackage(*Path),*Label[i]);
            System->ClearFlags(RF_Transient);
            FAssetRegistryModule::AssetCreated(System);
            System->PostEditChange();
            System->WaitForCompilationComplete();
            Write(System);
        }
        FString Path=TEXT("/Game/SLATRO/Materials/M_Overlay");
        if (FPackageName::DoesPackageExist(Path)) return;
        auto* M=NewObject<UMaterial>(CreatePackage(*Path),TEXT("M_Overlay"),RF_Public|RF_Standalone);
        FAssetRegistryModule::AssetCreated(M);
        M->PreEditChange(nullptr);
        M->MaterialDomain=MD_UI;
        M->BlendMode=BLEND_Additive;
        M->SetShadingModel(MSM_Unlit);
        using Node=UMaterialExpressionTextureSampleParameter2D;
        auto* Tex=CastChecked<Node>(UMaterialEditingLibrary::CreateMaterialExpression(M,Node::StaticClass(),-440,0));
        Tex->ParameterName=TEXT("Particles");
        Tex->Texture=LoadObject<UTexture2D>(nullptr,TEXT("/Game/SLATRO/Textures/T_UI_chip.T_UI_chip"));
        Tex->SamplerType=SAMPLERTYPE_Color;
        UMaterialEditingLibrary::ConnectMaterialProperty(Tex,TEXT("RGB"),MP_EmissiveColor);
        M->PostEditChange();
        Write(M);
    }
}

int32 USlatroAuthorCommandlet::Main(const FString& Params)
{
    if (Params.Contains(TEXT("Audio"))) SlatroAuthor::AudioAssets();
    if (Params.Contains(TEXT("VFX"))) SlatroAuthor::VFX();
    if (Params.Contains(TEXT("Level"))) SlatroAuthor::Level();
    if (Params.Contains(TEXT("Panels")))
    {
        for(const TCHAR* Id:{TEXT("WBP_MainMenu"),TEXT("WBP_SettingsModal"),TEXT("WBP_ReelCustomizer")})
        {
            auto* BP=SlatroAuthor::Blueprint(USlatroPanelWidget::StaticClass(),FString(TEXT("/Game/SLATRO/UI/"))+Id,true);
            if(!BP || !BP->GeneratedClass || !BP->GeneratedClass->IsChildOf(USlatroPanelWidget::StaticClass())) return 1;
        }
        const FString Path=TEXT("/Game/SLATRO/Materials/M_BalatroFelt");
        if(!FPackageName::DoesPackageExist(Path))
        {
            auto* Source=LoadObject<UMaterial>(nullptr,TEXT("/Game/SLATRO/Materials/M_SlatroFelt.M_SlatroFelt"));
            if(!Source) return 1;
            auto* Felt=DuplicateObject<UMaterial>(Source,CreatePackage(*Path),TEXT("M_BalatroFelt"));
            Felt->SetFlags(RF_Standalone|RF_Public);
            FAssetRegistryModule::AssetCreated(Felt);
            Felt->PostEditChange();
            SlatroAuthor::Write(Felt);
        }
    }
    return 0;
}

