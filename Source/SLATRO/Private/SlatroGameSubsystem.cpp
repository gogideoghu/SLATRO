#include "SlatroGameSubsystem.h"
#include "Engine/Texture2D.h"
#if WITH_EDITOR
#include "EditorFramework/AssetImportData.h"
#endif
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

using PhaseType = ESlatroGamePhase;
using Gimmick = ESlatroBossGimmick;

namespace
{


    const FName BossKeys[]={NAME_None,"heavy_lever","no_cherry","less_spin","tax_man","edge_lock","overheat","static_noise","high_voltage","locked_reel",
        "magnet","mirror","generator","furnace","clock","echo","mutator","switch","clutch","resonance","chameleon","overdrive"};
    static_assert(UE_ARRAY_COUNT(BossKeys)==USlatroGameSubsystem::BossCount+1);

    template<class T> T* CatalogItem(const FString& Part, const FString& Name)
    {
        const FString Path = TEXT("/Game/SLATRO/") + Part + TEXT("/") + Name + TEXT(".") + Name;
        return TSoftObjectPtr<T>(FSoftObjectPath(Path)).LoadSynchronous();
    }
}

bool USlatroGameSubsystem::LoadCatalog()
{
    Symbols = CatalogItem<UDataTable>("Data","DT_Symbols");
    Combos = CatalogItem<UDataTable>("Data","DT_Combos");
    Enhancements = CatalogItem<UDataTable>("Data","DT_Enhancements");
    Jokers = CatalogItem<UDataTable>("Data","DT_Jokers");
    Tickets = CatalogItem<UDataTable>("Data","DT_Tickets");
    Vouchers = CatalogItem<UDataTable>("Data","DT_Vouchers");
    Blinds = CatalogItem<UDataTable>("Data","DT_Blinds");
    EventStations = CatalogItem<UDataTable>("Data","DT_EventStations");
    EventOdds=CatalogItem<UDataTable>("Data","DT_EventOdds");
    Keywords=CatalogItem<UDataTable>("Data","DT_Keywords");
    KeywordLinks=CatalogItem<UDataTable>("Data","DT_KeywordLinks");
    auto InvalidStation=[](const TCHAR* Why,FName Key=NAME_None)
    {
        UE_LOG(LogTemp,Error,TEXT("SLATRO station catalog: %s [%s]"),Why,*Key.ToString());
        return false;
    };
    if (!EventOdds || EventOdds->GetRowNames().Num()!=3) return InvalidStation(TEXT("odds table"));
    for (FName Key:{"ante1","ante2","ante3"})
    {
        const auto* Rate=EventOdds->FindRow<FSlatroEventOddsRow>(Key,TEXT("Station pools"));
        if (!Rate || Rate->Legacy<=0 || Rate->Facility<=0 || Rate->Legacy+Rate->Facility!=100) return InvalidStation(TEXT("group rates"),Key);
    }
    if (!Symbols || !Combos || !Enhancements || !Jokers || !Tickets || !Vouchers || !Blinds || !EventStations) return false;
    for (int32 i=1;i<=BossCount;++i)
    {
        const auto* Row=Blinds->FindRow<FSlatroBlindRow>(BossKeys[i],TEXT("Boss pool"));
        if (!Row || FName(*Row->BossGimmickId)!=BossKeys[i] || Row->BossRule.IsEmpty() || Row->DisplayName.IsEmpty()) return false;
    }
    for (FName Id:{FName("fusion_forge"),FName("upgrade_altar"),FName("gambler_anvil"),FName("dismantle_bench"),
         FName("black_market"),FName("overclock_bench"),FName("scrap_salvage")})
        if (!EventStations->GetRowMap().Contains(Id)) return false;
    for (FName Id:EventStations->GetRowNames())
    {
        const auto* Row=EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("WILD probability"));
        if (!Row || !FMath::IsFinite(Row->WildChance) || Row->WildChance<0.f || Row->WildChance>1.f) return false;
    }
    Textures.Reset();
    CartridgeBounds.Reset();
    auto LoadIcon = [this](const FString& Name)
    {
        Textures.Add(*Name, CatalogItem<UTexture2D>("Textures",Name));
    };
    PanelAtlas=CatalogItem<UTexture2D>("Textures","T_SLATRO_PanelAtlas_6x6");
    LoadIcon(TEXT("T_Cabinet"));
    if (!PanelAtlas || !Textures.FindRef("T_Cabinet")) return false;
    for (int32 i=1;i<=BossCount;++i)
    {
        const FString Name=TEXT("T_Boss_")+BossKeys[i].ToString().ToLower()+TEXT("_512");
        LoadIcon(Name);
        UTexture2D* Icon=Textures.FindRef(*Name);
        if (!Icon || Icon->GetFName()!=FName(*Name)) return false;
#if WITH_EDITOR
        if (!FPlatformProperties::RequiresCookedData())
        {
            if (Icon->Source.GetSizeX()!=512 || Icon->Source.GetSizeY()!=512 || !Icon->AssetImportData ||
                FPaths::GetCleanFilename(Icon->AssetImportData->GetFirstFilename())!=Name+TEXT(".png")) return false;
            continue;
        }
#endif
        if (Icon->GetSizeX()!=512 || Icon->GetSizeY()!=512) return false;
    }
    if (EventStations->GetRowNames().Num()!=19) return InvalidStation(TEXT("row count"));
    for (FName Id:EventStations->GetRowNames())
    {
        const auto& Data=*EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Station"));
        if ((!Facility(Id) && Data.Pool!="legacy") || (Facility(Id) && Data.Pool!="facility") ||
            Data.Weight<1 || Data.Weight>1000 || Data.Boost<0 || Data.Boost>1000) return InvalidStation(TEXT("pool or weight"),Id);
        if (Data.TextureName!=TEXT("T_Event_")+Id.ToString().ToLower()+TEXT("_512")) return InvalidStation(TEXT("texture mapping"),Id);
        LoadIcon(Data.TextureName);
        UTexture2D* Icon=Textures.FindRef(*Data.TextureName);
        if (!Icon || Icon->GetFName()!=FName(*Data.TextureName)) return InvalidStation(TEXT("icon"),Id);
#if WITH_EDITOR
        if (!FPlatformProperties::RequiresCookedData())
        {
            if (Icon->Source.GetSizeX()!=512 || Icon->Source.GetSizeY()!=512 || !Icon->AssetImportData ||
                FPaths::GetCleanFilename(Icon->AssetImportData->GetFirstFilename())!=Data.TextureName+TEXT(".png"))
                return InvalidStation(TEXT("source icon"),Id);
            continue;
        }
#endif
        if (Icon->GetSizeX()!=512 || Icon->GetSizeY()!=512) return InvalidStation(TEXT("cooked icon"),Id);
    }
    for (FName Id : Symbols->GetRowNames()) LoadIcon(Symbol(Id).TextureName);
    const TArray<FName> JokerIds=Jokers->GetRowNames();
    int32 Verified=0;
    for (FName Id : JokerIds)
    {
        const FString Expected=TEXT("T_Joker_")+Id.ToString().ToLower()+TEXT("_512");
        const FString File=Expected+TEXT(".png");
        if (Joker(Id).Tier()==ESlatroRarity::Invalid)
        {
            UE_LOG(LogTemp,Error,TEXT("DT_Jokers[%s] unknown cartridge rarity"),*Id.ToString());
            continue;
        }
        const FString& Name=Joker(Id).TextureName;
        if (!Name.Equals(Expected,ESearchCase::CaseSensitive))
        {
            UE_LOG(LogTemp,Error,TEXT("DT_Jokers[%s] expected %s, got %s"),*Id.ToString(),*Expected,*Name);
            continue;
        }
        LoadIcon(Name);
        UTexture2D* Icon=Textures.FindRef(*Name);
        bool Valid=Icon && Icon->GetName().Equals(Expected,ESearchCase::CaseSensitive);
#if WITH_EDITOR
        if (Valid && !FPlatformProperties::RequiresCookedData())
        {
            const FString Source=FPaths::ProjectDir()/TEXT("Art/Textures")/File;
            Valid=Icon->Source.GetSizeX()==512 && Icon->Source.GetSizeY()==512 &&
                  FPaths::FileExists(Source) && Icon->AssetImportData &&
                  FPaths::GetCleanFilename(Icon->AssetImportData->GetFirstFilename()).Equals(File,ESearchCase::CaseSensitive);
        }
        else
#endif
        {
            Valid=Valid && Icon->GetSizeX()==512 && Icon->GetSizeY()==512;
        }
        if (!Valid)
        {
            UE_LOG(LogTemp,Error,TEXT("DT_Jokers[%s] missing or invalid 512x512 texture %s"),*Id.ToString(),*File);
            continue;
        }
        const FVector4& Bounds=Joker(Id).IconBounds;
        if (!(Bounds.X>=0 && Bounds.Y>=0 && Bounds.Z<=512 && Bounds.W<=512 && Bounds.Z>Bounds.X && Bounds.W>Bounds.Y))
        {
            UE_LOG(LogTemp,Error,TEXT("DT_Jokers[%s] invalid visible bounds"),*Id.ToString());
            continue;
        }
        CartridgeBounds.Add(*Name,Bounds);
        ++Verified;
        UE_LOG(LogTemp,Display,TEXT("SLATRO v8 DT_Jokers[%s] -> %s OK"),*Id.ToString(),*File);
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO v8 DT_Jokers: %d/146 verified (rows=%d)"),Verified,JokerIds.Num());
    if (Verified!=146 || JokerIds.Num()!=146)
    {
        UE_LOG(LogTemp,Error,TEXT("SLATRO v8 requires 146 matching cartridge textures. Run SlatroBake -V146."));
        return false;
    }
    for (FName Id : Tickets->GetRowNames()) LoadIcon(Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Ticket"))->TextureName);
    LoadIcon("T_UI_chip");
    LoadIcon("T_UI_logo");
    if (!ValidateKeywords()) return false;
    Backgrounds.Reset();
    for (const TCHAR* Theme : {TEXT("Normal"),TEXT("Boss"),TEXT("Endless")})
        Backgrounds.Add(CatalogItem<UTexture2D>(TEXT("Textures"),FString::Printf(TEXT("T_BG_Felt_%s_1080p"),Theme)));
    BindDrive();
    ComboOrder = {"jackpot","four","fullhouse","flush","triple","twopair","pair","high"};
    return true;
}

void USlatroGameSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    if (!LoadCatalog())
    {
        UE_LOG(LogTemp, Error, TEXT("SLATRO: missing game data. Run SlatroBake from the editor build."));
        return;
    }
    Dice.GenerateNewSeed();
    bNoSave = FParse::Param(FCommandLine::Get(),TEXT("SlatroTest"));
    bSessionQA=FParse::Param(FCommandLine::Get(),TEXT("SlatroSessionQA"));
    LoadProfile();
    // Initialize the drum window without touching progress on the title screen.
    StartNewRun();
    if (bNoSave) EnterNode(0); // Existing isolated screen probes start inside a battle.
    bAtMenu=!bNoSave;
}

