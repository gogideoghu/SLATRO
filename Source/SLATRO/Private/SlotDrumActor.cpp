#include "SlotDrumActor.h"
#include "SlatroCabinet.h"
#include "SlatroAudioFXSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/GameInstance.h"
#include "Materials/MaterialInstanceDynamic.h"

ASlotDrumActor::ASlotDrumActor()
{
    PrimaryActorTick.bCanEverTick=true;
    RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Origin"));
    Capture=CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("ReelCamera"));
    Capture->SetupAttachment(RootComponent);
    Capture->SetRelativeLocationAndRotation(FVector(0,0,550), FRotator(-90,0,0));
    Capture->ProjectionType=ECameraProjectionMode::Orthographic;
    Capture->OrthoWidth=500;
    Capture->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Capture->CaptureSource=ESceneCaptureSource::SCS_SceneColorHDR;
    Capture->bCaptureEveryFrame=false;
    Capture->bCaptureOnMovement=false;
    Capture->ShowFlags.SetFog(false);
    Capture->ShowFlags.SetPostProcessing(false);
    Capture->ShowFlags.SetAtmosphere(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
    for (int r=0;r<5;r++)
    {
        auto* Pivot=CreateDefaultSubobject<USceneComponent>(*FString::Printf(TEXT("Drum_%d"),r));
        Pivot->SetupAttachment(RootComponent);
        Pivot->SetRelativeLocation(FVector(0,100*(r-2),0));
        Pivots.Add(Pivot);
        for (int i=0;i<12;i++)
        {
            auto* Plate=CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Cell_%d_%d"),r,i));
            Plate->SetupAttachment(Pivot);
            Plate->SetStaticMesh(Plane.Object);
            Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Plate->SetCastShadow(false);
            Plate->SetGenerateOverlapEvents(false);
            const FRotator Rotation(i*30.,0,0);
            Plate->SetRelativeLocationAndRotation(Rotation.RotateVector(FVector(0,0,120)),Rotation);
            Plate->SetRelativeScale3D(FVector(.644,.981,1));
            Plates.Add(Plate);
        }
    }
}

void ASlotDrumActor::BeginPlay()
{
    Super::BeginPlay();
    Game=GetGameInstance()->GetSubsystem<USlatroGameSubsystem>();
    if (!Game || Game->ReelStrips.Num()!=5) { SetActorTickEnabled(false); return; }
    Panel=NewObject<UTextureRenderTarget2D>(this);
    Panel->ClearColor=FLinearColor(.015f,.012f,.025f,1);
    Panel->InitCustomFormat(1600,560,PF_FloatRGBA,true);
    Capture->TextureTarget=Panel;
    Capture->ShowOnlyActorComponents(this);
    BuildLever();
    BuildBench();
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SLATRO/Materials/M_ReelFace.M_ReelFace"));
    for (auto& P: Plates) Faces.Add(P->CreateDynamicMaterialInstance(0,Base));
    Game->OnNudge.AddDynamic(this,&ASlotDrumActor::MoveReel);
    Game->OnPhaseChanged.AddDynamic(this,&ASlotDrumActor::NewPhase);
    Game->OnStateChanged.AddDynamic(this,&ASlotDrumActor::SyncFaces);
    Game->OnScoringStepTriggered.AddDynamic(this,&ASlotDrumActor::OnStep);
    NewPhase(Game->Phase);
    SyncFaces();
}

