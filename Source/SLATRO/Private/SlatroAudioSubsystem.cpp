#include "SlatroAudioSubsystem.h"
#include "SlatroRunSaveGame.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

void USlatroAudioSubsystem::Apply(const USlatroUserSettings& S)
{
    auto* FX=GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>();
    FX->bMuted=S.bMuted;
    const float Master=S.bMuted?0.f:S.Master*.01f;
    MachineGain=Master*S.Machine*.01f;
    ScoreGain=Master*S.Scoring*.01f;
    auto Device=GetWorld()->GetAudioDevice();
    if(!Device.IsValid()) return;
    if(!Mix)
    {
        MachineClass=NewObject<USoundClass>(this,TEXT("SLATRO_SlotUI"));
        ScoreClass=NewObject<USoundClass>(this,TEXT("SLATRO_ScoreEvents"));
        Device->RegisterSoundClass(MachineClass);
        Device->RegisterSoundClass(ScoreClass);
        Mix=NewObject<USoundMix>(this,TEXT("SLATRO_Mix"));
        Mix->Duration=-1.f;
        Mix->FadeInTime=0.f;
        UGameplayStatics::PushSoundMixModifier(this,Mix);
    }
    UGameplayStatics::SetSoundMixClassOverride(this,Mix,MachineClass,MachineGain,1.f,0.f,false);
    UGameplayStatics::SetSoundMixClassOverride(this,Mix,ScoreClass,ScoreGain,1.f,0.f,false);
}

void USlatroAudioSubsystem::Route(UAudioComponent* Component, ESlatroSfx Effect)
{
    const bool Machine=Effect<=ESlatroSfx::ReelStop_05 || Effect==ESlatroSfx::UIClick || Effect==ESlatroSfx::Buy;
    Component->SoundClassOverride=Machine?MachineClass:ScoreClass;
}

void USlatroAudioSubsystem::Test()
{
    auto* FX=GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>();
    // Let the player hear both sliders with a consistent set of cues.
    FX->Play(ESlatroSfx::LeverPull,.24f);
    FX->PlayChipPop(1);
    FX->Play(ESlatroSfx::WinBlind);
}

void USlatroAudioSubsystem::AuditMix()
{
    auto Device=GetWorld()->GetAudioDevice();
    VerifiedMix=MakeShared<TAtomic<bool>,ESPMode::ThreadSafe>(false);
    if(!Device.IsValid() || !Mix) {UE_LOG(LogTemp,Warning,TEXT("SLATRO mix audit unavailable")); return;}
    FAudioThread::RunCommandOnAudioThread([Device,A=MachineClass.Get(),B=ScoreClass.Get(),M=MachineGain,S=ScoreGain,Result=VerifiedMix]() mutable
    {
        const auto* X=Device->GetSoundClassCurrentProperties(A);
        const auto* Y=Device->GetSoundClassCurrentProperties(B);
        Result->Store(X && Y && FMath::IsNearlyEqual(X->Volume,M,.001f) && FMath::IsNearlyEqual(Y->Volume,S,.001f));
        UE_LOG(LogTemp,Display,TEXT("SLATRO MIX actual %.3f %.3f expected %.3f %.3f"),X?X->Volume:-1.f,Y?Y->Volume:-1.f,M,S);
    });
}

void USlatroAudioSubsystem::Deinitialize()
{
    if(Mix && GetWorld())
    {
        UGameplayStatics::PopSoundMixModifier(this,Mix);
        if(auto Device=GetWorld()->GetAudioDevice())
        {
            Device->UnregisterSoundClass(MachineClass);
            Device->UnregisterSoundClass(ScoreClass);
        }
    }
    Super::Deinitialize();
}