void USlatroGameSubsystem::Deinitialize()
{
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Flow);
    Super::Deinitialize();
}

const FSlatroSymbolRow& USlatroGameSubsystem::Symbol(FName Id) const { return *Symbols->FindRow<FSlatroSymbolRow>(Id,TEXT("Symbol")); }
const FSlatroComboRow& USlatroGameSubsystem::Combo(FName Id) const { return *Combos->FindRow<FSlatroComboRow>(Id,TEXT("Combo")); }
const FSlatroJokerRow& USlatroGameSubsystem::Joker(FName Id) const { return *Jokers->FindRow<FSlatroJokerRow>(Id,TEXT("Cartridge")); }
const FSlatroEnhancementRow& USlatroGameSubsystem::Enhancement(FName Id) const { return *Enhancements->FindRow<FSlatroEnhancementRow>(Id.IsNone()?FName("plain"):Id,TEXT("Enhancement")); }

FReelCell USlatroGameSubsystem::Cell(int32 Reel, int32 Offset) const
{
    const int32 Len=ReelStrips[Reel].Num();
    const int32 At=(ReelIndices[Reel]+Offset%Len+Len)%Len;
    FReelCell Result=BossFace(Reel,At,ReelStrips[Reel][At]);
    if (Offset) return Result;
    if (const auto* Copy=Copies.Find(Reel))
    {
        Result.SymbolId=Copy->SymbolId;
        Result.EnhancementId=Copy->EnhancementId;
    }
    if (Result.bWild)
        if (const FName* Choice=WildSelections.Find(WildKey(Reel))) Result.SymbolId=*Choice;
    return Result;
}

