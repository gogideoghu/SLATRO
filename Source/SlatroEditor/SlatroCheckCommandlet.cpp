#include "SlatroCheckCommandlet.h"
#include "SlatroGameSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "SlatroAudioFXSubsystem.h"
#include "Sound/SoundWave.h"

int32 USlatroCheckCommandlet::Main(const FString& Params)
{
    using P=ESlatroGamePhase;
    auto* Instance=NewObject<UGameInstance>();
    auto& G=*NewObject<USlatroGameSubsystem>(Instance);
    G.bNoSave=true;
    G.Dice.Initialize(1337);
    if (!G.LoadCatalog()) return 1;
    int Count=0,Failed=0;
    auto Test=[&](bool Passed,const FString& Name)
    {
        ++Count;
        if (!Passed)
        {
            ++Failed;
            UE_LOG(LogTemp,Error,TEXT("FAILED: %s"),*Name);
        }
    };
    G.StartNewRun();
    Test(G.Textures.Num()==50 && G.Jokers->GetRowNames().Num()==36,TEXT("asset inventory"));
    for (const auto& Tex:G.Textures)
        Test(IsValid(Tex.Value) && Tex.Value->Source.GetSizeX()==512 && Tex.Value->Source.GetSizeY()==512,Tex.Key.ToString());
    Test(G.Backgrounds.Num()==3,TEXT("three felt backgrounds"));
    for (const auto& BG:G.Backgrounds)
        Test(IsValid(BG) && BG->Source.GetSizeX()==1920 && BG->Source.GetSizeY()==1080,TEXT("1080p felt image"));
    const auto* Atlas=LoadObject<UTexture2D>(nullptr,TEXT("/Game/SLATRO/Textures/T_SLATRO_SpriteAtlas_6x6.T_SLATRO_SpriteAtlas_6x6"));
    Test(Atlas && Atlas->Source.GetSizeX()==1536 && Atlas->Source.GetSizeY()==1536,TEXT("6x6 sprite atlas"));
    Test(int32(ESlatroSfx::Count)==32,TEXT("32 supplied sound effects"));
    for (int32 i=0;i<int32(ESlatroSfx::Count);++i)
    {
        auto* Wave=USlatroAudioFXSubsystem::LoadEffect(ESlatroSfx(i));
        Test(Wave && Wave->NumChannels==1 && Wave->GetImportedSampleRate()==44100 &&
             Wave->Duration>0.f && !Wave->bLooping && Wave->RawData.HasPayloadData(),
             USlatroAudioFXSubsystem::EffectName(ESlatroSfx(i)));
    }
    Test(G.GetVisible3x5Grid().Num()==15 && G.Gold==6 && G.NudgesLeft==4 && G.SpinsLeft==4,TEXT("initial state"));
    for (const auto& Strip:G.ReelStrips) Test(Strip.Num()==12,TEXT("strip length"));
    const int64 Targets[]={650,1350,2500,4800,9500,18000,32000,62000,115000,210000,325000,475000,755000,1150000,1700000};
    for (int i=0;i<UE_ARRAY_COUNT(Targets);i++) Test(G.ComputeTargetScore(1+i/3,i%3)==Targets[i],TEXT("blind curve"));
    Test(G.ComputeTargetScore(20,2)>double(MAX_int64) && FMath::IsFinite(G.ComputeTargetScore(100,2)),TEXT("double targets"));
    double Prior=0;
    for(int Meter=0;Meter<=100;++Meter)
    {
        const double M=G.ExpectedSamples(Meter);
        Test(M>=2 && M<=4 && M>=Prior,TEXT("smoothstep monotone bounds"));
        Prior=M;
    }
    Test(G.ExpectedSamples(0)==2 && G.ExpectedSamples(15)==2.3125 && G.ExpectedSamples(30)==3 &&
        G.ExpectedSamples(45)==3.6875 && G.ExpectedSamples(60)==4,TEXT("S curve quartiles"));
    for(int Meter:{0,15,30,45,60,100})
    {
        int Sum=0; G.Dice.Initialize(7123);
        for(int Trial=0;Trial<2000;Trial++)
        {
            G.LuckMeter=Meter;
            G.ChooseStops();
            Sum+=G.SampleCount;
        }
        const double Mean=Sum/2000.;
        UE_LOG(LogTemp,Display,TEXT("SLATRO LUCK meter=%d mean=%.4f target=%.4f"),Meter,Mean,G.ExpectedSamples(Meter));
        Test(FMath::Abs(Mean-G.ExpectedSamples(Meter))<.04,TEXT("seeded candidate mean"));
    }
    G.StartBlind(2); Test(G.NudgesLeft==3,TEXT("heavy lever"));
    G.StartBlind(8); Test(G.SpinsLeft==3,TEXT("short round"));
    G.StartBlind(11); Test(G.Boss==ESlatroBossGimmick::TaxMan,TEXT("tax round"));
    G.StartBlind(14); Test(G.Boss==ESlatroBossGimmick::EdgeLock,TEXT("edge round"));
    auto Line=[&](TArray<FName> Symbols)
    {
        G.ReelIndices.Init(0,5);
        for(int r=0;r<5;++r)
        {
            G.ReelStrips[r][0].SymbolId=Symbols[r];
            G.ReelStrips[r][0].EnhancementId=NAME_None;
        }
    };
    auto Same=[&](FName Id){Line({Id,Id,Id,Id,Id});};
    auto Pair=[&](){Line({"lemon","lemon","seven","cherry","diamond"});};
    auto Flush=[&](){Line({"bell","bell","lemon","lemon","crown"});};
    auto High=[&](){Line({"cherry","bell","diamond","clover","seven"});};
    auto Begin=[&](FName Id,int Level=1)
    {
        G.StartNewRun();
        Same("lemon");
        G.AddCard(Id);
        G.ActiveBag[0].Abilities[0].Level=Level;
    };
    auto Expect=[&](double Chips,double Mult,int Money=6)
    {
        G.BuildQueue();
        const auto& S=G.Queue.Last();
        Test(FMath::Abs(Chips-S.Chips)<.001 && FMath::Abs(Mult-S.Mult)<.001 && S.Money==Money,
            FString::Printf(TEXT("%s %s got %.3f x %.3f $%d expected %.3f x %.3f $%d"),*G.Hand.ToString(),
                *S.Caption,S.Chips,S.Mult,S.Money,Chips,Mult,Money));
    };
    G.StartNewRun();
    High(); Expect(50,1);
    Pair(); Expect(44,2);
    Line({"lemon","lemon","seven","seven","diamond"}); Expect(139,3);
    Line({"lemon","lemon","lemon","seven","diamond"}); Expect(86,4);
    Flush(); Expect(148,5);
    Line({"lemon","lemon","lemon","bell","bell"}); Expect(148,6);
    Line({"lemon","lemon","lemon","lemon","diamond"}); Expect(158,8);
    Same("lemon"); Expect(240,12);
    const double Power[]={1,2.35,3.55,4.45,5.4,5.79350288425444,6.09544826719043,6.35,6.5742645786248,6.77701525564402};
    for (int i=0;i<10;++i)
    {
        Test(FMath::Abs(G.EffectiveLevel(i+1)-Power[i])<.001,TEXT("level curve"));
        Begin("classic",i+1); Expect(240,12+4*Power[i]);
        Begin("lemon_battery",i+1); Pair(); Expect(44,2+10*Power[i]);
        Begin("diamond_cut",i+1); Same("diamond"); Expect(310+160*Power[i],12,11);
    }
    for (FName Id:G.Jokers->GetRowNames())
    {
        auto J=G.CreateJokerInstance(Id);
        Test(J.InstanceUid.IsValid() && J.Abilities.Num()==1 && J.Abilities[0].JokerId==Id,Id.ToString());
        for(int i=1;i<=10;++i)
        {
            const FString Desc=G.Describe(Id,i);
            Test(!Desc.IsEmpty() && !Desc.Contains(TEXT("{")),Id.ToString());
        }
    }
    Begin("cherry_pop"); Same("cherry"); Expect(230,32);
    Begin("golden_bell"); Expect(350,12);
    Begin("lucky_seven"); High(); Expect(50,1.4);
    Begin("clover_luck"); Same("clover"); Expect(380,27);
    Begin("nudge_master"); G.UsedNudges=3; Expect(240,21);
    Begin("miser"); Expect(340,12);
    Begin("last_stand"); Expect(240,12); G.SpinsLeft=0; Expect(240,22.8);
    Begin("pair_boost"); Pair(); Expect(44,10);
    Begin("triple_crown"); Expect(240,19.8);
    Begin("golden_touch"); Expect(258,12);
    Begin("center_amp",2); Expect(264,12); Pair(); Expect(44,2);
    Begin("rainbow"); High(); Expect(50,11);
    Begin("high_roller"); Expect(240,18.6);
    Begin("spin_addict"); Expect(240,16); Expect(240,20);
    Begin("blueprint",2); G.AddCard("classic"); Expect(240,24);
    Begin("chain_reactor",10); Expect(600,12);
    Begin("compound_wizard"); Expect(240,16.2); Expect(240,18);
    Begin("neon_overdrive"); Expect(240,14.2);
    Begin("midas_touch"); G.ReelStrips[0][0].EnhancementId="gold"; Expect(240,16.8,9);
    Begin("all_in_jackpot"); Expect(240,36,12);
    Begin("glass_alchemist"); G.ReelStrips[0][0].EnhancementId="glass"; Expect(240,36);
    Begin("symmetry_mirror"); Expect(240,21);
    Begin("stash_hoarder"); G.StorageStash.Add(G.CreateJokerInstance("classic")); Expect(265,15);
    Begin("fusion_reactor"); G.ActiveBag[0].Abilities.Add(G.CreateJokerInstance("edge_sniper").Abilities[0]); Expect(300,16.2);
    Begin("curse_eater"); G.ActiveBag[0].bIsCursed=true; Expect(240,19.8,5);
    Begin("debt_collector"); G.Gold=5; Expect(240,17.4,5);
    Begin("crown_tax"); Same("crown"); Expect(480,12,11);
    Begin("flush_painter"); Flush(); Expect(148,8.8);
    Begin("edge_sniper"); Expect(300,12);
    Begin("minimalist"); Expect(240,26.4);
    Begin("first_strike"); Expect(275,19); Expect(240,12);
    Begin("foil_smith"); G.ReelStrips[1][0].EnhancementId="mult"; Expect(265,20);
    Begin("vampire_reel"); Pair(); G.ReelStrips[3][0].EnhancementId="foil"; Expect(44,2.3);
    Begin("cherry_pop"); Same("cherry"); G.Boss=ESlatroBossGimmick::NoCherry; Expect(180,12);
    Begin("lemon_battery"); G.Boss=ESlatroBossGimmick::EdgeLock; Expect(216,27); Expect(240,37);
    G.Boss=ESlatroBossGimmick::TaxMan; Expect(240,37,4);
    G.StartNewRun();
    Test(!G.EditReel(0,0,"replace","lemon"),TEXT("editing outside shop"));
    G.Phase=P::HubShopAndEvents;
    G.Gold=1000;
    G.AddCard("lemon_battery");
    Test(G.EditReel(0,0,"enhance","foil") && G.EditReel(0,0,"replace","lemon") && G.Gold==994,TEXT("custom lemon"));
    Test(G.Cell(0).EnhancementId=="foil" && G.Cell(1).SymbolId=="lemon",TEXT("retain foil"));
    Expect(74,12,994);
    G.AddCard("foil_smith"); Expect(99,16,994);
    Test(!G.EditReel(0,0,"replace","lemon") && !G.EditReel(0,0,"replace","invalid") &&
        !G.EditReel(-1,0,"add","bell") && !G.EditReel(0,12,"cut",NAME_None) && G.Gold==994,TEXT("reject unsafe edits"));
    for(int r=0;r<5;++r)
    {
        Test(G.EditReel(r,11,"enhance","gold"),TEXT("select last cell"));
        for(FName Id:G.Symbols->GetRowNames())
        {
            if(G.ReelStrips[r][11].SymbolId==Id) continue;
            Test(G.EditReel(r,11,"replace",Id) && G.Cell(r,-1).SymbolId==Id &&
                G.Cell(r,-1).EnhancementId=="gold" && G.ReelStrips[r].Num()==12,Id.ToString());
        }
    }
    G.ReelIndices[2]=6;
    FName Original=G.Cell(2).SymbolId;
    Test(G.EditReel(2,3,"add","clover") && G.ReelStrips[2][4].SymbolId=="clover" &&
        G.ReelIndices[2]==7 && G.Cell(2).SymbolId==Original,TEXT("insert in selected gap"));
    Test(G.EditReel(2,4,"cut",NAME_None) && G.ReelIndices[2]==6 && G.Cell(2).SymbolId==Original,TEXT("remove same slot"));
    G.ModOffers={"compress","diamond_pack"};
    Test(G.BuyMod(0) && G.BuyMod(1) && !G.BuyMod(0),TEXT("single purchase"));
    G.GenerateHubOffers(true);
    Test(G.FreeCuts==5 && G.FreeAdds==2,TEXT("unused credits carry over"));
    int Paid=G.Gold;
    for(int i=0;i<5;++i) Test(G.EditReel(1,0,"cut",NAME_None),TEXT("free cut"));
    for(int i=0;i<2;++i) Test(G.EditReel(4,11,"add","lemon"),TEXT("free lemon insertion"));
    Test(G.Gold==Paid && G.FreeCuts==0 && G.FreeAdds==0,TEXT("edit credit balance"));
    G.EditReel(1,0,"cut",NAME_None); G.EditReel(1,0,"cut",NAME_None);
    Test(!G.EditReel(1,0,"cut",NAME_None) && G.ReelStrips[1].Num()==5,TEXT("minimum length"));
    G.Gold=0; Test(!G.EditReel(4,0,"add","lemon") && G.ReelStrips[4].Num()==14,TEXT("no funds"));
    G.StartBlind(1);
    Test(G.ReelStrips[4][12].SymbolId=="lemon" && G.ReelStrips[0][0].EnhancementId=="foil",TEXT("persistent custom strip"));
    G.ReelIndices.Init(0,5); G.Phase=P::Nudging;
    Test(G.NudgeReel(1,-1) && G.ReelIndices[1]==4,TEXT("short nudge wrap"));
    G.Phase=P::HubShopAndEvents; G.Gold=1000;
    while(G.ReelStrips[4].Num()<20 && G.EditReel(4,0,"add","cherry")) {}
    Test(G.ReelStrips[4].Num()==20 && !G.EditReel(4,0,"add","seven"),TEXT("maximum length"));
    Test(G.StationCost("fusion_forge")==3,TEXT("forge cost"));
    G.Phase=P::Ready;
    G.LuckMeter=60; G.ChooseStops(); Test(G.SampleCount==4,TEXT("luck samples"));
    for(int i=0;i<200;++i)
    {
        G.ChooseStops();
        Test(G.SampleCount>=2 && G.SampleCount<=4 && G.GetVisible3x5Grid().Num()==15,TEXT("variable length stops"));
    }
    const FName WeakSymbols[]={"lemon","lemon","cherry","cherry","diamond"};
    for(int i=0;i<5;i++) for(auto& Face:G.ReelStrips[i]) {Face.SymbolId=WeakSymbols[i]; Face.EnhancementId="gold";}
    G.LuckMeter=20; G.ChooseStops();
    Test(G.LuckMeter==55 && G.EvaluatePayline()=="twopair",TEXT("luck ignores neighbor and enhancement bonuses"));
    for(auto& Face:G.ReelStrips[4]) Face.SymbolId="cherry";
    G.ChooseStops();
    Test(G.LuckMeter==30 && G.EvaluatePayline()=="fullhouse",TEXT("luck drops after strong hand"));
    G.StartNewRun(); Test(G.ReelStrips[4].Num()==12 && G.Cell(0).SymbolId=="cherry",TEXT("new run reset"));
    G.OwnedTickets={"nudge_battery","golden_lever"};
    Test(G.UseTicket(0) && G.UseTicket(0) && G.NudgesLeft==7 && G.Boost==2,TEXT("early ticket"));
    Pair(); Expect(88,2);
    G.StartNewRun(); G.RoundScore=G.TargetScore; G.SpinsLeft=2; G.Gold=32; G.FinishScore();
    Test(G.Gold==45 && G.Payout==13 && G.Interest==5 && G.Records.Wins.FindRef(0)==1,TEXT("prize breakdown"));
    Test(G.Offers.Num()==7 && G.ComboOffers.Num()==2 && G.ModOffers.Num()==2 &&
        (G.ActiveEventStations.Contains("fusion_forge") || G.ActiveEventStations.Contains("upgrade_altar")),TEXT("shop stock"));
    Test(G.Reroll() && G.Reroll() && G.Gold==40,TEXT("increasing reroll"));
    G.Offers[0]="classic"; G.Offers[1]="classic";
    Test(G.Buy(0) && G.OfferPrice(1)==7 && G.Buy(1) && G.UpgradeLevel("classic")==2,TEXT("dupe price"));
    G.OwnedVouchers.Add("vip_discount"); Test(G.Price(8)==6 && G.EditCost("replace","bell")==2,TEXT("discount"));
    G.StartNewRun(); G.Phase=P::HubShopAndEvents; G.Gold=60;
    G.ActiveEventStations={"fusion_forge","upgrade_altar","gambler_anvil","dismantle_bench"};
    G.AddCard("blueprint");
    FGuid Wizard=G.AddCard("compound_wizard"), Vampire=G.AddCard("vampire_reel");
    G.FindCard(Vampire)->Abilities[0].Level=2;
    Test(G.UseFusionForge(Wizard,Vampire) && G.ActiveBag.Num()==2 && G.FindCard(Wizard)->IsFused(),TEXT("forge growth pair"));
    G.ReelStrips[0][0].EnhancementId="foil"; G.BuildQueue();
    const auto& Ab=G.ActiveBag[1].Abilities;
    Test(FMath::Abs(Ab[0].StoredMult-1.35)<.001 && FMath::Abs(Ab[1].StoredMult-1.35)<.001,TEXT("blueprint grows once"));
    Test(G.UseFusionForge(Wizard,G.AddCard("lemon_battery")) && G.FindCard(Wizard)->Abilities.Num()==3,TEXT("third ability"));
    Test(!G.UseFusionForge(Wizard,G.AddCard("classic")),TEXT("fourth ability rejected"));
    Test(G.UseUpgradeAltar(Wizard) && G.StationCost("upgrade_altar")==7 && G.FindCard(Wizard)->Abilities[1].Level==3,TEXT("altar"));
    Test(G.UseGamblersAnvil(Wizard) && G.StationCost("gambler_anvil")==4,TEXT("anvil"));
    G.FindCard(Wizard)->bIsCursed=true;
    Test(!G.Sell(Wizard) && G.UseDismantleBench(Wizard,false) && G.ComboLevels["high"]==2 &&
        !G.UseDismantleBench(G.ActiveBag[0].InstanceUid,true),TEXT("curse disposal"));
    G.StartNewRun(); G.StartBlind(8); G.RoundScore=G.TargetScore; G.FinishScore();
    Test(G.OwnedTickets.Num()==1 && G.MaxBagSlots==5 && G.Phase==P::VictoryEndlessPrompt,TEXT("boss prize"));
    G.ContinueRun(); G.ContinueRun(); Test(G.Ante==4 && G.TargetScore==210000,TEXT("endless entry"));
    G.StartNewRun(); G.SpinsLeft=0; G.FinishScore();
    Test(G.Phase==P::GameOver && G.Records.Attempts.FindRef(0)==2 && G.Records.Wins.FindRef(0)==1,TEXT("blind statistics"));
    // Compare actual playback with a full replay of every precomputed step.
    auto CheckPlayback=[&](int32 CountExpected,int64 ScoreExpected)
    {
        G.BuildQueue();
        const auto Reference=G.Queue;
        const auto& Final=Reference.Last();
        int32 Events=0,Flashes=0,Visible=0,Frames=0;
        int32 StopAt=Reference.Num();
        for(int32 I=0;I<Reference.Num();++I)
            if(Reference[I].JokerIndex>=0 && ++Events==101) StopAt=I;
        const int64 FullScore=FMath::RoundToInt64(Final.Chips*Final.Mult);
        const double Before=G.RoundScore;
        G.ChangePhase(P::Scoring);
        while(Frames++<Reference.Num()+3)
        {
            const int32 Index=G.Cursor;
            const bool Fast=G.bOverloading;
            G.AdvanceScore();
            if(G.bOverloading)
            {
                ++Flashes;
                Test(!Fast && Index==StopAt && Index==G.Cursor && G.ShownJokers==100,TEXT("exact transition boundary"));
                continue;
            }
            if(Fast || Index==Reference.Num()) break;
            const auto& Ref=Reference[Index];
            Test(G.Cursor==Index+1 && G.Display.Caption==Ref.Caption && G.Display.JokerIndex==Ref.JokerIndex &&
                 G.Display.Chips==Ref.Chips && G.Display.Mult==Ref.Mult && G.Gold==Ref.Money,TEXT("ordered replay prefix"));
            Visible+=Ref.JokerIndex>=0;
        }
        Test(Events==CountExpected && FullScore==ScoreExpected,TEXT("independent score expectation"));
        Test(G.Cursor==Reference.Num() && G.RoundScore==Before+FullScore && G.LastGain==FullScore &&
             G.Display.Chips==Final.Chips && G.Display.Mult==Final.Mult && G.Gold==Final.Money,TEXT("full replay equivalence"));
        Test(Flashes==(Events>100?1:0) && Visible==FMath::Min(Events,100) && G.ShownJokers==Visible &&
             G.FastJokers==Events-Visible && Frames==StopAt+1+Flashes,TEXT("exactly one overload and no tail timers"));
        UE_LOG(LogTemp,Display,TEXT("SLATRO playback events=%d visible=%d fast=%d transitions=%d reference=%lld result=%.17g"),
            Events,Visible,G.FastJokers,Flashes,FullScore,G.LastGain);
    };
    struct FBoundary {int32 A,B,C,Count;};
    for (const auto& TestCase:TArray<FBoundary>{{5,8,2,99},{1,5,9,100},{5,4,4,101},{10,10,10,1111}})
    {
        G.StartNewRun();
        Same("lemon");
        for (int L:{TestCase.A,TestCase.B,TestCase.C})
        {
            G.AddCard("blueprint");
            G.ActiveBag.Last().Abilities[0].Level=L;
        }
        G.AddCard("classic");
        CheckPlayback(TestCase.Count,240LL*(12+4*TestCase.Count));
    }
    // Same equipped parts, consecutive settlements. Only the scoring line changes.
    G.StartNewRun(); Same("lemon");
    for (int i=0;i<2;++i)
    {
        G.AddCard("blueprint");
        G.ActiveBag.Last().Abilities[0].Level=10;
    }
    G.AddCard("lemon_battery");
    G.AddCard("chain_reactor");
    G.ActiveBag.Last().Abilities[0].Level=6;
    // 35 scored lemons, each with 111 battery effects. 30 extra faces also count.
    CheckPlayback(3915,600LL*(12+35*111*5));
    High(); CheckPlayback(6,290);
    Same("lemon"); CheckPlayback(3915,600LL*(12+35*111*5));
    // Money, broken glass on a real cell and on a copied cell, then a final lever.
    G.StartNewRun(); Same("diamond");
    for (int i=0;i<2;++i)
    {
        G.AddCard("blueprint");
        G.ActiveBag.Last().Abilities[0].Level=10;
    }
    G.AddCard("diamond_cut");
    G.AddCard("compound_wizard");
    G.Boost=2;
    G.ReelStrips[2][0].EnhancementId="glass";
    G.ReelStrips[4][0].EnhancementId="glass";
    G.Copies.Add(4,G.Cell(4));
    for(int Seed=1;Seed<4096;++Seed)
    {
        FRandomStream Stream(Seed);
        if(Stream.FRand()<.25f && Stream.FRand()<.25f) {G.Dice.Initialize(Seed); break;}
    }
    // 5*111 diamond awards, two glass multipliers and a single growth tick.
    CheckPlayback(556,2*FMath::RoundToInt64((310.+555*32)*64.8));
    Test(G.Gold==561 && G.Cell(2).EnhancementId.IsNone() && G.Cell(4).EnhancementId.IsNone() &&
        G.ReelStrips[4][0].EnhancementId=="glass" && FMath::Abs(G.ActiveBag.Last().Abilities[0].StoredMult-1.35)<.001,
        TEXT("overload preserves copied cells, real glass, gold and growth"));
    // Run the real queue through the last score step. No live profile is attached.
    auto ResolveScore=[&]()
    {
        G.BuildQueue();
        G.ChangePhase(P::Scoring);
        for(int i=0;i<G.Queue.Num()+3 && G.LastGain==0;i++) G.AdvanceScore();
        UE_LOG(LogTemp,Display,TEXT("SLATRO SCORE chips=%.17g mult=%.17g gain=%.17g round=%.17g"),
            G.Display.Chips,G.Display.Mult,G.LastGain,G.RoundScore);
    };
    G.StartNewRun(); Same("lemon"); ResolveScore();
    Test(G.LastGain==2880 && G.RoundScore==2880,TEXT("ordinary gain is exact"));
    G.StartNewRun(); Same("lemon"); G.RoundScore=1.e16; ResolveScore();
    Test(G.LastGain==2880 && G.RoundScore==1.e16+2880,TEXT("large round adds gain"));
    Begin("lucky_seven",10); Same("seven"); G.AddCard("chain_reactor");
    G.ActiveBag.Last().Abilities[0].Level=10;
    ResolveScore();
    Test(G.LastGain>double(MAX_int64) && G.LastGain==G.Display.Chips*G.Display.Mult &&
         G.RoundScore==G.LastGain && G.RunBest==G.LastGain,TEXT("five sevens exceed old limit"));
    Begin("blueprint",10); Same("seven");
    G.AddCard("blueprint");G.ActiveBag.Last().Abilities[0].Level=10;
    G.AddCard("lucky_seven");G.ActiveBag.Last().Abilities[0].Level=10;
    G.AddCard("chain_reactor");
    ResolveScore();
    Test(FMath::IsFinite(G.LastGain) && G.LastGain==TNumericLimits<double>::Max(),TEXT("double overflow remains finite"));
    Begin("blueprint",10); G.AddCard("blueprint"); ResolveScore();
    Test(G.LastGain==2880,TEXT("blueprint chain without right target ends"));
    auto* Legacy=NewObject<USlatroSaveGame>();
    Legacy->Records.BestSingleSpin=MAX_int64;
    auto Data=Legacy->ReadRecords();
    Test(Data.bLegacySaturated && Data.BestSingleSpin==MAX_int64,TEXT("legacy exact integer retained"));
    Legacy->FormatVersion=2; Legacy->Records=Data; Legacy->Records.BestSpinScore=1.23e22;
    Legacy->Records.bLegacySaturated=false;
    Test(Legacy->ReadRecords().BestSpinScore==1.23e22 && Legacy->Records.BestSingleSpin==MAX_int64,TEXT("v2 double takes priority"));
    if(FParse::Param(*Params,TEXT("ReadScore")))
    {
        const auto* Saved=Cast<USlatroSaveGame>(UGameplayStatics::LoadGameFromSlot(TEXT("SLATRO_HighScore"),0));
        Test(Saved!=nullptr,TEXT("read-only existing record"));
        if(Saved)
        {
            const auto Record=Saved->ReadRecords();
            UE_LOG(LogTemp,Display,TEXT("SLATRO SCORE read-only legacy=%lld double=%.17g legacyLimit=%d BestAnte=%d Cleared=%d"),
                Record.BestSingleSpin,Record.BestSpinScore,int(Record.bLegacySaturated),Record.BestAnte,Record.BestBlindsCleared);
            Test(Saved->FormatVersion!=1 || Record.BestSpinScore==double(Record.BestSingleSpin),TEXT("old record migration"));
        }
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO tests: %d passed, %d failed"),Count-Failed,Failed);
    return Failed>0?1:0;
}
