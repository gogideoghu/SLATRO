#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SlatroAudioFXSubsystem.generated.h"

class UAudioComponent;
class USoundWave;
enum class ESlatroCue : uint8 { Tick, Nudge, Chip, Mult, Fusion, Clear };

// The enumerator is the supplied WAV basename after "SFX_".
UENUM()
enum class ESlatroSfx : uint8
{
    SpinTick, LeverPull, Nudge,
    ReelStop_01, ReelStop_02, ReelStop_03, ReelStop_04, ReelStop_05,
    ChipPop_01, ChipPop_02, ChipPop_03, ChipPop_04, ChipPop_05, ChipPop_06,
    JokerPop_01, JokerPop_02, JokerPop_03, JokerPop_04,
    GlassShatter, ScoreFire, Buy, CashIn, DuplicateMerge, FusionForge,
    UpgradeAltar, GamblersAnvil_Win, GamblersAnvil_Curse, DismantleBench,
    WinBlind, BossIntro, Fail, UIClick, Count UMETA(Hidden)
};

UCLASS()
class SLATRO_API USlatroAudioFXSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable) void PlayChipPop(int32 StepIndex);
    UFUNCTION(BlueprintCallable) void PlayMultHit(float MultValue);
    UFUNCTION(BlueprintCallable) void TriggerCameraShake(float Intensity);
    UFUNCTION(BlueprintCallable) void ToggleMute();
    UPROPERTY(BlueprintReadOnly) bool bMuted=false;
    double ShakeStart=-10;
    float ShakeAmount=0.f;
    static TArray<FString> Names();
    static TArray<int16> Synthesize(ESlatroCue Cue,int32 Rate);
    static FString EffectName(ESlatroSfx Effect);
    static USoundWave* LoadEffect(ESlatroSfx Effect);
    void LoadEffects();
    void Play(ESlatroSfx Effect, float Volume=.36f);
    void PlayReelStop(int32 Reel);
    void PlayJokerPop(int32 Index);
private:
    void PlayFallback(ESlatroCue Cue, ESlatroSfx Effect, float Pitch=1.f);
    void LimitVoices(UAudioComponent* Audio, ESlatroSfx Effect);
    UPROPERTY() TObjectPtr<class USoundConcurrency> RapidVoices;
public:
    bool AuditVoices(bool bFirst);
    bool AuditTestCues();
    int32 VoiceCount() const { return Playing.Num(); }
    TSharedPtr<TAtomic<int32>,ESPMode::ThreadSafe> CueMask;
    TArray<uint64> AuditIds;
    TSharedPtr<TAtomic<int32>,ESPMode::ThreadSafe> AuditMask;
private:
    UPROPERTY() TArray<TObjectPtr<class USoundBase>> Sounds;
    UPROPERTY() TArray<TObjectPtr<class USoundWave>> Effects;
    TArray<TWeakObjectPtr<UAudioComponent>> Playing;
};