bool USlatroGameSubsystem::CanChooseWild(int32 Reel) const
{
    return !bLinking && Phase==PhaseType::Nudging && !bAtMenu && !Busy() && !Machine.IsDispatching() &&
        ReelIndices.IsValidIndex(Reel) && ReelStrips.IsValidIndex(Reel) &&
        ReelStrips[Reel].IsValidIndex(ReelIndices[Reel]) && ReelStrips[Reel][ReelIndices[Reel]].bWild;
}

bool USlatroGameSubsystem::ChooseWild(int32 Reel,FName SymbolId)
{
    if (!CanChooseWild(Reel) || (!SymbolId.IsNone() && !Symbols->GetRowMap().Contains(SymbolId))) return false;
    const FReelCell Before=Cell(Reel);
    const int32 Key=WildKey(Reel);
    const auto* Copy=Copies.Find(Reel);
    const int32 At=ReelIndices[Reel];
    const FName Natural=Copy?Copy->SymbolId:BossFace(Reel,At,ReelStrips[Reel][At]).SymbolId;
    if (SymbolId.IsNone()) SymbolId=Natural;
    if (Before.SymbolId==SymbolId) return false;
    if (SymbolId==Natural) WildSelections.Remove(Key);
    else WildSelections.Add(Key,SymbolId);
    CommitCell(ESlatroCause::WildSelection,Reel,ReelIndices[Reel],Before,Cell(Reel),Machine.Snapshot().SpinId,SymbolId);
    ShowPreview();
    SaveRun();
    OnStateChanged.Broadcast();
    return true;
}

