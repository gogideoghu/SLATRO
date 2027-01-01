#include "SlatroCheckCommandlet.h"
#include "SlatroKeywords.h"
#include "SlatroScorePops.h"
#include "SlatroGameSubsystem.h"
#include "SlatroRunSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/StaticMesh.h"
#include "SlatroCabinet.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "ImageUtils.h"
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
    {
        using namespace SlatroCabinet;
        const double Radius=Apothem/FMath::Cos(PI/12.);
        Test(DrumX>Radius+1.15 && DrumX+Radius+1.15<Depth,TEXT("drum clears rear cover and front return"));
        Test(FMath::IsNearlyEqual(CellHeight*(1.+2.*FMath::Cos(PI/6.)),double(Aperture*Unit),.01),
             TEXT("three projected rows fill aperture"));
        for(float T:{0.f,.5f,1.f})
        {
            const auto Grip=Crank(T).RotateVector({0,0,Arm});
            Test(Grip.X<0 && FMath::Abs(Grip.Z/Unit-(1.-2.*T)*Travel)<.001,TEXT("grip reaches mechanical stop"));
        }
        for(FString Name:{TEXT("Cove"),TEXT("Chassis"),TEXT("Handle"),TEXT("Dock"),TEXT("Cassette"),TEXT("Coupler"),
                          TEXT("Nudge"),TEXT("Parked"),TEXT("Payout"),TEXT("Standby"),
                          TEXT("LeverShaft"),TEXT("LeverMount"),TEXT("LeverGrip"),
                          TEXT("Workshop"),TEXT("Press"),TEXT("Plinth"),TEXT("Scope"),TEXT("Switch"),TEXT("Receiver"),
                          TEXT("Monitor"),TEXT("Pack"),TEXT("Needle"),TEXT("Knob"),TEXT("DriveWheel"),TEXT("Switchboard"),
                          TEXT("Dial"),TEXT("Paddle"),TEXT("Socket"),TEXT("Relay"),TEXT("Roll")})
        {
            auto* M=LoadObject<UStaticMesh>(nullptr,*(TEXT("/Game/SLATRO/Cabinet/SM_")+Name+TEXT(".SM_")+Name));
            const auto* D=M?M->GetMeshDescription(0):nullptr;
            Test(D && D->Triangles().Num()>0 && M->GetStaticMaterials().Num()==1 && M->GetMaterial(0) &&
                 M->GetBodySetup() && !M->GetBodySetup()->AggGeom.GetElementCount(),TEXT("cabinet asset ")+Name);
            if (!D) continue;
            FStaticMeshConstAttributes Attr(*D);
            const auto Normals=Attr.GetVertexInstanceNormals();
            const auto UVs=Attr.GetVertexInstanceUVs();
            bool Valid=UVs.GetNumChannels()>0;
            for (const auto Id:D->VertexInstances().GetElementIDs())
            {
                if (!Valid || !Normals[Id].IsNormalized() || UVs.Get(Id,0).ContainsNaN()) {Valid=false;break;}
            }
            Test(Valid,TEXT("cabinet normals and UV ")+Name);
        }
    }
    G.StartNewRun(); G.EnterNode(0);
    {
        using namespace SlatroKeywords;
        const auto All=G.SearchTerms(TEXT(""),0);
        Test(All.Num()==G.Keywords->GetRowMap().Num() && All.Num()>=75,TEXT("glossary inventory"));
        for (FName Id:All)
        {
            const auto& K=*G.Keyword(Id);
            const auto Local=G.SearchTerms(K.Korean,K.Category);
            const auto English=G.SearchTerms(K.English.ToUpper(),0);
            Test(!Local.IsEmpty() && Local[0]==Id && !English.IsEmpty() && English[0]==Id,
                TEXT("bilingual exact search ")+Id.ToString());
        }
        Test(G.SearchTerms(TEXT("역 회전"),1).Contains("reverse") &&
            G.SearchTerms(TEXT("reverse rotation"),2).IsEmpty(),TEXT("category search"));
        Test(Spans(G,"power_chip",TEXT("전력당 +15 칩")).Num()==2,TEXT("final one-character keyword terminates"));
        const auto Marked=Spans(G,"heat_amp",TEXT("배열 과열 열을 열기 열 10당 ×1.1"));
        Test(Marked.Num()==3 && Marked[0].Id=="heat" && Marked[0].Start==6 && Marked[1].Start==12 &&
            Marked[2].Id=="factor",TEXT("Korean boundaries and particle"));
        Test(Spans(G,"power_chip",TEXT("열 카트리지")).IsEmpty(),TEXT("no inferred references"));
        const auto Initial=G.Energy;
        const auto PriorGears=G.Gears;
        TGuardValue<bool> InGame(G.bAtMenu,false);
        const int Seed=G.Dice.GetCurrentSeed();
        G.Energy.Power=18;
        G.Energy.Heat=42;
        for (const FName Id:G.Jokers->GetRowNames())
        {
            const auto IdsForCard=G.TermsFor(Id);
            const auto* Row=G.KeywordLinks->FindRow<FSlatroKeywordLinkRow>(Id,TEXT("Preview check"));
            FJokerAbilityInstance A;
            A.JokerId=Id;
            A.StoredMult=G.Joker(Id).InitialStoredMult;
            for (A.Level=1;A.Level<=10;++A.Level)
            {
                const FString Desc=G.Describe(Id,A.Level);
                const FString Preview=G.CircuitPreview(A);
                bool Valid=!IdsForCard.IsEmpty() && !Desc.IsEmpty() && Row && Row->Preview.IsNone()==Preview.IsEmpty();
                for (const auto& S:Spans(G,Id,Desc)) Valid &= IdsForCard.Contains(S.Id) && S.Start+S.Length<=Desc.Len();
                Test(Valid,TEXT("keyword links and live values ")+Id.ToString());
            }
        }
        FJokerAbilityInstance Sample;
        Sample.Level=1;
        Sample.JokerId="power_chip";
        Test(G.CircuitPreview(Sample).Contains(TEXT("+270 ")) && G.ResourceEffect("power_chip",1,18)==270,TEXT("power chip snapshot"));
        Sample.Level=2;
        Test(G.CircuitPreview(Sample)!=TEXT("전력 18 기준 · 예상 +270 칩") &&
             G.ResourceEffect("power_chip",2,18)>270,TEXT("level affects live preview"));
        Sample.Level=1;
        Sample.JokerId="heat_amp";
        Test(G.CircuitPreview(Sample).Contains(TEXT("×1.4641")),TEXT("four complete groups of heat"));
        G.Energy.Heat=39;
        Test(G.CircuitPreview(Sample).Contains(TEXT("×1.331")),TEXT("heat boundary updates immediately"));
        Sample.JokerId="gear_master";
        G.Gears.Links[0].Kind=G.Gears.Links[2].Kind=ESlatroGear::Reverse;
        Test(G.CircuitPreview(Sample).Contains(TEXT("4개")),TEXT("four connected reels preview"));
        Test(Seed==G.Dice.GetCurrentSeed() && G.Energy.Power==18 && G.Energy.Heat==39,TEXT("read-only keywords"));
        G.Energy=Initial;
        G.Gears=PriorGears;
    }
    Test(G.Textures.Num()==201 && G.Jokers->GetRowNames().Num()==146,TEXT("asset inventory"));
    auto ArtworkMatches=[](UTexture2D* Texture,const FString& File)
    {
        FImage Pixels,Imported;
        return Texture && FImageUtils::LoadImage(*(FPaths::ProjectDir()/TEXT("Art")/File),Pixels) &&
            Texture->Source.GetMipImage(Imported,0) && Pixels.SizeX==Imported.SizeX && Pixels.SizeY==Imported.SizeY &&
            Pixels.Format==Imported.Format && Pixels.RawData==Imported.RawData;
    };
    for (const auto& Tex:G.Textures)
    {
        const bool Cabinet=Tex.Key=="T_Cabinet";
        Test(IsValid(Tex.Value) && Tex.Value->Source.GetSizeX()==(Cabinet?1920:512) &&
            Tex.Value->Source.GetSizeY()==(Cabinet?1080:512),Tex.Key.ToString());
        const FString File=Cabinet?FString(TEXT("Cabinet.png")):TEXT("Textures/")+Tex.Key.ToString()+TEXT(".png");
        Test(ArtworkMatches(Tex.Value,File),TEXT("pixel match ")+Tex.Key.ToString());
        // The HUD sizes the opaque drawing, not the padded texture. A valid
        // 512px PNG can still be paired with stale bounds in DT_Jokers.
        if (const FVector4* Bounds=G.CartridgeBounds.Find(Tex.Key))
        {
            FImage Image;
            const bool Loaded=Tex.Value && Tex.Value->Source.GetMipImage(Image,0);
            FIntRect Visible(512,512,0,0);
            if (Loaded)
                for (int32 Y=0; Y<Image.SizeY; ++Y)
                    for (int32 X=0; X<Image.SizeX; ++X)
                        if (Image.GetOnePixelLinear(X,Y).A>0.f)
                        {
                            Visible.Min.X=FMath::Min(X,Visible.Min.X);
                            Visible.Min.Y=FMath::Min(Y,Visible.Min.Y);
                            Visible.Max.X=FMath::Max(X+1,Visible.Max.X);
                            Visible.Max.Y=FMath::Max(Y+1,Visible.Max.Y);
                        }
            Test(Loaded && *Bounds==FVector4(Visible.Min.X,Visible.Min.Y,Visible.Max.X,Visible.Max.Y),
                 TEXT("cartridge silhouette ")+Tex.Key.ToString());
        }
    }
    Test(G.CartridgeBounds.Num()==146,TEXT("all cartridge silhouettes"));
    Test(G.Backgrounds.Num()==3,TEXT("three felt backgrounds"));
    for (const auto& BG:G.Backgrounds)
        Test(IsValid(BG) && BG->Source.GetSizeX()==1920 && BG->Source.GetSizeY()==1080,TEXT("1080p felt image"));
    auto* Atlas=LoadObject<UTexture2D>(nullptr,TEXT("/Game/SLATRO/Textures/T_SLATRO_SpriteAtlas_6x6.T_SLATRO_SpriteAtlas_6x6"));
    Test(Atlas && Atlas->Source.GetSizeX()==1536 && Atlas->Source.GetSizeY()==1536,TEXT("6x6 sprite atlas"));
    Test(ArtworkMatches(Atlas,TEXT("SpriteAtlas.png")),TEXT("sprite pixels"));
    Test(ArtworkMatches(G.PanelAtlas,TEXT("PanelAtlas.png")) && G.PanelAtlas->Source.GetSizeX()==1536 &&
        G.PanelAtlas->Source.GetSizeY()==1536,TEXT("6x6 control emblems"));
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
    constexpr int64 Targets[]={750,1600,3000,4000,8200,15000,17500,35000,60000,
        125000,206250,287500,412500,680625,948750,1742400,2874960,4007520};
    constexpr int32 Rewards[]={4,6,7,5,7,8,6,8,10,7,10,12,9,12,14,11,14,16};
    for (int i=0;i<UE_ARRAY_COUNT(Targets);i++)
    {
        Test(G.ComputeTargetScore(1+i/3,i%3)==Targets[i],TEXT("exact blind target"));
        Test(G.ComputeBlindReward(1+i/3,i%3)==Rewards[i],TEXT("base gold reward"));
    }
    Test(FMath::Abs(G.ComputeTargetScore(7,0)-9420668.928)<.000001,TEXT("fractional raw target"));
    Test(!G.ComputeTargetScore(0,0) && !G.ComputeTargetScore(5,3) && !G.ComputeBlindReward(1,-1),TEXT("invalid blind"));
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
    using Kind=ESlatroBossGimmick;
    auto SetBoss=[&](Kind Id)
    {
        G.StartNewRun();
        G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(Id));
        G.Route.TraceTo(G.Route.Nodes.Num()-1);
        G.StartBlind(2);
    };
    Test(G.EventStations->GetRowNames().Num()==19,TEXT("seven legacy and twelve new stations"));
    for (int32 Seed=1;Seed<=128;++Seed)
    {
        G.Dice.Initialize(Seed);
        G.StartNewRun();
        Kind Previous=Kind::None;
        TSet<Kind> SeenBosses;
        bool Valid=true;
        for (int32 A=1;A<=3*G.BossCount;++A)
        {
            if ((A-1)%G.BossCount==0) SeenBosses.Reset();
            G.OpenMap(A);
            const Kind Next=G.UpcomingBoss();
            Valid&=Next!=Previous && !SeenBosses.Contains(Next);
            SeenBosses.Add(Next);
            G.StartBlind(A*3-1);
            Valid&=G.Boss==Next && G.BlindName==G.BossRow(Next).DisplayName &&
                G.BossText==G.BossRow(Next).BossRule && G.TargetScore==G.EncounterTarget(A,2,Next);
            Previous=Next;
        }
        Test(Valid,TEXT("three complete boss rotations"));
    }
    SetBoss(Kind::HeavyLever); Test(G.NudgesLeft==3,TEXT("heavy lever"));
    SetBoss(Kind::LessSpin); Test(G.SpinsLeft==3,TEXT("short round"));
    SetBoss(Kind::TaxMan); Test(G.Boss==Kind::TaxMan,TEXT("tax round"));
    SetBoss(Kind::EdgeLock); Test(G.Boss==Kind::EdgeLock,TEXT("edge round"));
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
        G.StartNewRun(); G.EnterNode(0);
        Same("lemon");
        G.AddCard(Id);
        G.ActiveBag[0].Abilities[0].Level=Level;
    };
    TSet<FName> Triggered;
    auto Expect=[&](double Chips,double Mult,int Money=6)
    {
        G.BuildQueue();
        const auto& S=G.Queue.Last();
        if (!G.ActiveBag.IsEmpty() && G.Queue.ContainsByPredicate([](const FScoringStep& Step){return Step.JokerIndex==0;}))
            Triggered.Add(G.ActiveBag[0].Abilities[0].JokerId);
        Test(FMath::Abs(Chips-S.Chips)<.001 && FMath::Abs(Mult-S.Mult)<.001 && S.Money==Money,
            FString::Printf(TEXT("%s %s got %.3f x %.3f $%d expected %.3f x %.3f $%d"),*G.Hand.ToString(),
                *S.Caption,S.Chips,S.Mult,S.Money,Chips,Mult,Money));
    };
    G.StartNewRun(); G.EnterNode(0);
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
    Begin("glass_alchemist",2); G.ReelStrips[0][0].EnhancementId="glass"; Expect(240,52.3);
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
    for (int32 L=1;L<=10;++L)
    {
        const double Scale=Power[L-1];
        Begin("cherry_chip",L); Same("cherry"); Expect(230+90*Scale,12);
        Begin("lemon_zest",L); Expect(240+100*Scale,12);
        Begin("bell_chime",L); Same("bell"); Expect(260,12+20*Scale);
        Begin("clover_coin",L); Same("clover"); Expect(280+(L>1?60*Scale:0),12,11);
        Begin("diamond_spark",L); Same("diamond"); Expect(310,12+25*Scale);
        Begin("crown_glow",L); Same("crown"); Expect(340,12+20*Scale);
        Begin("seven_chip",L); High(); Expect(50+35*Scale,1);
        Begin("chip_starter",L); Expect(240+35*Scale,12);
        Begin("high_card_aid",L); High(); Expect(50+45*Scale,1+5*Scale);
        Begin("one_pair_chip",L); Pair(); Expect(44+55*Scale,2);
        Begin("two_pair_plus",L); Line({"lemon","lemon","seven","seven","diamond"}); Expect(139+60*Scale,3+6*Scale);
        Begin("triple_chip",L); Line({"lemon","lemon","lemon","seven","diamond"}); Expect(86+90*Scale,4);
        Begin("flush_chip",L); Flush(); Expect(148+110*Scale,5+6*Scale);
        Begin("red_power",L); Line({"cherry","cherry","seven","seven","diamond"}); Expect(135+72*Scale,3+8*Scale);
        Begin("yellow_power",L); Flush(); Expect(148+80*Scale,5+10*Scale);
        Begin("left_anchor",L); Expect(240+40*Scale,12);
        Begin("mid_core",L); Expect(240,12+6*Scale);
        Begin("piggy_bank",L); Pair(); Expect(44,2); G.RoundScore=G.TargetScore-88; Expect(44,2);
        Begin("nudge_chip",L); G.UsedNudges=3; Expect(240+75*Scale,12);
        Begin("spare_spin",L); G.SpinsLeft=2; Expect(240+70*Scale,12+6*Scale);
        Begin("neighbor_match",L); Expect(240,12+16*Scale); High(); Expect(50,1);
        Begin("odd_reels",L); Expect(240+54*Scale,12+6*Scale);
        Begin("even_reels",L); Expect(240+50*Scale,12+6*Scale);
        Begin("foil_collector",L);
        for (auto& Strip:G.ReelStrips) Strip.Last().EnhancementId="gold";
        G.ReelStrips[0][0].EnhancementId="foil"; Expect(270+72*Scale,12);
    }
    Begin("lemon_battery"); G.AddCard("lemon_zest"); G.AddCard("yellow_power"); Pair(); Expect(116,16);
    Begin("red_power"); Same("lemon"); Expect(240,12);
    Begin("yellow_power"); Same("seven"); Expect(380,12);
    Begin("cherry_chip"); Same("cherry"); G.Boss=ESlatroBossGimmick::NoCherry; Expect(180,12);
    Begin("neighbor_match"); Line({"lemon","seven","lemon","seven","lemon"}); Expect(196,6);
    Begin("odd_reels"); Pair(); Expect(62,4); High(); Expect(68,3);
    Begin("even_reels"); Pair(); Expect(69,5); High(); Expect(50,1);
    Begin("odd_reels"); G.Boss=ESlatroBossGimmick::EdgeLock; Expect(234,14);
    Begin("even_reels"); G.AddCard("chain_reactor"); Expect(350,18);
    Begin("spare_spin"); G.SpinsLeft=0; Expect(240,12);
    Begin("triple_chip"); Expect(240,12);
    Begin("foil_collector"); Expect(240,12);
    Test(G.Joker("fusion_reactor").Tier()==ESlatroRarity::Uncommon &&
        G.Joker("fusion_reactor").BaseCost==6,TEXT("fusion core price and tier"));
    Begin("cherry_jam"); Pair(); Expect(44,2);
    Line({"cherry","cherry","lemon","diamond","bell"}); Expect(85,10);
    Begin("cool_circuit"); Same("clover"); Expect(400,27); Same("diamond"); Expect(430,27);
    Begin("fullhouse_amp"); Flush(); Expect(148,5);
    Line({"lemon","lemon","lemon","bell","bell"}); Expect(288,20);
    Line({"lemon","lemon","lemon","lemon","diamond"}); Expect(298,22);
    Same("lemon"); Expect(380,26);
    Begin("reel_trimmer"); Expect(240,12);
    G.ReelStrips[0].SetNum(9); Expect(294,18);
    G.ReelStrips[0].SetNum(13); Expect(240,12);
    Begin("ticket_broker"); G.OwnedTickets={"golden_lever","nudge_battery"};
    G.ReserveTickets.Add("golden_lever"); Expect(340,24);
    Begin("voucher_chip"); G.OwnedVouchers.Add(G.Vouchers->GetRowNames()[0]); Expect(305,19);
    Begin("interest_coil"); G.Gold=9; Expect(240,12,9);
    G.Gold=10; Expect(240,12,10);
    Begin("combo_scholar"); G.ComboLevels["jackpot"]=3; Expect(410,29);
    Begin("streak_capacitor"); Expect(240,12); G.LastHandId="jackpot"; Expect(330,24);
    for (int32 Slot:{0,1,2})
    {
        Begin("boss_hunter"); G.BlindIndex=Slot; Expect(Slot?340:240,Slot?24:12);
        Begin("elite_slayer"); G.BlindIndex=Slot; Expect(240,Slot?21:12);
    }
    Begin("left_retrigger"); Pair(); Expect(56,2);
    Begin("right_retrigger"); Pair(); Expect(44,2); High(); Expect(90,1);
    Begin("left_retrigger",10); G.AddCard("right_retrigger"); Expect(324,12);
    Begin("right_retrigger",10); G.AddCard("chain_reactor"); Expect(360,12);
    Begin("cherry_xmult"); Line({"cherry","cherry","cherry","lemon","diamond"}); Expect(80,7.2);
    Begin("lemon_xmult"); Pair(); Expect(44,2);
    Line({"lemon","lemon","lemon","seven","diamond"}); Expect(86,7.4);
    G.Boss=ESlatroBossGimmick::StaticNoise; G.NoiseReel=0; Expect(74,4);
    Begin("bell_resonance"); Line({"bell","bell","seven","cherry","diamond"}); Expect(52,3.1);
    Begin("clover_xmult"); Line({"clover","clover","seven","cherry","diamond"}); Expect(60,3.1);
    Begin("diamond_prism"); Line({"diamond","diamond","seven","cherry","bell"}); Expect(72,3.4);
    Begin("crown_monarch"); Line({"crown","crown","seven","cherry","diamond"}); Expect(84,3.6);
    Begin("twopair_xmult"); Line({"lemon","lemon","seven","seven","diamond"}); Expect(139,5);
    Begin("fullhouse_xmult"); Expect(240,12);
    Line({"lemon","lemon","lemon","bell","bell"}); Expect(148,12.6);
    Begin("nudge_overdrive"); G.UsedNudges=3; G.NudgesThisSpin=1; Expect(240,12);
    G.NudgesThisSpin=2; Expect(240,21);
    Begin("no_nudge_zen"); G.UsedNudges=3; Expect(240,19.2); G.NudgesThisSpin=1; Expect(240,12);
    Begin("rich_multiplier"); G.Gold=19; Expect(240,12,19);
    G.ReelStrips[0][0].EnhancementId="gold"; Expect(240,21,21);
    Begin("poly_conductor"); G.ReelStrips[0][0].EnhancementId="poly"; Expect(240,24.3);
    G.ReelStrips[0][0].EnhancementId="holo"; Expect(240,27);
    Begin("foil_overclock"); G.ReelStrips[0][0].EnhancementId="foil"; Expect(270,12);
    G.ReelStrips[4][0].EnhancementId="mult"; Expect(270,26.4);
    Begin("stash_reactor"); Expect(240,12);
    for(int n=0;n<2;++n) G.StorageStash.Add(G.CreateJokerInstance("classic"));
    Expect(240,18);
    Begin("first_xmult"); Expect(240,22.2); Expect(240,12);
    Begin("symmetry_xmult"); Line({"lemon","seven","diamond","seven","lemon"}); Expect(139,6.9);
    Line({"lemon","seven","seven","diamond","lemon"}); Expect(139,3);
    Begin("rainbow_xmult"); High(); Expect(50,2); Pair(); Expect(44,2);
    for (FName Id:G.Jokers->GetRowNames())
    {
        if (!G.IsDriveId(Id) && !FSlatroEnergy::Owns(Id)) Test(Triggered.Contains(Id),TEXT("observed trigger ")+Id.ToString());
        const auto& D=G.Joker(Id);
        Test(G.Describe(Id,1)==D.DescLv1 && G.Describe(Id,2)==D.DescLv2 && G.Describe(Id,3)==D.DescLv3,
                 TEXT("level descriptions ")+Id.ToString());
    }
    Test(Triggered.Num()==90,TEXT("all original score triggers"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO 90 observed trigger IDs=%d"),Triggered.Num());
    Begin("cherry_pop"); Same("cherry"); G.Boss=ESlatroBossGimmick::NoCherry; Expect(180,12);
    Begin("lemon_battery"); G.Boss=ESlatroBossGimmick::EdgeLock; Expect(216,27); Expect(240,37);
    G.Boss=ESlatroBossGimmick::TaxMan; Expect(240,37,4);
    G.StartNewRun(); G.EnterNode(0);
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
    // Enter through the actual node gate. Opening the edit window or refreshing
    // offers must never start a new price ladder.
    auto VisitWorkshop=[&](int32 Seed)
    {
        if (G.IsService()) G.ContinueRun();
        for (int32 I=0;I<100;++I)
        {
            G.Route.Generate(Seed+I);
            const int32 Id=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Workshop;});
            if (Id<0) continue;
            G.Route.TraceTo(Id);
            G.Route.Path.Pop();
            G.Route.Current=G.Route.Path.Last();
            return G.EnterNode(Id);
        }
        return false;
    };
    int32 VisitSeed=100;
    for(int r=0;r<5;++r)
    {
        Test(G.EditReel(r,11,"enhance","gold"),TEXT("select last cell"));
        for(FName Id:G.Symbols->GetRowNames())
        {
            if(G.ReelStrips[r][11].SymbolId==Id) continue;
            Test(VisitWorkshop(VisitSeed+=10) && G.EditCost("replace",Id)==3 &&
                G.EditReel(r,11,"replace",Id) && G.Cell(r,-1).SymbolId==Id &&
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
    G.GenerateHubOffers();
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
    G.StartNewRun(); G.EnterNode(0); Test(G.ReelStrips[4].Num()==12 && G.Cell(0).SymbolId=="cherry",TEXT("new run reset"));
    G.OwnedTickets={"nudge_battery","golden_lever"};
    Test(G.UseTicket(0) && G.UseTicket(0) && G.NudgesLeft==7 && G.Boost==2,TEXT("early ticket"));
    Pair(); Expect(88,2);
    G.StartNewRun(); G.EnterNode(0); G.RoundScore=G.TargetScore; G.SpinsLeft=2; G.Gold=32; G.FinishScore();
    Test(G.Gold==45 && G.Payout==13 && G.Interest==5 && G.Records.Wins.FindRef(0)==1,TEXT("prize breakdown"));
    Test(G.Phase==P::Reward && G.RewardChoices.Num()==3 && G.ClaimReward(-1) && G.Gold==48 &&
        !G.ClaimReward(-1),TEXT("skip once"));
    G.Phase=P::Shop; G.GenerateHubOffers();
    Test(G.Offers.Num()==8 && G.ComboOffers.Num()==2 && !G.EditReel(0,0,"cut",NAME_None),TEXT("shop stock and isolation"));
    G.Offers[0]="classic"; G.Offers[1]="classic";
    Test(G.Buy(0) && G.OfferPrice(1)==7 && G.Buy(1) && G.UpgradeLevel("classic")==2,TEXT("dupe price"));
    G.OwnedVouchers.Add("vip_discount"); Test(G.Price(8)==6 && G.EditCost("replace","bell")==2,TEXT("discount"));
    G.StartNewRun(); G.EnterNode(0); G.Phase=P::HubShopAndEvents; G.Gold=60;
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
    G.StartNewRun(); G.EnterNode(0); G.StartBlind(8); G.Route.TraceTo(G.Route.Nodes.Num()-1); G.RoundScore=G.TargetScore; G.FinishScore();
    Test(G.OwnedTickets.Num()==1 && G.MaxBagSlots==5 && G.Phase==P::VictoryEndlessPrompt,TEXT("boss prize"));
    G.ContinueRun(); G.ContinueRun(); Test(G.Ante==4 && G.TargetScore==125000 && G.BlindReward==7,TEXT("endless entry"));
    G.StartNewRun(); G.EnterNode(0); G.SpinsLeft=0; G.FinishScore();
    Test(G.Phase==P::GameOver && G.Records.Attempts.FindRef(0)==2 && G.Records.Wins.FindRef(0)==1,TEXT("blind statistics"));
    // Exercise the same read-only feed as the Slate HUD, including repeated
    // delivery, without asking a viewport or a timer to synthesize a gain.
    {
        using Pops=FSlatroScorePops;
        using K=Pops::EKind;
        auto& Sim=*NewObject<USlatroGameSubsystem>(Instance);
        Sim.bNoSave=true;
        Sim.Phase=P::Scoring;
        Sim.Queue.AddDefaulted(2);
        Sim.Cursor=2;
        auto& Hit=Sim.Queue[1];
        Pops Feed;
        auto Sample=[&](double Value,bool Still=false)
        {
            Feed.Reset();
            Hit=FScoringStep{};
            Hit.Chips=Value;
            Feed.Step(Sim,Hit,0,Still);
        };
        for (double Value:{0.,-1.,999999.,1000000.,1000001.,1.e25})
        {
            const int32 Visible=Value==999999.?1:0;
            Sample(Value);
            Test(Feed.Live.Num()==Visible,TEXT("single chip delta threshold"));
            Sim.LastGain=Value;
            Feed.Finish(Sim,0,false);
            Test(Feed.Live.Num()==Visible && Sim.LastGain==Value,TEXT("final gain threshold does not cap score"));
            Feed.Expire(1.f);
            Feed.Finish(Sim,1.f,false);
            Test(Feed.Live.IsEmpty(),TEXT("no second payment effect"));
        }
        float Previous=0.f;
        for (double Amount:{1.,12.,42.,500.,50000.})
        {
            Sample(Amount);
            if (Feed.Live.Num()!=1) {Test(false,TEXT("missing positive amount"));continue;}
            const auto Pose=Feed.Live[0].Pose(.17f*Pops::Lifetime);
            Test(Pose.Scale>=Previous && Pose.Scale<=Pops::PeakScale && Pose.Alpha<=Pops::MaxOpacity &&
                Pose.Lift>0.f && Pose.Lift<=Pops::Rise,TEXT("bounded nondecreasing emphasis"));
            Previous=Pose.Scale;
        }
        for (float Rate:{1.f,2.f,4.f})
        {
            Sim.Speed=Rate;
            Sample(25.,true);
            if (!Feed.Live.Num()) {Test(false,TEXT("missing reduced motion number"));continue;}
            const auto& Pop=Feed.Live[0];
            const auto Pose=Pop.Pose(.1f);
            Test(Pose.Scale==1.f && !Pose.Lift && FMath::IsNearlyEqual(Pop.Duration,Pops::Lifetime/FMath::Sqrt(Rate)) &&
                Pop.Pose(Pop.Duration).Alpha==0.f,TEXT("speed and stationary reduced motion"));
            Feed.Expire(Pop.Duration);
            Feed.Step(Sim,Hit,2.f,false);
            Test(Feed.Live.IsEmpty(),TEXT("expired cursor does not replay"));
        }
        Feed.Reset();
        Sim.Cursor=1;
        Feed.Step(Sim,Sim.Queue[0],0,false);
        Test(Feed.Live.IsEmpty(),TEXT("hand preview suppressed"));
        for (int32 I=0;I<5;++I)
        {
            FScoringStep Next;
            Next.Reel=I;
            Next.Chips=10.*(I+1);
            if (I==0) Sim.Queue[1]=Next;
            else Sim.Queue.Add(Next);
            ++Sim.Cursor;
            Feed.Step(Sim,Next,0,false);
        }
        Test(Feed.Live.Num()==Pops::Capacity && Feed.Live.Last().Reel==4,TEXT("bounded live set keeps newest reel"));
        Feed.Reset();
        FScoringStep Conversion;
        Conversion.bRebase=true;
        Conversion.Chips=301;
        Conversion.Mult=3;
        Sim.Cursor=Sim.Queue.Add(Conversion)+1;
        Feed.Step(Sim,Conversion,0,false);
        Test(Feed.Live.IsEmpty(),TEXT("line total is not an additive gain"));
        Conversion.bRebase=false;
        Conversion.Mult=5;
        Conversion.AppliedFactor=1.65;
        Sim.Cursor=Sim.Queue.Add(Conversion)+1;
        Feed.Step(Sim,Conversion,0,false);
        Test(Feed.Live.Num()==1 && Feed.Live[0].Kind==K::Multiply && Feed.Live[0].Amount==1.65,
            TEXT("operator retained before rounding"));
    }
    // Compare actual playback with a full replay of every precomputed step.
    auto CheckPlayback=[&](int32 CountExpected,int64 ScoreExpected)
    {
        G.BuildQueue();
        const auto Reference=G.Queue;
        const auto& Final=Reference.Last();
        int32 Events=0,Flashes=0,Visible=0,Frames=0;
        FSlatroScorePops Feed;
        int32 PopEvents=0;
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
                Feed.Reset();
                ++Flashes;
                Test(!Fast && Index==StopAt && Index==G.Cursor && G.ShownJokers==100,TEXT("exact transition boundary"));
                continue;
            }
            if(Fast || Index==Reference.Num()) break;
            const auto& Ref=Reference[Index];
            Test(G.Cursor==Index+1 && G.Display.Caption==Ref.Caption && G.Display.JokerIndex==Ref.JokerIndex &&
                 G.Display.Chips==Ref.Chips && G.Display.Mult==Ref.Mult && G.Gold==Ref.Money,TEXT("ordered replay prefix"));
            Visible+=Ref.JokerIndex>=0;
            Feed.Step(G,G.Display,Frames*.01f,false);
            if (Ref.JokerIndex>=0 && Feed.Live.Num() && Feed.Live.Last().Born==Frames*.01f)
                ++PopEvents;
        }
        Feed.Finish(G,Frames*.01f,false);
        if (CountExpected>=99)
        {
            Test(PopEvents==FMath::Min(CountExpected,G.JokerAnimationLimit),TEXT("numeric popup boundary"));
            Test(Events>100?Feed.Live.IsEmpty():Feed.Live.Num()==1,TEXT("fast tail stays silent"));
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
        G.StartNewRun(); G.EnterNode(0);
        Same("lemon");
        for (int L:{TestCase.A,TestCase.B,TestCase.C})
        {
            G.AddCard("blueprint");
            G.ActiveBag.Last().Abilities[0].Level=L;
        }
        G.AddCard("classic");
        CheckPlayback(TestCase.Count,240LL*(12+4*TestCase.Count));
    }
    // Close playback exactly as the timer does before testing another line.
    // Keep the same blind and inventory through all three settlements.
    G.StartNewRun(); G.EnterNode(0); Same("lemon");
    G.TargetScore=1.e10;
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
    G.FinishScore();
    Test(G.Phase==P::Ready && G.ScoredSpinsThisRound==1,TEXT("first overload committed once"));
    High(); CheckPlayback(6,290);
    G.FinishScore();
    Test(G.Phase==P::Ready && G.ScoredSpinsThisRound==2,TEXT("short replay between overloads"));
    Same("lemon"); CheckPlayback(3915,600LL*(12+35*111*5));
    // Money, broken glass on a real cell and on a copied cell, then a final lever.
    G.StartNewRun(); G.EnterNode(0); Same("diamond");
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
    G.StartNewRun(); G.EnterNode(0); Same("lemon"); ResolveScore();
    Test(G.LastGain==2880 && G.RoundScore==2880,TEXT("ordinary gain is exact"));
    G.StartNewRun(); G.EnterNode(0); Same("lemon"); G.RoundScore=1.e16; ResolveScore();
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
    Begin("blueprint",2);
    G.AddCard("piggy_bank");
    G.ActiveBag.Last().Abilities.Add(G.CreateJokerInstance("chip_starter").Abilities[0]);
    G.ActiveBag.Last().Abilities[0].Level=3;
    G.SpinsLeft=1;
    ResolveScore();
    Test(G.Gold==6 && G.LastGain==4140,TEXT("copied fused clear triggers at final gain"));
    G.FinishScore();
    Test(G.Interest==1 && G.Payout==G.BlindReward+35 && G.Gold==6+G.Payout,TEXT("clear payout once, no interest on reward"));
    Begin("piggy_bank"); G.TargetScore=2881; ResolveScore(); G.FinishScore();
    Test(G.Gold==6 && G.Phase==P::Ready,TEXT("no clear payout below target"));

    Begin("interest_coil"); G.Gold=9; G.AddCard("piggy_bank"); ResolveScore(); G.FinishScore();
    Test(G.Payout==G.BlindReward+10,TEXT("clear bonuses cannot unlock coil"));
    for(int32 Level=1;Level<=10;++Level)
    {
        Begin("interest_coil",Level); G.Gold=10;
        ResolveScore(); G.FinishScore();
        Test(G.Interest==2 && G.Payout==G.BlindReward+8+FMath::RoundToInt(4*Power[Level-1]),
            TEXT("coil pays once, after interest"));
        Begin("piggy_bank",Level);
        ResolveScore();
        G.FinishScore();
        const int32 Bonus=FMath::RoundToInt(3*Power[Level-1]);
        Test(G.Payout==G.BlindReward+7+Bonus && G.Gold==6+G.Payout,TEXT("piggy clear and rounding"));
    }

    const TSet<FName> LegacyIds={
        "classic","cherry_pop","golden_bell","lucky_seven","diamond_cut","clover_luck",
        "nudge_master","miser","last_stand","pair_boost","triple_crown","golden_touch",
        "center_amp","rainbow","high_roller","spin_addict","blueprint","chain_reactor",
        "compound_wizard","neon_overdrive","midas_touch","all_in_jackpot","glass_alchemist","symmetry_mirror",
        "stash_hoarder","fusion_reactor","curse_eater","debt_collector","crown_tax","lemon_battery",
        "flush_painter","edge_sniper","minimalist","first_strike","foil_smith","vampire_reel"
    };
    int32 Upgrades=0, Fusions=0, Restored=0, LegacyRestored=0;
    for (FName Id:G.Jokers->GetRowNames())
    {
        Begin(Id,2);
        const FName Other=Id=="compound_wizard"?"vampire_reel":"compound_wizard";
        const FGuid First=G.ActiveBag[0].InstanceUid, Second=G.AddCard(Other);
        G.FindCard(Second)->Abilities[0].StoredMult=2.75;
        G.Phase=P::HubShopAndEvents;
        G.GenerateHubOffers();
        G.ActiveEventStations={"fusion_forge","upgrade_altar"};
        G.Offers[0]=Id;
        G.Gold+=4;
        const bool Upgraded=G.UseUpgradeAltar(First) && G.ActiveBag[0].Abilities[0].Level==3 &&
            G.Gold==6 && G.AltarUseCount==1;
        Test(Upgraded,TEXT("upgrade before fusion ")+Id.ToString());
        Upgrades+=Upgraded;
        const bool Fused=G.UseFusionForge(First,Second) && G.ActiveBag.Num()==1 && G.ActiveBag[0].IsFused();
        Test(Fused,TEXT("forge ")+Id.ToString());
        if (!Fused) continue;
        ++Fusions;
        G.ActiveBag[0].bIsCursed=true;
        G.StorageStash.Add(G.CreateJokerInstance(Id));
        auto* Snapshot=NewObject<USlatroRunSaveGame>();
        Snapshot->Capture(G);
        TArray<uint8> Bytes;
        auto* Loaded=UGameplayStatics::SaveGameToMemory(Snapshot,Bytes)
            ? Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
        G.StartNewRun(); G.EnterNode(0);
        G.SavedRun=Loaded;
        G.bAtMenu=true;
        const bool Resumed=G.ResumeRun();
        const auto* Card=G.FindCard(First);
        const bool Match=Resumed && Card && Card->Abilities.Num()==2 && Card->bIsCursed &&
            Card->Abilities[0].JokerId==Id && Card->Abilities[0].Level==3 &&
            Card->Abilities[0].StoredMult==G.Joker(Id).InitialStoredMult &&
            Card->Abilities[1].JokerId==Other && Card->Abilities[1].Level==1 && Card->Abilities[1].StoredMult==2.75 &&
            G.StorageStash.Num()==1 && G.StorageStash[0].Abilities[0].JokerId==Id &&
            G.Offers==Snapshot->Offers && G.Gold==3 && G.Phase==P::HubShopAndEvents;
        Test(Match,TEXT("fused run round trip ")+Id.ToString());
        Restored+=Match;
        if (LegacyIds.Contains(Id))
        {
            // Simulate version 1 with only the old inventory and shop IDs. Also
            // exercise the saturated target migration via the real resume path.
            Snapshot->Version=1;
            Snapshot->Offers.RemoveAt(4); Snapshot->Route=FSlatroRoute();
            Snapshot->TargetScore=double(MAX_int64);
            Snapshot->Offers[1]="classic"; Snapshot->Offers[2]="lemon_battery"; Snapshot->Offers[3]="blueprint";
            Bytes.Reset();
            G.StartNewRun(); G.EnterNode(0);
            G.SavedRun=UGameplayStatics::SaveGameToMemory(Snapshot,Bytes)
                ? Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)):nullptr;
            G.bAtMenu=true;
            const bool OldOK=G.ResumeRun() && G.Phase==P::HubShopAndEvents &&
                G.TargetScore==G.ComputeTargetScore(1,0) && G.Offers.Num()==8 && G.Offers[0]==Id && G.Offers[5]==Snapshot->Offers[4] && G.FindCard(First) &&
                G.FindCard(First)->IsFused() && G.FindCard(First)->Abilities[0].JokerId==Id &&
                G.FindCard(First)->Abilities[0].Level==3 && G.FindCard(First)->Abilities[1].StoredMult==2.75;
            Test(OldOK,TEXT("v1 legacy resume ")+Id.ToString());
            LegacyRestored+=OldOK;
        }
    }
    Test(LegacyRestored==36,TEXT("all v1 identifiers resumed"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO 146 forge=%d restored=%d legacy=%d upgraded=%d"),Fusions,Restored,LegacyRestored,Upgrades);

    constexpr int32 Expected[4][4]={{56,28,12,4},{36,30,22,12},{22,26,30,22},{0,35,40,25}};
    int32 Tiers[4]={};
    for (FName Id:G.Jokers->GetRowNames()) ++Tiers[int32(G.Joker(Id).Tier())];
    Test(Tiers[0]==37 && Tiers[1]==36 && Tiers[2]==45 && Tiers[3]==28,TEXT("tier inventory"));
    for (int32 A=1;A<=4;++A)
    {
        G.StartNewRun(); G.EnterNode(0);
        G.StartBlind((A-1)*3);
        G.Dice.Initialize(602400+A);
        G.AddCard("cherry_chip"); G.AddCard("odd_reels"); G.AddCard("minimalist"); G.AddCard("midas_touch");
        G.StorageStash.Add(G.CreateJokerInstance("lemon_zest"));
        G.ReelStrips[2][3].EnhancementId="glass";
        int32 Counts[4]={}, Invalid=0;
        TSet<FName> PoolIds;
        constexpr int32 Shops=10000;
        for (int32 Trial=0;Trial<Shops;++Trial)
        {
            G.Offers=G.DrawCartridges(4,A==4);
            for (int32 i=0;i<4;++i)
            {
                const FName Id=G.Offers[i];
                if (Id.IsNone() || G.Offers.IndexOfByKey(Id)!=i || G.OfferPrice(i)<=0) { ++Invalid; continue; }
                PoolIds.Add(Id);
                ++Counts[int32(G.Joker(Id).Tier())];
            }
        }
        Test(PoolIds.Num()==(A==4?109:146),TEXT("every eligible raw draw ID observed"));
        Test(!Invalid,TEXT("four distinct, purchasable offers"));
        for(int32 i=0;i<4;++i)
            Test(FMath::Abs(100.*Counts[i]/(4*Shops)-Expected[A-1][i])<1.,TEXT("seeded tier within one percentage point"));
        if (A==4) Test(Counts[0]==0,TEXT("elite excludes common"));
        UE_LOG(LogTemp,Display,TEXT("SLATRO 146 pool=%s seed=%d slots=%d tiers=%d/%d/%d/%d invalid=%d"),
            A==4?TEXT("elite"):*FString::FromInt(A),602400+A,4*Shops,Counts[0],Counts[1],Counts[2],Counts[3],Invalid);
    }
    G.StartNewRun(); G.EnterNode(0);
    G.AddCard("minimalist");
    G.Dice.Initialize(602405);
    int32 OwnedHits=0,OtherHits=0;
    for (int32 Trial=0;Trial<200000;++Trial)
    {
        const FName Pick=G.DrawCartridges(1,true)[0];
        if (G.Joker(Pick).Tier()!=ESlatroRarity::Rare) continue;
        if (Pick=="minimalist") ++OwnedHits;
        else ++OtherHits;
    }
    const double Ratio=OwnedHits*(Tiers[2]-1.)/FMath::Max(1,OtherHits);
    Test(FMath::Abs(Ratio-1.9)<.10,TEXT("1.9x mergeable within rare tier"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO 146 rare merge ratio %.4f (%d vs %d other)"),Ratio,OwnedHits,OtherHits);
    // Check reachability in both directions independently of save validation.
    using Node=ESlatroMapNodeType;
    int32 Graphs=0,StockOK=0,Trips=0;
    int32 Forks[4]={},MinPaths=MAX_int32,MaxPaths=0,TotalPaths=0;
    for (int32 Seed=1;Seed<=2048;++Seed)
    {
        FSlatroRoute Map,Repeat;
        Map.Generate(Seed); Repeat.Generate(Seed);
        bool Ok=Map.Valid() && Map.SameAs(Repeat) && Map.HasSingleStart() && Map.Path.IsEmpty() &&
            Map.Current==INDEX_NONE && Map.Nodes[0].Type==Node::Battle && Map.Nodes.Last().Type==Node::Boss;
        if (!Ok) {Test(false,FString::Printf(TEXT("invalid graph %d"),Seed));continue;}
        const int32 Fork=Map.Nodes[0].Next.Num();
        TArray<int32> Ways;
        Ways.Init(0,Map.Nodes.Num());
        Ways[0]=1;
        TSet<Node> Choices;
        bool HasService=false;
        for (int32 i=0;i<Map.Nodes.Num();++i)
        {
            const auto& From=Map.Nodes[i];
            Ok &= Ways[i]>0 && Map.CanEnter(i)==(i==0);
            if (From.Floor==2) Choices.Add(From.Type);
            if (From.Floor==5 && (From.Type==Node::Event || From.Type==Node::Shop || From.Type==Node::Workshop))
                HasService=true;
            for (int32 To:From.Next)
            {
                const auto& Dest=Map.Nodes[To];
                Ok &= Dest.Floor==From.Floor+1 && (From.Type==Node::Battle || Dest.Type!=From.Type);
                Ways[To]+=Ways[i];
            }
        }
        TSet<int32> ReturnPath;
        ReturnPath.Add(Map.Nodes.Num()-1);
        for (int32 i=Map.Nodes.Num()-1;i>=0;--i)
            for (int32 To:Map.Nodes[i].Next) if (ReturnPath.Contains(To)) ReturnPath.Add(i);
        Map.TraceTo(0);
        for (int32 i=0;i<Map.Nodes.Num();++i) Ok &= Map.CanEnter(i)==(Map.Nodes[i].Floor==2);
        Ok &= (Fork==2 || Fork==3) && Choices.Num()==Fork && HasService &&
            ReturnPath.Num()==Map.Nodes.Num() && Ways.Last()>=Fork;
        Graphs+=Ok;
        ++Forks[Fork];
        MinPaths=FMath::Min(MinPaths,Ways.Last());
        MaxPaths=FMath::Max(MaxPaths,Ways.Last());
        TotalPaths+=Ways.Last();
        Test(Ok,FString::Printf(TEXT("unique entry DAG seed %d"),Seed));
    }
    Test(Forks[2]>0 && Forks[3]>0 && Graphs==2048,TEXT("both first fork widths reachable"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO FORKS two=%d three=%d paths min=%d max=%d sum=%d"),
        Forks[2],Forks[3],MinPaths,MaxPaths,TotalPaths);
    {
        FSlatroRoute Bad;
        Bad.Generate(31); Bad.Nodes[0].Next.RemoveAt(0);
        Test(!Bad.Valid(),TEXT("reject stranded second-floor outlet"));
        Bad.Generate(31); Bad.Nodes[0].Next[0]=Bad.Nodes[0].Next[1];
        Test(!Bad.Valid(),TEXT("reject duplicate outlet"));
        Bad.Generate(31); Bad.Nodes[0].Next[0]=Bad.Nodes.Num()-1;
        Test(!Bad.Valid(),TEXT("reject floor skip"));
        Bad.Generate(31); Bad.Nodes.Last().Next.Add(0);
        Test(!Bad.Valid(),TEXT("reject boss cycle"));
    }
    for (int32 A=1;A<=4;++A)
    {
        G.StartNewRun(); G.OpenMap(A); G.Phase=P::Shop;
        G.Dice.Initialize(A+602410);
        for (int32 n=0;n<1000;++n)
        {
            G.GenerateHubOffers();
            bool Ok=G.Offers.Num()==8 && G.ComboOffers.Num()==2 && G.ComboOffers[0]!=G.ComboOffers[1] &&
                int32(G.Joker(G.Offers[0]).Tier())>=(A>1?2:1);
            for (int32 i=0;i<8;++i)
                Ok &= !G.Offers[i].IsNone() && G.Offers.IndexOfByKey(G.Offers[i])==i && G.OfferPrice(i)>0;
            Test(Ok,TEXT("guaranteed shop inventory"));
            StockOK+=Ok;
        }
    }
    auto RoundTrip=[&]()
    {
        auto* Saved=NewObject<USlatroRunSaveGame>();
        Saved->Capture(G);
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Saved,Bytes)) return false;
        G.StartNewRun(); G.bAtMenu=true;
        G.SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        const bool Ok=G.ResumeRun() && G.Route.SameAs(Saved->Route) && G.Phase==Saved->GamePhase &&
            G.Offers==Saved->Offers && G.PurchasedMask==Saved->PurchasedMask && G.Gold==Saved->Gold &&
            G.RewardChoices==Saved->RewardChoices && G.OwnedTickets==Saved->OwnedTickets &&
            G.ReserveTickets==Saved->ReserveTickets && G.ComboOffers==Saved->ComboOffers &&
            G.ActiveEventStations==Saved->ActiveEventStations && G.ModOffers==Saved->ModOffers &&
            G.BossDeck==Saved->BossDeck && G.BossCycle==Saved->BossCycle && G.Boss==Saved->Boss &&
            G.NoiseReel==Saved->NoiseReel && G.PendingSpinPenalty==Saved->PendingSpinPenalty &&
            G.LastHandId==Saved->LastHandId && G.NudgesThisSpin==Saved->NudgesThisSpin &&
            G.ResolvedChoices==Saved->ResolvedChoices && G.PaidReplacements==Saved->PaidReplacements &&
            G.Dice.GetCurrentSeed()==Saved->Seed;
        Trips+=Ok;
        return Ok;
    };
    for (bool VIP:{false,true})
    {
        G.StartNewRun();
        Test(VisitWorkshop(1),TEXT("new price visit"));
        if (VIP) G.OwnedVouchers.Add("vip_discount");
        G.ReelStrips[0][0].bWild=true;
        G.ReelStrips[0][0].EnhancementId="foil";
        const int32 Base[]={3,5,8,12,18,27,41,62,93,140};
        for (int32 I=0;I<UE_ARRAY_COUNT(Base);++I)
        {
            const int32 R=I%5, Due=VIP?Base[I]*3/4:Base[I];
            const auto Before=G.ReelStrips[R][0];
            const FName To=Before.SymbolId=="seven"?"cherry":"seven";
            G.Gold=Due-1;
            Test(G.EditCost("replace",To)==Due && !G.EditReel(R,0,"replace",To) &&
                G.Gold==Due-1 && G.ReelStrips[R][0].SymbolId==Before.SymbolId && G.PaidReplacements==I,
                TEXT("price shortfall leaves quote and strip intact"));
            G.Gold=Due;
            Test(!G.EditReel(R,0,"replace",Before.SymbolId) && !G.EditReel(R,0,"replace","invalid") &&
                !G.EditReel(R,99,"replace",To) && G.Gold==Due && G.EditCost("replace",To)==Due,
                TEXT("invalid changes cannot raise price"));
            Test(G.EditReel(R,0,"replace",To) && !G.Gold && G.PaidReplacements==I+1 &&
                G.ReelStrips[R][0].bWild==Before.bWild && G.ReelStrips[R][0].EnhancementId==Before.EnhancementId,
                TEXT("shared price ladder and exact VIP charge"));
            if (I==2)
            {
                G.GenerateHubOffers();
                Test(RoundTrip() && G.EditCost("replace",To)==(VIP?9:12),TEXT("price survives refresh and save"));
            }
        }
        G.Gold=30;
        G.FreeAdds=G.FreeCuts=1;
        Test(G.EditReel(1,1,"add","seven") && G.EditReel(1,2,"cut",NAME_None) && G.Gold==30 &&
            G.EditReel(1,1,"enhance","glass") && G.Gold==30-(VIP?2:3) && G.PaidReplacements==10,
            TEXT("insertion and cut credits and upgrades never advance replacement"));
        const auto BeforeOverflow=G.ReelStrips[0][0];
        G.Gold=MAX_int32;
        G.PaidReplacements=MAX_int32;
        Test(G.EditCost("replace","lemon")>G.Gold && !G.EditReel(0,0,"replace","lemon") &&
            G.ReelStrips[0][0].SymbolId==BeforeOverflow.SymbolId && G.ReelStrips[0][0].bWild && G.Gold==MAX_int32,
            TEXT("wide quote rejects unpayable edit without overflow"));
        Test(VisitWorkshop(321) && !G.PaidReplacements && G.EditCost("replace","bell")==(VIP?2:3),
            TEXT("new workshop resets all reels"));
        auto* Legacy=NewObject<USlatroRunSaveGame>();
        Legacy->Capture(G);
        Legacy->Version=14;
        Legacy->PaidReplacements=5;
        G.PaidReplacements=7;
        Legacy->Restore(G);
        Test(!G.PaidReplacements && G.EditCost("replace","bell")==(VIP?2:3),TEXT("pre-price save starts fresh"));
    }
    auto RepeatHand=[&](bool bRestore)
    {
        Begin("streak_capacitor"); G.TargetScore=1e8; ResolveScore(); G.FinishScore();
        Test(G.LastGain==2880 && G.LastHandId=="jackpot",TEXT("first hand charges capacitor"));
        if (bRestore) Test(RoundTrip(),TEXT("charged capacitor resume"));
        G.LastGain=0; ResolveScore(); G.FinishScore();
        const double Repeated=G.LastGain;
        Pair(); G.LastGain=0; ResolveScore(); G.FinishScore();
        Test(G.LastGain==88 && G.LastHandId=="pair",TEXT("different hand breaks streak"));
        G.StartBlind(0); Pair(); ResolveScore(); G.FinishScore();
        Test(G.LastGain==88 && G.NudgesThisSpin==0,TEXT("fresh blind breaks streak"));
        return Repeated;
    };
    const double Uninterrupted=RepeatHand(false);
    Test(RepeatHand(true)==Uninterrupted && Uninterrupted==7920,TEXT("continued and restored pair of jackpots"));
    Begin("nudge_overdrive"); G.Phase=P::Nudging;
    Test(G.NudgeReel(0,1) && !G.NudgeReel(-1,1) && G.NudgesThisSpin==1 && RoundTrip(),
        TEXT("only accepted nudges persist"));
    G.NudgesThisSpin=G.UsedNudges=2;
    Test(RoundTrip() && G.NudgesThisSpin==2,TEXT("second nudge resume"));
    Begin("streak_capacitor");
    auto* V4=NewObject<USlatroRunSaveGame>();
    V4->Capture(G); V4->Version=4; V4->LastHandId="jackpot"; V4->NudgesThisSpin=2;
    G.SavedRun=V4; G.bAtMenu=true;
    Test(G.ResumeRun() && G.LastHandId.IsNone() && G.NudgesThisSpin==0,TEXT("v4 history defaults"));
    // A saved graph owns its original IDs. Use the last of several starting
    // battles to detect any attempt to regenerate or renumber a legacy path.
    for (int32 Starts:{2,3})
    {
        G.StartNewRun();
        auto& Route=G.Route;
        Route=FSlatroRoute();
        auto AddNode=[&](int32 Floor,Node Type,TArray<int32> Next)
        {
            auto& N=Route.Nodes.AddDefaulted_GetRef();
            N.Floor=Floor; N.Type=Type; N.Next=MoveTemp(Next);
        };
        for (int32 i=0;i<Starts;++i)
            AddNode(1,Node::Battle,{Starts+FMath::Min(i,1)});
        AddNode(2,Node::Event,{Starts+2});
        AddNode(2,Node::Shop,{Starts+3});
        AddNode(3,Node::Workshop,{Starts+4});
        AddNode(3,Node::Elite,{Starts+5});
        AddNode(4,Node::Battle,{Starts+6});
        AddNode(4,Node::Event,{Starts+7});
        AddNode(5,Node::Shop,{Starts+8});
        AddNode(5,Node::Battle,{Starts+8});
        AddNode(6,Node::Boss,{});
        G.Gold=100;
        Test(Route.Valid() && !Route.HasSingleStart() && RoundTrip() && Route.CanEnter(Starts-1),
            TEXT("keep all legacy starts before the first choice"));
        Test(G.EnterNode(Starts-1) && RoundTrip(),TEXT("retain nonzero start during legacy battle"));
        G.RoundScore=G.TargetScore; G.FinishScore();
        const int32 GoldAtReward=G.Gold;
        Test(!G.EnterNode(Starts+1) && RoundTrip() && G.ClaimReward(-1) && !G.ClaimReward(-1) &&
            G.Gold==GoldAtReward+3 && RoundTrip(),TEXT("resume legacy reward without duplicate gold"));
        Test(!G.EnterNode(Starts) && G.EnterNode(Starts+1) && RoundTrip() && G.Buy(4) &&
            RoundTrip() && G.Sold(4) && !G.Buy(4),TEXT("legacy shop edge and purchases survive reload"));
        G.ContinueRun();
        Test(G.EnterNode(Starts+3),TEXT("legacy elite reached"));
        G.RoundScore=G.TargetScore; G.FinishScore();
        Test(G.OwnedTickets.Num()==1 && RoundTrip() && G.ClaimReward(-1) &&
            !G.ClaimReward(-1) && G.OwnedTickets.Num()==1,TEXT("elite ticket exactly once"));
        Test(G.EnterNode(Starts+5) && RoundTrip(),TEXT("legacy event resumes"));
        G.ContinueRun();
        Test(G.EnterNode(Starts+7),TEXT("legacy fifth floor"));
        G.RoundScore=G.TargetScore; G.FinishScore();
        Test(G.ClaimReward(-1) && G.EnterNode(Starts+8) && RoundTrip(),TEXT("legacy boss resumes"));
        G.RoundScore=G.TargetScore; G.FinishScore();
        Test(G.Ante==2 && Route.HasSingleStart() && Route.Path.IsEmpty() && RoundTrip(),
            TEXT("only next ante converts to single start"));
    }
    for (int32 I=0;I<64;++I)
    {
        G.Dice.Initialize(84000+I); G.StartNewRun();
        const auto Exits=G.Route.Nodes[0].Next;
        Test(!G.EnterNode(Exits[0]) && G.EnterNode(0) && !G.EnterNode(Exits.Last()),
            TEXT("branch locked before first battle"));
        G.RoundScore=G.TargetScore; G.FinishScore();
        const auto Cards=G.RewardChoices;
        Test(!G.EnterNode(Exits[0]) && RoundTrip() && Cards==G.RewardChoices && G.ClaimReward(0) &&
            !G.ClaimReward(0) && G.ActiveBag.Num()==1 && RoundTrip(),TEXT("branch unlocked after reward once"));
        auto* Branch=G.SavedRun.Get();
        for (int32 To:Exits)
        {
            G.SavedRun=Branch; G.bAtMenu=true;
            Test(G.ResumeRun() && !G.EnterNode(0) && G.EnterNode(To) && G.Route.Path.Num()==2 &&
                G.Route.Path.Last()==To && !G.EnterNode(To),TEXT("each restored second floor choice accepts one entry"));
        }
    }
    int32 Seen=0;
    for (int32 Run=0;Run<20;++Run)
    {
        G.Dice.Initialize(88600+Run);
        G.StartNewRun();
        G.OwnedTickets={"golden_lever","nudge_battery"}; G.Gold=500;
        Test(!G.EnterNode(G.Route.Nodes.Num()-1) && RoundTrip(),TEXT("start gate"));
        for (int32 F=1;F<=6;++F)
        {
            int32 Id=INDEX_NONE;
            for (int32 i=0;i<G.Route.Nodes.Num();++i)
                if (G.Route.CanEnter(i) && (Id==INDEX_NONE || Run%2)) Id=i;
            if (!G.Route.Nodes.IsValidIndex(Id)) {Test(false,TEXT("no outgoing route")); break;}
            const Node Type=G.Route.Nodes[Id].Type;
            Seen|=1<<int32(Type);
            Test(G.EnterNode(Id) && !G.EnterNode(Id) && RoundTrip(),TEXT("enter once and resume"));
            if (Type==Node::Shop)
            {
                const auto Stock=G.Offers;
                const int32 Cost=G.OfferPrice(4),Cash=G.Gold;
                Test(G.Buy(4) && RoundTrip() && G.Gold==Cash-Cost && G.Offers==Stock && G.Sold(4) && !G.Buy(4),TEXT("resume bought 5th"));
                Test(!G.EditReel(0,0,"cut",NAME_None),TEXT("shop cannot modify reel"));
                G.ContinueRun();
            }
            else if (Type==Node::Event || Type==Node::Workshop)
            {
                Test(!G.Buy(0),TEXT("no cross-node purchase"));
                if (Type==Node::Workshop)
                {
                    Test(G.EditReel(0,F,"enhance","foil") && RoundTrip() &&
                         G.ReelStrips[0][F].EnhancementId=="foil",TEXT("workshop resume"));
                    Test(!G.EditReel(0,F,"enhance","foil"),TEXT("reject duplicate upgrade"));
                }
                G.ContinueRun();
            }
            else
            {
                const int32 TicketsBefore=G.ReserveTickets.Num();
                G.RoundScore=G.TargetScore; G.FinishScore();
                if (Type==Node::Boss)
                {
                    Test(G.MaxBagSlots==5 && G.Ante==2 && G.Route.HasSingleStart() && G.Route.Current==INDEX_NONE,TEXT("next map once"));
                }
                else
                {
                    const int32 Before=G.Gold;
                    bool Ok=G.RewardChoices.Num()==3;
                    if (Type==Node::Elite)
                    {
                        for (FName Idx:G.RewardChoices) Ok&=G.Joker(Idx).Tier()!=ESlatroRarity::Common;
                        Ok&=G.ReserveTickets.Num()==TicketsBefore+1;
                    }
                    Test(Ok && RoundTrip() && G.ClaimReward(F==1?0:INDEX_NONE) && !G.ClaimReward(0) &&
                         G.Gold==Before+(F==1?0:3),TEXT("reward resume and claim once"));
                }
            }
            Test(G.Phase==P::MapSelect && RoundTrip() && !G.ClaimReward(-1),TEXT("map return resume"));
        }
    }
    Test(Seen==63,TEXT("all node types visited"));
    for (int32 B=0;B<3;++B)
    {
        G.StartNewRun();
        // v2 only knew the original three ante bosses and two endless variants.
        if (B==2) G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(Kind::HeavyLever));
        G.StartBlind(B); G.Gold=53;
        G.Phase=P::HubShopAndEvents; G.GenerateHubOffers();
        auto* Old=NewObject<USlatroRunSaveGame>();
        Old->Capture(G); Old->Version=2; Old->Route=FSlatroRoute(); Old->Offers.RemoveAt(4); Old->Offers[1]=NAME_None;
        Old->PurchasedMask=0;
        Old->Restore(G);
        const auto First=G.Route; const auto Stock=G.Offers;
        Old->Restore(G);
        Test(Old->CanRestore(G) && First.Valid() && First.SameAs(G.Route) && Stock==G.Offers && G.Sold(1) &&
            G.Gold==53 && G.Offers[5]==Old->Offers[4] && G.Dice.GetCurrentSeed()==Old->Seed,TEXT("deterministic legacy hub"));
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO MAP graphs=%d shops=%d trips=%d types=%d"),Graphs,StockOK,Trips,Seen);
    const int32 BeforeCircuits=Count;
    for (int32 i=1;i<=G.BossCount;++i)
    {
        SetBoss(Kind(i));
        Test(RoundTrip() && G.UpcomingBoss()==Kind(i) && G.Boss==Kind(i),TEXT("boss save"));
    }
    SetBoss(Kind::Overheat); Same("lemon");
    for (int32 n=1;n<=9;++n)
    {
        G.BuildQueue();
        const double HeatExpected=FMath::Max(1.,12.*(1.-.14*(n-1)));
        Test(FMath::IsNearlyEqual(G.Queue.Last().Mult,HeatExpected,.00001),TEXT("linear heat, floor one"));
    }
    SetBoss(Kind::Overheat); Same("lemon"); G.ScoredSpinsThisRound=1;
    G.AddCard("classic"); G.Boost=2; G.BuildQueue();
    Test(G.Queue.Last().Chips==3302 && G.Queue.Last().Mult==2,TEXT("heat after cartridge, before lever"));
    SetBoss(Kind::StaticNoise); Same("lemon"); G.Phase=P::Nudging;
    G.AddCard("lemon_battery"); G.AddCard("chain_reactor");
    G.AddCard("mid_core"); G.AddCard("vampire_reel");
    G.NoiseReel=2; G.ReelStrips[2][0].EnhancementId="gold";
    Test(RoundTrip() && G.NoiseReel==2,TEXT("noise persists while nudging"));
    G.BuildQueue();
    Test(G.Queue.Last().Chips==276 && G.Queue.Last().Mult==52 && G.Queue.Last().Money==6 &&
         G.ActiveBag.Last().Abilities[0].StoredMult==1.,TEXT("noise suppresses chips, enhancement, cartridge and repeat"));
    TSet<int32> Noise;
    for (int32 i=0;i<100;++i) { G.RollNoise(); Noise.Add(G.NoiseReel); }
    Test(Noise.Num()==5 && !Noise.Contains(INDEX_NONE),TEXT("noise covers all five reels"));
    SetBoss(Kind::HighVoltage); Same("lemon");
    G.AddCard("classic"); G.BuildQueue();
    Test(G.Queue.Last().Mult==16 && !G.DisabledCard(0),TEXT("one card exception"));
    G.AddCard("blueprint"); G.AddCard("compound_wizard");
    G.ActiveBag.Last().Abilities.Append(G.CreateJokerInstance("chain_reactor").Abilities);
    G.ActiveBag.Last().Abilities.Append(G.CreateJokerInstance("piggy_bank").Abilities);
    G.ActiveBag.Last().bIsCursed=true;
    G.BuildQueue();
    Test(G.DisabledCard(2) && G.Queue.Last().Mult==16 && G.Queue.Last().Chips==240 &&
        G.Queue.Last().Money==6 && !G.Queue.ContainsByPredicate([](const auto& Step){return Step.JokerIndex==2;}) &&
        G.ActiveBag.Last().Abilities[0].StoredMult==G.Joker("compound_wizard").InitialStoredMult,
        TEXT("voltage blocks fused hooks, curse, copy and growth"));
    Test(G.ReorderActiveBag(2,0) && G.DisabledCard(2) && !G.DisabledCard(0),TEXT("voltage follows rightmost"));
    G.BuildQueue();
    Test(G.Queue.Last().Chips==300 && G.Queue.Last().Money==5 && G.Queue.Last().Caption==G.Joker("piggy_bank").DisplayName,TEXT("reordered card works"));
    SetBoss(Kind::LockedReel); G.Phase=P::Nudging;
    Test(!G.NudgeReel(2,1) && !G.NudgeReel(2,-1) && G.NudgesLeft==4 && G.NudgeReel(3,1),
        TEXT("locked center only"));
    SetBoss(Kind::TaxMan); Same("lemon"); G.Gold=1; G.BuildQueue();
    Test(G.Queue.Last().Money==0,TEXT("tax never creates negative balance"));

    TSet<FName> Events;
    G.StartNewRun(); G.Phase=P::Event;
    for (int i=0;i<512;++i)
    {
        G.ActiveEventStations.Reset();
        G.GenerateHubOffers();
        if (G.ActiveEventStations.Num()==2 && G.ActiveEventStations[0]!=G.ActiveEventStations[1])
            for (FName Id:G.ActiveEventStations) Events.Add(Id);
        else Test(false,TEXT("invalid station pair"));
    }
    Test(Events.Num()==19,TEXT("all nineteen stations offered"));
    auto EventFixture=[&](FName Id)
    {
        G.StartNewRun();
        for (int32 Seed=1;Seed<200;++Seed)
        {
            G.Route.Generate(Seed);
            const int32 At=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==Node::Event;});
            if (At==INDEX_NONE) continue;
            G.Route.TraceTo(At);
            break;
        }
        G.Phase=P::Event; G.Gold=30;
        G.ActiveEventStations={Id,"fusion_forge"}; G.StockStations(27);
    };
    EventFixture("black_market");
    Test(!G.ChooseEvent("scrap_salvage",1,{}) && !G.ChooseEvent("black_market",3,{}),TEXT("reject absent event or branch"));
    Test(G.ChooseEvent("black_market",0,{}) && G.ActiveBag.Num()==1 && G.ActiveBag[0].bIsCursed &&
        G.Joker(G.ActiveBag[0].Abilities[0].JokerId).Tier()>=ESlatroRarity::Rare && G.Gold==30 &&
        RoundTrip() && !G.ChooseEvent("black_market",0,{}),TEXT("dealer empty bay, once"));
    EventFixture("black_market");
    G.StorageStash.Add(G.CreateJokerInstance("classic"));
    const FGuid Stored=G.StorageStash[0].InstanceUid;
    G.StorageStash[0].bIsCursed=true; G.Gold=5;
    Test(!G.ChooseEvent("black_market",1,Stored) && G.ResolvedChoices.IsEmpty(),TEXT("insufficient fee"));
    G.Gold=6;
    Test(G.ChooseEvent("black_market",1,Stored) && G.Gold==0 && !G.StorageStash[0].bIsCursed,TEXT("purify storage"));
    EventFixture("black_market");
    for (int32 i=0;i<G.MaxBagSlots+G.MaxStashSlots;++i) G.AddCard("classic");
    Test(!G.ChooseEvent("black_market",0,G.ActiveBag[0].InstanceUid) && !G.ActiveBag[0].bIsCursed &&
        G.ResolvedChoices.IsEmpty(),TEXT("full dealer trade is atomic"));
    EventFixture("overclock_bench");
    const auto Fuse=G.AddCard("compound_wizard");
    G.ActiveBag[0].Abilities.Append(G.CreateJokerInstance("classic").Abilities);
    G.ActiveBag[0].Abilities[1].Level=9;
    Test(G.ChooseEvent("overclock_bench",0,Fuse) && RoundTrip() &&
        G.ActiveBag[0].Abilities[0].Level==3 && G.ActiveBag[0].Abilities[1].Level==10 &&
        G.ActiveBag[0].Abilities[0].StoredMult==G.Joker("compound_wizard").InitialStoredMult,
        TEXT("overclock fused independent levels and cap"));
    G.ContinueRun(); G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(Kind::LessSpin));
    G.StartBlind(2);
    Test(G.SpinsLeft==2 && !G.PendingSpinPenalty,TEXT("penalty stacks with boss once"));
    G.StartBlind(3); Test(G.SpinsLeft==4,TEXT("following blind restored"));
    EventFixture("overclock_bench");
    for (auto& S:G.ReelStrips) for (auto& F:S) F.EnhancementId="holo";
    G.ReelStrips[0][0].EnhancementId=NAME_None;
    Test(!G.ChooseEvent("overclock_bench",1,{}) && G.ResolvedChoices.IsEmpty(),TEXT("no overwritten enhancements"));
    G.ReelStrips[4].Last().EnhancementId=NAME_None;
    Test(G.ChooseEvent("overclock_bench",1,{}) && RoundTrip() && !G.ReelStrips[0][0].EnhancementId.IsNone() &&
        !G.ReelStrips[4].Last().EnhancementId.IsNone() && G.ReelStrips[4][0].EnhancementId=="holo",
        TEXT("two free cells restored"));
    int32 Wins=0;
    bool SalvageOK=true;
    EventFixture("scrap_salvage");
    for (int32 Seed=1;Seed<=2048;++Seed)
    {
        G.OwnedTickets={"golden_lever","nudge_battery"}; G.ReserveTickets.Reset();
        G.Gold=30; G.ResolvedChoices.Reset(); G.Dice.Initialize(Seed);
        SalvageOK&=G.ChooseEvent("scrap_salvage",0,{}) && !G.ChooseEvent("scrap_salvage",1,{});
        if (G.Gold==40 && G.ReserveTickets.Num()==1) ++Wins;
        else SalvageOK&=G.Gold==24 && G.ReserveTickets.IsEmpty();
    }
    Test(SalvageOK && Wins>=960 && Wins<=1088,TEXT("salvage 50 percent and full ticket queue"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO CIRCUIT bosses=21 rotations=384 events=%d salvage=%d/2048 checks=%d"),
        Events.Num(),Wins,Count-BeforeCircuits);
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
    // Exercise the actual threshold comparison and payout, including fractional targets.
    for (int32 I=0;I<21;++I)
    {
        G.StartNewRun();
        G.OpenMap(1+I/3);
        G.Route.TraceTo(I%3==2?G.Route.Nodes.Num()-1:0);
        G.StartBlind(I);
        const double Required=FMath::CeilToDouble(G.TargetScore);
        const int32 Base=I<18?Rewards[I]:13+(I%3==2?5:I%3==1?3:0);
        G.Gold=29;
        G.SpinsLeft=1;
        G.RoundScore=Required-1;
        G.FinishScore();
        Test(G.Phase==P::Ready && G.Gold==29 && G.Cleared==0 && G.BlindReward==Base,
            TEXT("one point short does not clear"));
        G.RoundScore=Required;
        G.FinishScore();
        Test(G.Cleared==1 && G.Payout==Base+6 && G.Interest==5 && G.Gold==29+Base+6,
            TEXT("minimum integer score clears at capped interest"));
    }
    G.StartNewRun();
    G.Phase=P::Workshop;
    struct FEdit { FName Mode,Id; int32 Cost; };
    const FEdit Edits[]={{"replace","lemon",3},{"enhance","foil",3},{"add","cherry",4},{"add","seven",5},{"cut",NAME_None,4}};
    for (const auto& E:Edits)
    {
        const int32 Length=G.ReelStrips[0].Num();
        G.Gold=E.Cost-1;
        Test(G.EditCost(E.Mode,E.Id)==E.Cost && !G.EditReel(0,0,E.Mode,E.Id) &&
            G.Gold==E.Cost-1 && G.ReelStrips[0].Num()==Length,TEXT("workshop insufficient funds"));
        ++G.Gold;
        Test(G.EditReel(0,0,E.Mode,E.Id) && G.Gold==0,TEXT("workshop exact funds"));
    }
    G.Phase=P::Event;
    G.ActiveEventStations={"upgrade_altar"};
    const FGuid AltarCard=G.AddCard("classic");
    for (int32 I=0;I<4;++I)
    {
        const int32 Cost=4+I*3;
        G.Gold=Cost-1;
        Test(G.StationCost("upgrade_altar")==Cost && !G.UseUpgradeAltar(AltarCard) &&
            G.Gold==Cost-1 && G.AltarUseCount==I && G.UpgradeLevel("classic")==I+1,TEXT("altar rejected without charge"));
        ++G.Gold;
        Test(G.UseUpgradeAltar(AltarCard) && G.Gold==0 && G.AltarUseCount==I+1 &&
            G.UpgradeLevel("classic")==I+2,TEXT("altar escalation"));
    }
    G.StartNewRun();
    G.EnterNode(0);
    G.TargetScore=650; // A stage 3 save in the middle of a battle.
    G.RoundScore=640;
    Test(RoundTrip() && G.TargetScore==650 && G.RoundScore==640,TEXT("preserve legacy active threshold"));
    G.StartBlind(1);
    Test(G.TargetScore==1600 && G.BlindReward==6,TEXT("next blind adopts the new balance"));
    Test(G.CheckEnergy(),TEXT("all energy effects and guarded conversions"));
    Test(G.CheckDrive(),TEXT("all 32 drive cartridges in solo, fused and copied configurations"));
    Test(G.CheckMachine(),TEXT("machine order, ownership, recursion, settlement and save boundaries"));
    Test(G.CheckGears(),TEXT("gear links, settlement, event, workshop and migration"));
    Test(G.MeasureGears(),TEXT("gear draws and matched one-nudge scenarios"));
    Test(G.CheckWild(),TEXT("WILD controls, acquisition, boss parity and migration"));
    Test(G.MeasureWild(),TEXT("WILD matched stop benchmarks"));
    Test(G.CheckExpansion(),TEXT("54 independent and fused cartridge effects"));
    Test(G.CheckBayOrder(),TEXT("physical cartridge slots, copies, firing order and save migration"));
    Test(G.CheckStashDrag(),TEXT("stash transfers, swaps, layouts and atomic equipment changes"));
    Test(G.CheckStrategies(),TEXT("integrated strategies, bounded settlement and visible descriptions"));
    Test(G.CheckBosses(),TEXT("boss expansion, interactions, deck migration and matched stops"));
    Test(G.CheckStations(),TEXT("station weights, transactions, restoration and outcomes"));
    Test(G.SimulateRuns(800,0),TEXT("seeded campaign, economy and endless entry"));
    Test(G.SimulateRuns(800,6),TEXT("paired workshop reserve policy"));
    Test(G.SimulateRuns(800,0,true),TEXT("campaign with WILD selection"));
    Test(G.SimulateRuns(800,6,true),TEXT("reserve campaign with WILD selection"));
    Test(G.SimulateRuns(800,6,true,false,true),TEXT("campaign with automatic drive priority"));
    Test(G.SimulateRuns(800,6,true,false,false,1),TEXT("campaign with energy priority"));
    Test(G.SimulateRuns(800,6,true,false,false,2),TEXT("campaign with production before consumers"));
    Test(G.SimulateRuns(800,6,true,false,false,0,true),TEXT("campaign with free facilities"));
    Test(G.SimulateRuns(800,6,true,true),TEXT("campaign with WILD, gears and original nudge policy"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO tests: %d passed, %d failed"),Count-Failed,Failed);
    return Failed>0?1:0;
}
