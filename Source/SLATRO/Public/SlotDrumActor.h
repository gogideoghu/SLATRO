#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SlatroGameSubsystem.h"
#include "SlotDrumActor.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class SLATRO_API ASlotDrumActor : public AActor
{
    GENERATED_BODY()
public:
    ASlotDrumActor();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UTextureRenderTarget2D> Panel;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneCaptureComponent2D> Capture;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<USceneComponent>> Pivots;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Plates;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Faces;
    UPROPERTY() TObjectPtr<USlatroGameSubsystem> Game;
    void SetCabinet(float Pull, bool Compact, float SocketPitch, int32 Count, int32 Occupied, bool Payout, bool Reduced);
    float ProjectionError() const;
    UFUNCTION(BlueprintCallable) void SpinReels(const TArray<int32>& Indices, float SpeedMultiplier);
    UFUNCTION(BlueprintCallable) bool NudgeReel(int32 Index, int32 Direction);
    UFUNCTION(BlueprintCallable) void PulseReelCell(int32 Index, FLinearColor PopColor);
    UFUNCTION() void MoveReel(int32 Index, int32 Direction);
    UFUNCTION() void NewPhase(ESlatroGamePhase Phase);
    UFUNCTION() void SyncFaces();
    UFUNCTION() void OnStep(FScoringStep Step);
private:
    void BuildCabinet();
    UPROPERTY() TObjectPtr<UStaticMeshComponent> CrankArm;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> PayoutKey;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Keys;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Gears;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Docks;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Inserts;
    UPROPERTY() TObjectPtr<class UStaticMesh> KeyOn;
    UPROPERTY() TObjectPtr<UStaticMesh> KeyOff;
    UPROPERTY() TObjectPtr<UStaticMesh> PayoutOn;
    UPROPERTY() TObjectPtr<UStaticMesh> PayoutOff;
    float TravelFraction=-1;
    bool bReduced=false;
    struct FMotion
    {
        float From=0, To=0, Angle=0, Elapsed=0, Length=0, Pulse=0;
        int32 PulsePlate=0;
        int32 Coupling=INDEX_NONE;
        float InitialRoll=0;
        bool bSpin=false;
    };
    FMotion Motion[5];
    int32 CenterPlate[5]={};
    bool bDirty=true;
    float WarmupSeconds=0;
};