TArray<FReelCell> USlatroGameSubsystem::GetVisible3x5Grid() const
{
    TArray<FReelCell> Result;
    for (int y=-1; y<=1; ++y) for (int x=0;x<5;++x) Result.Add(Cell(x,y));
    return Result;
}

double USlatroGameSubsystem::ComputeTargetScore(int32 InAnte, int32 BlindInAnte) const
{
    if (InAnte<1 || BlindInAnte<0 || BlindInAnte>2) return 0;
    if (InAnte<=3)
    {
        const FName Id(*FString::Printf(TEXT("Ante%d_%d"),InAnte,BlindInAnte+1));
        return Blinds->FindRow<FSlatroBlindRow>(Id,TEXT("Target"))->TargetScore;
    }
    // Keep the raw target for comparisons. Percentages and 33/10 avoid
    // rounding a whole-point threshold up by one ULP in early endless play.
    const double A=double(InAnte-4);
    constexpr double Percent[]={100.,165.,230.};
    const double Initial=1250.*Percent[BlindInAnte];
    const double Power=A*(A-1.)*.5;
    const double Limit=TNumericLimits<double>::Max();
    if (A*FMath::Loge(3.3)+Power*FMath::Loge(1.28)>=FMath::Loge(Limit/Initial)) return Limit;
    const double Target=Initial*FMath::Pow(33.,A)/FMath::Pow(10.,A)*FMath::Pow(1.28,Power);
    return FMath::IsFinite(Target)?Target:Limit;
}

