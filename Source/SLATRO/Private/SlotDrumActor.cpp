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
    // The legacy level instance authored the old XY table rotated by 90 degrees.
    // Give both spawned and serialized actors the same YZ construction frame.
    SetActorRotation(FRotator::ZeroRotator);
    BuildCabinet();
    Panel=NewObject<UTextureRenderTarget2D>(this);
    Panel->ClearColor=FLinearColor(.006f,.005f,.009f,1);
    Panel->InitCustomFormat(1920,1080,PF_FloatRGBA,true);
    Capture->TextureTarget=Panel;
    Capture->ShowOnlyActorComponents(this);
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SLATRO/Materials/M_DrumPaper.M_DrumPaper"));
    for (auto& P: Plates) Faces.Add(P->CreateDynamicMaterialInstance(0,Base));
    // Take only accepted physical edges, never infer a connection from two
    // coincident movements (for example a Magnet jump across a clutch).
    Game->Machine.OnTrace.AddWeakLambda(this,[this](const FSlatroMachineEvent& E,ESlatroTrace Kind,const FSlatroEffectSource&)
    {
        if (Kind!=ESlatroTrace::Event) return;
        if (E.Hook==ESlatroHook::NudgeUsed)
            for(auto& M:Motion) M.Coupling=INDEX_NONE;
        if (E.Hook==ESlatroHook::GearLinked && E.Cause==ESlatroCause::Gear && Gears.IsValidIndex(E.Link) &&
            E.Reel>=0 && E.Reel<5)
        {
            Motion[E.Reel].Coupling=E.Link;
            Motion[E.Reel].InitialRoll=Gears[E.Link]->GetRelativeRotation().Roll;
        }
    });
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
        Previous->SetRelativeLocation(FRotator(90+M.PulsePlate*30.,0,0).RotateVector(FVector(0,0,SlatroCabinet::Apothem)));
        Previous->SetRelativeScale3D(SlatroCabinet::PlateScale());
    }
    const int32 Row=Game && Game->Display.Reel==Index?Game->Display.Row:0;
    M.PulsePlate=(CenterPlate[Index]+Row+12)%12;
    M.Pulse=1;
    auto* Face=Faces[Index*12+M.PulsePlate].Get();
    if (Face) Face->SetVectorParameterValue("Rim",PopColor);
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
            if (!bReduced && !M.bSpin && M.Coupling!=INDEX_NONE)
                Gears[M.Coupling]->SetRelativeRotation(FRotator(0,0,M.InitialRoll+M.From-M.Angle));
            if (T>=1)
            {
                M.Length=0;
                M.Coupling=INDEX_NONE;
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
            Plate->SetRelativeLocation(FRotator(90+I*30.,0,0).RotateVector(FVector(0,0,SlatroCabinet::Apothem+1.15*P)));
            Plate->SetRelativeScale3D(SlatroCabinet::PlateScale()*(1+.05*P));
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
        bDirty|=int32(WarmupSeconds*2)!=int32(Prev*2);
    }
#endif
    if (bDirty && Panel)
    {
        Capture->CaptureScene();
        bDirty=false;
    }
}


void ASlotDrumActor::BuildCabinet()
{
    using namespace SlatroCabinet;
    Capture->SetRelativeLocationAndRotation(At(960,540,-200),FRotator::ZeroRotator);
    Capture->OrthoWidth=Lens;
#if WITH_EDITOR
    if (FParse::Param(FCommandLine::Get(),TEXT("CabinetWide"))) Capture->OrthoWidth=190;
    if (FParse::Param(FCommandLine::Get(),TEXT("CabinetTilt")))
    {
        const FRotator View(-6,0,0);
        Capture->SetRelativeLocationAndRotation(At(960,540)-View.Vector()*200,View);
    }
#endif
    auto Load=[](FString Id)
    {
        return LoadObject<UStaticMesh>(nullptr,*(TEXT("/Game/SLATRO/Cabinet/SM_")+Id+TEXT(".SM_")+Id));
    };
    auto Part=[&](UStaticMesh* Mesh,FVector P){
        UStaticMeshComponent* C=NewObject<UStaticMeshComponent>(this);
        C->SetupAttachment(RootComponent);
        C->SetStaticMesh(Mesh);
        C->SetCastShadow(false);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetGenerateOverlapEvents(false);
        C->SetRelativeLocation(P);
        C->RegisterComponent();
        return C;
    };
    Part(Load("Cove"),FVector::ZeroVector);
    Part(Load("Chassis"),FVector::ZeroVector);
    CrankArm=Part(Load("Handle"),At(Hub,CentreV,-1.6));
    CrankArm->SetRelativeRotation(Crank(0));
    PayoutOn=Load("Payout");
    PayoutOff=Load("Standby");
    PayoutKey=Part(PayoutOff,At(1493,972,-1.52));
    KeyOn=Load("Nudge");
    KeyOff=Load("Parked");
    auto* Socket=Load("Dock");
    auto* Tape=Load("Cassette");
    auto* Wheel=Load("Coupler");
    for(int R=0;R<5;R++)
    {
        Pivots[R]->SetRelativeLocation(At(Reel(R),CentreV,DrumX));
        for(int I=0;I<12;I++)
        {
            FRotator Face(90+30*I,0,0);
            auto* Plate=Plates[12*R+I].Get();
            Plate->SetRelativeLocationAndRotation(Face.RotateVector(FVector(0,0,Apothem)),Face);
            Plate->SetRelativeScale3D(PlateScale());
        }
        for (float Y:{KeyTop,KeyBottom}) Keys.Add(Part(KeyOff,At(Reel(R),Y,-.54)));
        if (R<4) Gears.Add(Part(Wheel,At(Reel(R)+Pitch/2-37,KeyBottom,-.71)));
        Docks.Add(Part(Socket,FVector::ZeroVector));
        Inserts.Add(Part(Tape,FVector::ZeroVector));
    }
    SetCabinet(0,false,180,4,0,false,false);
    UE_LOG(LogTemp,Display,TEXT("Cabinet: ortho %.1fcm tilt %.1f max control offset %.3f design pixels"),
        Capture->OrthoWidth,Capture->GetRelativeRotation().Pitch,ProjectionError());
}