void ASlotDrumActor::SyncFaces()
{
    for (int r=0;r<5;r++) for (int i=0;i<12;i++)
    {
        auto* M=Faces[r*12+i].Get();
        if (!M) continue;
        // The physical drum is a moving window onto a variable-length reel.
        const int32 Offset=(i-CenterPlate[r]+18)%12-6;
        const auto Face=Offset==Game->ReadRow(r)?Game->ReadFace(r):Game->Cell(r,Offset);
        const FName TextureName(*Game->Symbol(Face.SymbolId).TextureName);
        M->SetTextureParameterValue("Icon",Game->Textures.FindRef(TextureName));
        FLinearColor Border=FLinearColor::Black;
        if (Face.EnhancementId=="foil") Border={.18f,.65f,1};
        if (Face.EnhancementId=="glass") Border={.04f,1,.76f};
        if (Face.EnhancementId=="poly") Border={.79f,.12f,1};
        if (Face.EnhancementId=="mult" || Face.EnhancementId=="holo") Border={1,.08f,.09f};
        if (Face.EnhancementId=="gold") Border={1,.5f,.05f};
        M->SetVectorParameterValue("Rim",Border);
        if (Worktop)
        {
            auto* Lit=LitFaces[r*12+i].Get();
            Lit->SetTextureParameterValue("Icon",Game->Textures.FindRef(TextureName));
            Lit->SetVectorParameterValue("Rim",Border);
        }
    }
    bDirty=true;
}

void ASlotDrumActor::NewPhase(ESlatroGamePhase Phase)
{
    if (Phase==ESlatroGamePhase::Spinning) SpinReels(Game->ReelIndices,Game->Speed);
    else if (Phase==ESlatroGamePhase::Ready)
    {
        for (int r=0;r<5;r++)
        {
            Motion[r]=FMotion();
            CenterPlate[r]=Game->ReelIndices[r]%12;
            Motion[r].Angle=-30.f*CenterPlate[r];
            Pivots[r]->SetRelativeRotation(FRotator(Motion[r].Angle,0,0));
        }
    }
    bDirty=true;
}

void ASlotDrumActor::SpinReels(const TArray<int32>& Indices, float SpeedMultiplier)
{
    if (Indices.Num()!=5) return;
    for (int r=0;r<5;r++)
    {
        auto& M=Motion[r];
        if (Game->HeldThisSpin & (1<<r)) continue;
        M.From=FMath::Fmod(M.Angle,360.f);
        CenterPlate[r]=Indices[r]%12;
        M.To=M.From-720.f-FMath::Fmod(M.From+CenterPlate[r]*30.f+720.f,360.f);
        M.Elapsed=0;
        M.Length=(.86f+.12f*r)/SpeedMultiplier;
        M.bSpin=true;
    }
}

bool ASlotDrumActor::NudgeReel(int32 Index, int32 Direction)
{
    return Game && Game->NudgeReel(Index,Direction);
}

void ASlotDrumActor::MoveReel(int32 Index, int32 Direction)
{
    for (int32 R=0;R<5;++R)
    {
        const int32 Steps=R==Index?Direction:Game->NudgeSteps[R];
        if (!Steps) continue;
        auto& M=Motion[R];
        CenterPlate[R]=(CenterPlate[R]+Steps%12+12)%12;
        M.From=M.Length>0?M.To:M.Angle;
        M.To=M.From-30.f*Steps;
        M.Elapsed=0;
        M.Length=(Steps>=12?.32f:.18f)/Game->Speed;
        M.bSpin=false;
    }
    GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>()->Play(ESlatroSfx::Nudge);
}

void ASlotDrumActor::PulseReelCell(int32 Index,FLinearColor PopColor)
{
    if (Index<0 || Index>=5) return;
    auto& M=Motion[Index];
    if (M.Pulse>0.f)
    {
        auto* Previous=Plates[Index*12+M.PulsePlate].Get();
        Previous->SetRelativeLocation(FRotator(M.PulsePlate*30.,0,0).RotateVector(FVector(0,0,120)));
        Previous->SetRelativeScale3D(FVector(.644,.981,1));
    }
    const int32 Row=Game && Game->Display.Reel==Index?Game->Display.Row:0;
    M.PulsePlate=(CenterPlate[Index]+Row+12)%12;
    M.Pulse=1;
    auto* Face=Faces[Index*12+M.PulsePlate].Get();
    if (Face) Face->SetVectorParameterValue("Rim",PopColor);
    if (Worktop) LitFaces[Index*12+M.PulsePlate]->SetVectorParameterValue("Rim",PopColor);
    bRefresh=true;
}