int32 USlatroGameSubsystem::ComputeBlindReward(int32 InAnte, int32 BlindInAnte) const
{
    if (InAnte<1 || BlindInAnte<0 || BlindInAnte>2) return 0;
    if (InAnte<=3)
    {
        const FName Id(*FString::Printf(TEXT("Ante%d_%d"),InAnte,BlindInAnte+1));
        return Blinds->FindRow<FSlatroBlindRow>(Id,TEXT("Reward"))->RewardGold;
    }
    constexpr int32 Extra[]={0,3,5};
    return int32(FMath::Min<int64>(MAX_int32,7+int64(InAnte-4)*2+Extra[BlindInAnte]));
}

double USlatroGameSubsystem::ExpectedSamples(int32 Meter)
{
    // Cubic smoothstep. Keep the original guarantee at 60 and the four-stop ceiling.
    const double X=FMath::Clamp(Meter/60.,0.,1.);
    return 2.+2.*X*X*(3.-2.*X);
}

int32 USlatroGameSubsystem::LuckScore(const TArray<int32>& Positions) const
{
    TMap<FName,int32> Counts;
    int32 Same=0,Enhanced=0,Near=0;
    for (int32 r=0;r<5;++r)
    {
        const auto& F=ReelStrips[r][Positions[r]];
        Same=FMath::Max(Same,++Counts.FindOrAdd(F.SymbolId));
        Enhanced+=!F.EnhancementId.IsNone();
    }
    for (int32 r=0;r<5;++r)
    {
        const auto& Strip=ReelStrips[r];
        const int32 I=Positions[r], Len=Strip.Num();
        if (Counts.FindRef(Strip[(I+Len-1)%Len].SymbolId)>=2 || Counts.FindRef(Strip[(I+1)%Len].SymbolId)>=2) ++Near;
    }
    return Same*10+Near*3+Enhanced*2;
}

void USlatroGameSubsystem::ChooseStops()
{
    WildSelections.Reset();
    const double Mean=ExpectedSamples(LuckMeter);
    SampleCount=int32(Mean);
    if(Mean>SampleCount && Dice.FRand()<Mean-SampleCount) ++SampleCount;
    SampleCount+=ExtraSamples;
    ExtraSamples=0;
    int32 Best=-1;
    TArray<int32> Candidate;
    Candidate.SetNum(5);
    for(int32 n=0;n<SampleCount;++n)
    {
        for(int32 r=0;r<5;++r) Candidate[r]=(HeldThisSpin & (1<<r))?PreviousStops[r]:Dice.RandRange(0,ReelStrips[r].Num()-1);
        const int32 Value=LuckScore(Candidate);
        if (Value>Best) { Best=Value; ReelIndices=Candidate; }
    }
    // Bonuses for enhanced and neighbouring cells do not change the actual hand.
    Copies.Reset();
    const int32 Rank=ComboOrder.IndexOfByKey(EvaluatePayline());
    LuckMeter=FMath::Clamp(LuckMeter+((Rank>=0 && Rank<=ComboOrder.IndexOfByKey(FName("triple")))?-25:35),0,100);
}

void USlatroGameSubsystem::RecordResult(bool Won)
{
    ++Records.Attempts.FindOrAdd(BlindIndex);
    if (Won) ++Records.Wins.FindOrAdd(BlindIndex);
    if (bNoSave) return;
    bDirty=true;
    if (!bSaving) SaveRecords();
}