float ASlotDrumActor::ProjectionError() const
{
    using namespace SlatroCabinet;
    double Max=0;
    auto Check=[&](FVector P,double U,double V){
        auto Q=Capture->GetRelativeTransform().InverseTransformPosition(P);
        double S=1920./Capture->OrthoWidth;
        Max=FMath::Max(Max,FVector2D(Q.Y*S+960-U,540-Q.Z*S-V).Size());
    };
    for(int I=0;I<5;I++)
    {
        Check(Pivots[I]->GetRelativeLocation(),Reel(I),CentreV);
        Check(Keys[2*I]->GetRelativeLocation(),Reel(I),KeyTop);
        Check(Keys[2*I+1]->GetRelativeLocation(),Reel(I),KeyBottom);
    }
    for(float T:{0.f,1.f})
        Check(CrankArm->GetRelativeLocation()+Crank(T).RotateVector({0,0,Arm}),Hub,CentreV+Travel*(2*T-1));
    Check(PayoutKey->GetRelativeLocation(),1493,972);
    return Max;
}

void ASlotDrumActor::SetCabinet(float Pull,bool Compact,float SocketPitch,int32 Count,int32 Occupied,bool Payout,bool Reduced)
{
    using namespace SlatroCabinet;
    if (!CrankArm) return;
    bReduced=Reduced;
    if (Pull!=TravelFraction)
    {
        TravelFraction=Pull;
        CrankArm->SetRelativeRotation(Crank(Pull));
        bDirty=true;
    }
    auto Visible=[this](UStaticMeshComponent* C,bool On){
        if(C->IsVisible()!=On) {C->SetVisibility(On); bDirty=true;}
    };
    auto Place=[this](UStaticMeshComponent* C,FVector P,double Width){
        FVector S(1,Width,1);
        if(C->GetRelativeLocation()!=P || C->GetRelativeScale3D()!=S)
        {
            C->SetRelativeLocation(P);
            C->SetRelativeScale3D(S);
            bDirty=true;
        }
    };
    auto Replace=[this](UStaticMeshComponent* C,UStaticMesh* NewMesh){
        if(C->GetStaticMesh()!=NewMesh) bDirty|=C->SetStaticMesh(NewMesh);
    };
    Replace(PayoutKey,Payout?PayoutOn.Get():PayoutOff.Get());
    for(int R=0;R<5;R++)
    {
        bool Enabled=Game->CanNudge(R);
        for (int I=0;I<2;I++)
            Replace(Keys[2*R+I],Enabled?KeyOn.Get():KeyOff.Get());
        Place(Keys[2*R+1],At(Reel(R),KeyBottom,-.54),Compact?.51:1.);
        if (R<4) Visible(Gears[R],Compact && Game->Gears.Links[R].Kind!=ESlatroGear::None);
        Visible(Docks[R],R<Count);
        Visible(Inserts[R],R<Count && (Occupied&(1<<R)));
        const double X=786+R*SocketPitch+(SocketPitch-14)*.5;
        const double Scale=(SocketPitch-14)*Unit/12;
        Place(Docks[R],At(X,232,-1.52),Scale);
        Place(Inserts[R],At(X,232,-3.55),Scale);
    }
}