void ASlotDrumActor::OnStep(FScoringStep Step)
{
    PulseReelCell(Step.Reel,Step.JokerIndex>=0 ? FLinearColor(1,.5f,.05f) : FLinearColor(0,.55f,1));
}

void ASlotDrumActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    for (int r=0;r<5;r++)
    {
        FMotion& M=Motion[r];
        if (M.Length>0)
        {
            const float LastElapsed=M.Elapsed;
            M.Elapsed+=DeltaSeconds;
            // Use one shared ticking rhythm, independent of the number of active reels.
            if (r==0 && M.bSpin && M.Elapsed<M.Length*.88f &&
                int32(M.Elapsed/.089f)>int32(LastElapsed/.089f))
                GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>()->Play(ESlatroSfx::SpinTick,.12f);
            const float T=FMath::Min(1.f,M.Elapsed/M.Length);
            const float Ease=M.bSpin ? FMath::SmoothStep(0.f,.91f,T) : 1-FMath::Pow(1.f-T,3.f);
            const float Bounce=M.bSpin && T>.84f ? 3.6f*FMath::Sin((T-.84f)*PI/.16f) : 0;
            M.Angle=FMath::Lerp(M.From,M.To,Ease)-Bounce;
            Pivots[r]->SetRelativeRotation(FRotator(M.Angle,0,0));
            if (T>=1)
            {
                M.Length=0;
                if (M.bSpin) GetGameInstance()->GetSubsystem<USlatroAudioFXSubsystem>()->PlayReelStop(r);
            }
            bDirty=true;
        }
        if (M.Pulse>0)
        {
            M.Pulse=FMath::Max(0.f,M.Pulse-DeltaSeconds*Game->Speed/.24f);
            const float P=FMath::Sin(PI*M.Pulse);
            const int I=M.PulsePlate;
            auto* Plate=Plates[r*12+I].Get();
            Plate->SetRelativeLocation(FRotator(I*30.,0,0).RotateVector(FVector(0,0,120+7*P)));
            Plate->SetRelativeScale3D(FVector(.644,.981,1)*(1+.09*P));
            bDirty=true;
        }
    }
#if WITH_EDITOR
    // The first editor capture can precede asynchronous material compilation.
    // Retry at a low rate during initial shader warm-up, never in the shipping game.
    if (WarmupSeconds<8.f)
    {
        float Prev=WarmupSeconds;
        WarmupSeconds+=DeltaSeconds;
        if (int32(WarmupSeconds*2)!=int32(Prev*2))
        {
            bDirty=true;
            if (LeverPanel) Track->CaptureScene();
        }
    }
#endif
    if (bDirty && Panel)
    {
        bRefresh=true;
        if (bClassic) Capture->CaptureScene();
        bDirty=false;
    }
}


namespace
{
const FVector CrankOrigin(0,300,0);
}

void ASlotDrumActor::BuildLever()
{
    using namespace SlatroCabinet;
    // The drums already have their explicit show list. Give the crank a
    // separate, narrow target so it can move without redrawing stationary reels.
    Track=NewObject<USceneCaptureComponent2D>(this);
    Track->SetupAttachment(RootComponent);
    Track->SetRelativeLocation(CrankOrigin-FVector(150,0,0));
    Track->ProjectionType=ECameraProjectionMode::Orthographic;
    Track->OrthoWidth=TrackW*Unit;
    Track->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Track->CaptureSource=ESceneCaptureSource::SCS_SceneColorHDR;
    Track->bCaptureEveryFrame=false;
    Track->bCaptureOnMovement=false;
    Track->ShowFlags.SetFog(false);
    Track->ShowFlags.SetPostProcessing(false);
    Track->ShowFlags.SetAtmosphere(false);
    auto Part=[this](FString Id)
    {
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*(TEXT("/Game/SLATRO/Cabinet/SM_")+Id+TEXT(".SM_")+Id));
        if (!Mesh) return static_cast<UStaticMeshComponent*>(nullptr);
        auto* C=NewObject<UStaticMeshComponent>(this);
        C->SetupAttachment(RootComponent);
        C->SetStaticMesh(Mesh);
        C->SetCastShadow(false);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetGenerateOverlapEvents(false);
        C->SetRelativeLocation(CrankOrigin);
        C->RegisterComponent();
        Track->ShowOnlyComponent(C);
        return C;
    };
    Shaft=Part("LeverShaft");
    Handle=Part("LeverGrip");
    if (!Part("LeverMount") || !Handle || !Shaft) return;
    LeverPanel=NewObject<UTextureRenderTarget2D>(this);
    LeverPanel->ClearColor=FLinearColor(.003f,.005f,.009f,1);
    LeverPanel->InitCustomFormat(int32(2*TrackW),int32(2*TrackH),PF_FloatRGBA,true);
    Track->TextureTarget=LeverPanel;
    Track->RegisterComponent();
    SetLever(0.f);
}