void USlatroGameSubsystem::StartNewRun()
{
    if (Machine.IsDispatching()) return;
    Machine.State=FSlatroMachineState{};
    Energy=FSlatroEnergy{};
    Drive=FSlatroDrive{};
    HeldThisSpin=0;
    Gears=FSlatroGearTrain{};
    MovedMask=CopiedStops=0;
    GambleUses=Interest=0; bLastAnvilCursed=false;
    FreeAdds=FreeCuts=0;
    Gold=6;
    LuckMeter=20;
    RunBest=RunSpins=SampleCount=0;
    ComboOffers.Reset(); ModOffers.Reset();
    MaxBagSlots=MaxStashSlots=4;
    MaxSpins=MaxNudges=4;
    Cleared=ExtraChips=ExtraMult=0;
    AltarUseCount=Payout=Cursor=0;
    bDismantled=bOverkill=false;
    OwnedTickets.Reset(); OwnedVouchers.Reset(); ActiveBag.Reset(); BaySlots.Reset();
    StorageStash.Reset(); StashSlots.Reset();
    ComboLevels.Reset(); JokerUpgradePurchases.Reset();
    ActiveEventStations.Reset(); StationStock.Reset(); bLegacyGear=false; Offers.Reset();
    for (FName Id: ComboOrder) ComboLevels.Add(Id,1);
    ReelStrips.Reset();
    ReelIndices.Init(0,5);
    // A legible opening spread, then independent permutations on every run.
    const FName Opening[5][3] = {
        {"bell","cherry","diamond"}, {"clover","lemon","seven"}, {"diamond","seven","bell"},
        {"cherry","crown","lemon"}, {"lemon","bell","clover"}
    };
    for (int r=0;r<5;r++)
    {
        TArray<FName> Pool={"cherry","cherry","cherry","lemon","lemon","bell","bell","clover","clover","diamond","crown","seven"};
        auto& Strip = ReelStrips.AddDefaulted_GetRef();
        Strip.SetNum(12);
        for (int i=0;i<3;i++)
        {
            Strip[(i+11)%12].SymbolId=Opening[r][i];
            Pool.RemoveSingle(Opening[r][i]);
        }
        for (int i=2; i<=10; ++i)
        {
            int Pick=Dice.RandRange(0,Pool.Num()-1);
            Strip[i].SymbolId=Pool[Pick];
            Pool.RemoveAtSwap(Pick);
        }
    }
    ReserveTickets.Reset();
    BossDeck.Reset(); BossCycle=INDEX_NONE; BossBase=0; Circuit={};
    PendingSpinPenalty=0;
    OpenMap(1);
}

const FSlatroBlindRow& USlatroGameSubsystem::BossRow(Gimmick Kind) const
{
    return *Blinds->FindRow<FSlatroBlindRow>(BossKeys[int32(Kind)],TEXT("Boss"));
}

bool USlatroGameSubsystem::DisabledCard(int32 Slot) const
{
    return Boss==Gimmick::HighVoltage && ActiveBag.Num()>1 && Slot==ActiveBag.Num()-1;
}

bool USlatroGameSubsystem::LockedForNudge(int32 Reel) const
{
    return Boss==Gimmick::LockedReel && Reel==2;
}

bool USlatroGameSubsystem::Noisy(int32 Reel) const
{
    return Boss==Gimmick::StaticNoise && NoiseReel!=INDEX_NONE && Reel==NoiseReel;
}

void USlatroGameSubsystem::RollNoise()
{
    NoiseReel=Boss==Gimmick::StaticNoise?Dice.RandRange(0,4):INDEX_NONE;
}

void USlatroGameSubsystem::StartBlind(int32 Index)
{
    if (Machine.IsDispatching() || Index<0) return;
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Flow);
    WildSelections.Reset();
    BlindIndex=Index;
    Ante=Index/3+1;
    const int B=Index%3;
    const FName Id(*FString::Printf(TEXT("Ante%d_%d"),FMath::Min(3,Ante),B+1));
    auto& Data=*Blinds->FindRow<FSlatroBlindRow>(Id,TEXT("Blind"));
    Circuit={};
    BlindReward=ComputeBlindReward(Ante,B);
    BossTicket=NAME_None;
    if (Index>0) for (int r=0;r<5;++r) ReelIndices[r]=Dice.RandRange(0,ReelStrips[r].Num()-1);
    BlindName=Data.DisplayName;
    Boss=Gimmick::None;
    BossText.Reset();
    PrepareBossDeck(Dice.GetCurrentSeed());
    NoiseReel=INDEX_NONE;
    if (B==2)
    {
        Boss=UpcomingBoss();
        const auto& Row=BossRow(Boss);
        BlindName=Row.DisplayName;
        BossText=Row.BossRule;
    }
    TargetScore=EncounterTarget(Ante,B,Boss);
    if (Boss==Gimmick::Clutch || Boss==Gimmick::Overdrive)
    {
        Circuit.Link=Gears.Links.IndexOfByPredicate([](const auto& L){return L.Kind!=ESlatroGear::None;});
        if (Circuit.Link==INDEX_NONE) Circuit.Link=1;
    }
    SpinsLeft=FMath::Max(1,MaxSpins-(Boss==Gimmick::LessSpin?1:0)-PendingSpinPenalty);
    PendingSpinPenalty=0;
    NudgesLeft=MaxNudges-(Boss==Gimmick::HeavyLever?1:0);
    Drive=FSlatroDrive{};
    HeldThisSpin=0;
    LastHandId=NAME_None;
    NudgesThisSpin=UsedNudges=ScoredSpinsThisRound=0;
    NextNudge=0;
    LastGain=RoundScore=0;
    Boost=1;
    Hand=NAME_None;
    ResetPlayback(); Copies.Reset(); Notice.Reset(); Display=FScoringStep();
    Machine.Dispatch(*this,{ESlatroHook::BlindStarted,ESlatroCause::Blind});
    ChangePhase(PhaseType::Ready);
    UpdateRecords();
}

void USlatroGameSubsystem::ChangePhase(PhaseType Next)
{
    Phase=Next;
    OnPhaseChanged.Broadcast(Phase);
    OnStateChanged.Broadcast();
    if(!bAtMenu && !bNoSave)
    {
        if(Next==PhaseType::GameOver) DeleteRun();
        else if(Next!=PhaseType::Spinning && Next!=PhaseType::Scoring) SaveRun();
    }
}

bool USlatroGameSubsystem::Tell(const FString& Message, bool Result)
{
    if (Result && (Phase==PhaseType::Nudging || Phase==PhaseType::Ready)) SanitizeControls();
    Notice=Message;
    NoticeUntil=FPlatformTime::Seconds()+2.6;
    OnStateChanged.Broadcast();
    if(Result) SaveRun();
    return Result;
}

bool USlatroGameSubsystem::Spin()
{
    if (Machine.IsDispatching() || Phase!=PhaseType::Ready || SpinsLeft<=0) return false;
    StartDriveSpin();
    Machine.Dispatch(*this,{ESlatroHook::BeforeSpin,ESlatroCause::Lever,Machine.State.BlindId});
    PreviousStops=ReelIndices;
    PreviousFaces.Reset(5);
    for (int32 R=0;R<5;++R) PreviousFaces.Add(Cell(R));
    --SpinsLeft;
    NudgesThisSpin=0;
    ++RunSpins;
    BeginBossSpin();
    ChooseStops();
    CopyGearStops();
    FinishBossStops();
    RollNoise();
    Copies.Reset(); ResetPlayback(); Notice.Reset(); Hand=NAME_None; Display=FScoringStep();
    LastGain=0;
    ChangePhase(PhaseType::Spinning);
    if (auto* World=GetWorld()) World->GetTimerManager().SetTimer(Flow,this,&USlatroGameSubsystem::FinishSpin,1.36f/Speed,false);
    else FinishSpin(); // Worldless commandlet runs have no timer manager.
    return true;
}

void USlatroGameSubsystem::FinishSpin()
{
    if (Phase!=PhaseType::Spinning || Machine.IsDispatching()) return;
    for (int32 R=0;R<5;++R)
    {
        if (HeldThisSpin & (1<<R)) continue;
        // One physical stop per reel, even after a full turn to the same index.
        FSlatroMachineEvent Move(ESlatroHook::ReelMoved,ESlatroCause::Lever,Machine.State.SpinId);
        Move.Reel=R;
        Move.From=PreviousStops[R];
        Move.To=ReelIndices[R];
        Move.Before=PreviousFaces[R];
        Move.After=Cell(R);
        if (CopiedStops & (1<<R))
        {
            Move.Link=Move.SourceReel=R-1;
            Move.Gear=ESlatroGear::Replica;
            Move.Cause=ESlatroCause::Gear;
            Move.Hook=ESlatroHook::GearLinked;
            Move.Root=Move.Parent=Machine.Dispatch(*this,Move);
            Move.Hook=ESlatroHook::ReelMoved;
        }
        const uint64 Stop=Machine.Dispatch(*this,Move);
        CommitCell(Move.Cause,R,Move.To,Move.Before,Move.After,Stop,NAME_None,Stop);
    }
    FSlatroMachineEvent End(ESlatroHook::SpinEnded,ESlatroCause::Lever,Machine.State.SpinId);
    End.Detail=EvaluatePayline();
    Machine.Dispatch(*this,End);
    HeldThisSpin=0;
    ShowPreview();
    ChangePhase(PhaseType::Nudging);
}