void ASlotDrumActor::SetLever(float Pull)
{
    using namespace SlatroCabinet;
    if (!LeverPanel || Pull==LastPull) return;
    LastPull=Pull;
    bRefresh=true;
    const FRotator Swing=Crank(Pull);
    Shaft->SetRelativeRotation(Swing);
    // The roller turns freely on its cross pin. Keep the ridges facing the hand.
    Handle->SetRelativeLocationAndRotation(CrankOrigin+Swing.RotateVector({0,0,Arm}),FRotator((Pull-.5)*18,0,0));
    if (bClassic) Track->CaptureScene();
}

float ASlotDrumActor::ProjectionError() const
{
    using namespace SlatroCabinet;
    if (!LeverPanel || !Handle || !Shaft || !Panel) return BIG_NUMBER;
    const FVector Tip=Shaft->GetComponentTransform().TransformPosition({0,0,Arm});
    auto Project=[](const USceneCaptureComponent2D* Cam,FVector World,float Width,float DrawHeight)
    {
        const FVector P=Cam->GetComponentTransform().InverseTransformPosition(World);
        const double Scale=Cam->ProjectionType==ECameraProjectionMode::Perspective ?
            double(Width)/(2.*P.X*FMath::Tan(.5*FMath::DegreesToRadians(double(Cam->FOVAngle)))) :
            double(Width)/Cam->OrthoWidth;
        return FVector2D(P.Y*Scale,-P.Z*Scale*DrawHeight*Cam->TextureTarget->SizeX/(Width*Cam->TextureTarget->SizeY));
    };
    const FVector2D Expected(0,(2*LastPull-1)*Travel);
    double Error=(Project(Track,Tip,TrackW,TrackH)-Expected).Size();
    Error=FMath::Max(Error,(Project(Track,Handle->GetComponentLocation(),TrackW,TrackH)-Expected).Size());
    for (int32 R=0;R<5;++R)
    {
        const auto Center=Project(Capture,Pivots[R]->GetComponentLocation(),1120,392);
        Error=FMath::Max(Error,(Center-FVector2D((R-2)*224,0)).Size());
    }
    if (!bClassic)
    {
        if (!Assembled()) return BIG_NUMBER;
        auto Locate=[&](FVector V)
        {
            return Project(LensCamera,V,SlatroBench::Width,SlatroBench::Height)+FVector2D(960,540);
        };
        const FVector2D Aim(Hub,CentreV+(2*PresentedPull-1)*Travel);
        Error=FMath::Max(Error,(Locate(Plunger->GetComponentTransform().TransformPosition({0,0,Arm}))-Aim).Size());
        Error=FMath::Max(Error,(Locate(Knob->GetComponentLocation())-Aim).Size());
        for (int R=0;R<5;++R)
            Error=FMath::Max(Error,(Locate(Spools[R]->GetComponentLocation())-FVector2D(Reel(R),CentreV)).Size());
    }
    return float(Error);
}