bool USlatroGameSubsystem::CanNudge(int32 Reel) const
{
    return !bLinking && !Machine.IsDispatching() && Phase==PhaseType::Nudging && Reel>=0 && Reel<5 && !LockedForNudge(Reel) && (NudgesLeft>0 || FreeNudge());
}

bool USlatroGameSubsystem::UseTicket(int32 Index)
{
    if (Machine.IsDispatching() || !OwnedTickets.IsValidIndex(Index)) return false;
    const FName Id=OwnedTickets[Index];
    const bool Early=Phase==PhaseType::Ready && (Id=="golden_lever" || Id=="nudge_battery");
    if (!Early && Phase!=PhaseType::Nudging) return Tell(TEXT("스핀 후 정산 전에 사용할 수 있습니다"));
    FReelCell Before[5];
    for (int32 R=0;R<5;++R) Before[R]=Cell(R);
    if (Id=="nudge_battery")
    {
        NudgesLeft+=3;
    }
    else if (Id=="golden_lever") Boost*=2;
    else if (Id=="clone_center")
    {
        auto Copy=Cell(2);
        Copy.bWild=false; // Copy the resolved face, never the physical modification.
        for (int32 R:{1,3})
        {
            WildSelections.Remove(WildKey(R));
            Copies.Add(R,Copy);
        }
    }
    else
    {
        int R=Dice.RandRange(0,4);
        const FName Enh=Id=="poly_beam"?"poly":"gold";
        ReelStrips[R][ReelIndices[R]].EnhancementId=Enh;
        Copies.Remove(R);
        if (Id=="midas_ticket") Gold+=4;
    }
    OwnedTickets.RemoveAt(Index);
    if (!ReserveTickets.IsEmpty())
    {
        OwnedTickets.Add(ReserveTickets[0]);
        ReserveTickets.RemoveAt(0);
    }
    for (int32 R=0;R<5;++R)
        CommitCell(ESlatroCause::Ticket,R,ReelIndices[R],Before[R],Cell(R),Machine.State.SpinId,Id);
    if (!Early) ShowPreview();
    return Tell(Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Use"))->DisplayName+TEXT(" 사용"),true);
}

void USlatroGameSubsystem::UpdateRecords()
{
    if (bNoSave) return;
    if(bAtMenu) return;
    if (LastGain<=Records.BestSpinScore && Ante<=Records.BestAnte && Cleared<=Records.BestBlindsCleared) return;
    Records.BestAnte=FMath::Max(Ante,Records.BestAnte);
    Records.BestBlindsCleared=FMath::Max(Cleared,Records.BestBlindsCleared);
    if(LastGain>Records.BestSpinScore) {Records.BestSpinScore=LastGain; Records.bLegacySaturated=false;}
    bDirty=true;
    if (!bSaving) SaveRecords();
}

void USlatroGameSubsystem::SaveRecords()
{
    auto* Data=NewObject<USlatroSaveGame>();
    Data->FormatVersion=2;
    Data->Records=Records;
    bDirty=false;
    bSaving=true;
    FAsyncSaveGameToSlotDelegate Done;
    Done.BindWeakLambda(this,[this](const FString&, int32, bool Success)
    {
        bSaving=false;
        if (!Success) Tell(TEXT("기록을 저장하지 못했습니다"));
        if (bDirty) SaveRecords();
    });
    UGameplayStatics::AsyncSaveGameToSlot(Data,Slot(TEXT("HighScore")),0,Done);
}


