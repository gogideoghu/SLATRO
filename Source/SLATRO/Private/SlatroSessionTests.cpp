#include "SlatroHUDWidget.h"
#include "Widgets/Input/SEditableText.h"
#include "SlatroKeywords.h"
#include "SlotDrumActor.h"
#include "Components/SceneComponent.h"
#include "SlatroRunSaveGame.h"
#include "SlatroAudioSubsystem.h"
#include "SlatroAudioFXSubsystem.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/HittestGrid.h"
#include "UnrealClient.h"
#include "UnrealEngine.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Engine/GameViewportClient.h"

namespace SlatroRunTest
{
    using Phase=ESlatroGamePhase;
    using Node=ESlatroMapNodeType;
    using Game=USlatroGameSubsystem;

    // One fixed policy for both the commandlet and real cabinet sessions.
    // Only the displayed choices and the three visible rows inform the next move.
    int32 NextNode(const Game& G)
    {
        int32 Best=INDEX_NONE, BestWeight=-1;
        for (int32 I=0;I<G.Route.Nodes.Num();++I)
        {
            if (!G.Route.CanEnter(I)) continue;
            const Node Type=G.Route.Nodes[I].Type;
            const int32 Weight=Type==Node::Workshop?5:Type==Node::Shop?4:Type==Node::Event?3:
                Type==Node::Elite && G.Ante==1?2:Type==Node::Elite?0:1;
            if (Weight>BestWeight) {Best=I; BestWeight=Weight;}
        }
        return Best;
    }

    int32 Value(const Game& G,FName Id,bool bPreferDrive,int32 EnergyPolicy)
    {
        if (EnergyPolicy && FSlatroEnergy::Owns(Id))
        {
            // Policy 2 keeps the same ranks and budgets but waits for a
            // compatible source before taking a dependent resource card.
            if (EnergyPolicy==2)
            {
                const bool Supply=Id=="micro_gen" || Id=="reel_gen" || Id=="nudge_gen" || Id=="jackpot_gen" || Id=="heat_gen";
                if (!Supply)
                {
                    const bool Power=G.HasDrive("micro_gen") || G.HasDrive("reel_gen") || G.HasDrive("nudge_gen") || G.HasDrive("jackpot_gen");
                    const bool Heat=G.HasDrive("heat_gen") || (Power && G.HasDrive("overvoltage"));
                    const bool Thermal=Id=="heat_amp" || Id=="heat_bank" || Id=="thermo_gen" || Id=="cooling_fan" ||
                        Id=="cooling_turbine" || Id=="overclock" || Id=="runaway" || Id=="immortal_engine" || Id=="critical_mass";
                    if (Id=="friction_gear" ? !G.Gears.Installed() : Thermal ? !Heat : !(Power || (Heat && G.HasDrive("thermo_gen"))))
                        return 0;
                }
            }
            if (Id=="heat_amp" || Id=="power_amp" || Id=="runaway" || Id=="power_chip") return 6;
            if (Id=="micro_gen" || Id=="heat_gen" || Id=="reel_gen" || Id=="nudge_gen") return 5;
            return 4;
        }
        // The alternate QA policy buys automatic effects. It does not inspect
        // future stops, spend free resources or alter the live draw weights.
        if (bPreferDrive)
        {
            if (Id=="parallel_cpu" || Id=="island_circuit" || Id=="dual_reader") return 6;
            if (Id=="adaptive_memory" || Id=="dual_motor") return 5;
            if (Id=="center_focus" || Id=="forecast_sensor") return 4;
        }
        if (Id=="chain_reactor" || Id=="compound_wizard" || Id=="all_in_jackpot") return 6;
        if (Id=="cherry_pop" || Id=="red_power" || Id=="triple_crown" || Id=="glass_alchemist" ||
            Id=="vampire_reel" || Id=="neon_overdrive" || Id=="high_roller") return 5;
        if (Id=="center_amp" || Id=="spin_addict" || Id=="last_stand" || Id=="golden_touch" ||
            Id=="odd_reels" || Id=="even_reels" || Id=="spare_spin" || Id=="neighbor_match") return 4;
        if (Id=="classic" || Id=="mid_core" || Id=="first_strike" || Id=="edge_sniper" ||
            Id=="cherry_chip" || Id=="nudge_master" || Id=="symmetry_mirror") return 3;
        return 1;
    }

    int32 Reward(const Game& G,bool bPreferDrive=false,int32 EnergyPolicy=0)
    {
        if (G.ActiveBag.Num()>=G.MaxBagSlots) return INDEX_NONE;
        int32 Best=INDEX_NONE, Rank=G.ActiveBag.Num()<2?0:1;
        for (int32 I=0;I<G.RewardChoices.Num();++I)
        {
            const int32 V=Value(G,G.RewardChoices[I],bPreferDrive,EnergyPolicy);
            if (V>Rank) {Best=I; Rank=V;}
        }
        return Best;
    }

    // Match a visible symbol on as many reels as possible. Use one nudge
    // per decision and recompute afterwards, including locked center reels.
    int32 Nudge(const Game& G,int32& Direction)
    {
        int32 Best=INDEX_NONE, BestRank=0;
        for (FName Id:{"cherry","lemon","bell","clover","diamond","crown","seven"})
        {
            int32 Same=0, Moves=0, Reel=INDEX_NONE, Step=0;
            for (int32 R=0;R<5;++R)
            {
                if (G.Cell(R).SymbolId==Id) {++Same; continue;}
                if (Moves>=G.NudgesLeft || !G.CanNudge(R)) continue;
                for (int32 D:{-1,1})
                {
                    if (G.Cell(R,D).SymbolId!=Id) continue;
                    ++Moves;
                    Reel=R;
                    Step=D;
                    break;
                }
            }
            const int32 Rank=100*(Same+Moves)+(Id=="cherry"?35:0)-Moves*6;
            if (Rank>BestRank) {BestRank=Rank; Best=Reel; Direction=Step;}
        }
        return BestRank>=300?Best:INDEX_NONE;
    }

    bool Service(Game& G,int32 Reserve=0,bool bPreferDrive=false,int32 EnergyPolicy=0)
    {
        if (G.Phase==Phase::Shop)
        {
            if (G.Offers.Num()!=8 || G.ComboOffers.Num()!=2 ||
                int32(G.Joker(G.Offers[0]).Tier())<(G.Ante==1?1:2)) return false;
            for (int32 Rank=6;Rank>=3;--Rank)
                for (int32 I=0;I<5;++I)
                {
                    if (Value(G,G.Offers[I],bPreferDrive,EnergyPolicy)!=Rank || (G.ActiveBag.Num()>=G.MaxBagSlots && !G.UpgradeLevel(G.Offers[I]))) continue;
                    const int32 Price=G.OfferPrice(I), Before=G.Gold;
                    if (Price>Before) continue;
                    if (!G.Buy(I) || !G.Sold(I) || G.Gold!=Before-Price || G.Buy(I)) return false;
                }
            for (FName Id:{"jackpot","four","fullhouse","triple"})
                if (G.ComboOffers.Contains(Id) && G.Gold>=G.LevelPrice(Id) && !G.UpgradeCombo(Id)) return false;
            if ((G.Offers[7]=="extra_spin" || G.Offers[7]=="extra_nudge") && G.Gold>=G.OfferPrice(7) && !G.Buy(7)) return false;
        }
        else if (G.Phase==Phase::Workshop)
        {
            // Spread replacements across all five strips, then enhance cherries.
            for (int32 I=0;I<12;++I)
                for (int32 R=0;R<5;++R)
                {
                    const auto& Strip=G.ReelStrips[R];
                    if (!Strip.IsValidIndex(I)) continue;
                    const FReelCell& Cell=Strip[I];
                    if (Cell.SymbolId=="cherry")
                    {
                        if (Cell.EnhancementId.IsNone() && G.Gold-Reserve>=G.EditCost("enhance","glass") &&
                            !G.EditReel(R,I,"enhance","glass")) return false;
                    }
                    else if (Strip[(I+Strip.Num()-1)%Strip.Num()].SymbolId!="cherry" && Strip[(I+1)%Strip.Num()].SymbolId!="cherry" &&
                             G.Gold-Reserve>=G.EditCost("replace","cherry") && !G.EditReel(R,I,"replace","cherry")) return false;
                }
        }
        else if (G.Phase==Phase::Event)
        {
            if (G.ActiveEventStations.Contains("scrap_salvage") && !G.ChooseEvent("scrap_salvage",1,{})) return false;
            if (G.ActiveEventStations.Contains("overclock_bench") && !G.ChooseEvent("overclock_bench",1,{})) return false;
            if (G.ActiveEventStations.Contains("upgrade_altar") && !G.ActiveBag.IsEmpty())
            {
                const auto& Card=G.ActiveBag[0];
                if (Card.Abilities[0].Level<10 && G.Gold>=G.StationCost("upgrade_altar") &&
                    !G.UseUpgradeAltar(Card.InstanceUid)) return false;
            }
        }
        else return false;
        return G.Gold>=0;
    }
}

#if WITH_EDITOR
bool USlatroGameSubsystem::CheckBayOrder()
{
    if (!bNoSave || GetWorld()) return false;
    using Container=ESlatroCardContainer;
    using Stage=ESlatroGamePhase;
    auto Bay=[](int32 Slot){ return FSlatroCardSlot{Container::Equipped,Slot}; };
    auto At=[&](int32 Slot)
    {
        const int32 Order=BayOrder(Slot);
        return ActiveBag.IsValidIndex(Order)?ActiveBag[Order].InstanceUid:FGuid{};
    };
    int32 Count=0,Errors=0;
    auto Verify=[&](bool Ok,const TCHAR* What)
    {
        ++Count;
        if (!Ok) {++Errors; UE_LOG(LogTemp,Error,TEXT("SLATRO bay failed %s"),What);}
    };
    auto Reset=[&]()
    {
        Dice.Initialize(104);
        BeginRun();
        EnterNode(0);
    };
    Reset();
    const FGuid A=AddCard("classic"),B=AddCard("compound_wizard"),C=AddCard("blueprint");
    auto& Wizard=ActiveBag[1];
    Wizard.Abilities.Add(CreateJokerInstance("chip_starter").Abilities[0]);
    Wizard.Abilities[0].Level=4;
    Wizard.Abilities[0].StoredMult=7.625;
    Wizard.Abilities[0].Learned.Add(ComboOrder[0]);
    Wizard.UpgradeCount=3;
    Wizard.bIsCursed=true;
    auto Intact=[&]()
    {
        const auto* Found=FindCard(B);
        return Found && Found->UpgradeCount==3 && Found->bIsCursed && Found->Abilities.Num()==2 &&
            Found->Abilities[1].JokerId=="chip_starter" && Found->Abilities[0].Level==4 &&
            Found->Abilities[0].StoredMult==7.625 && Found->Abilities[0].Learned.Contains(ComboOrder[0]);
    };
    auto Reload=[&](int32 Version)
    {
        auto* Snapshot=NewObject<USlatroRunSaveGame>();
        Snapshot->Capture(*this);
        Snapshot->Version=Version;
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(Snapshot,Bytes)) return false;
        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
        bAtMenu=true;
        return ResumeRun();
    };
    Verify(Reload(12) && BaySlots.IsEmpty() && At(0)==A && At(1)==B && Intact(),TEXT("v12 compact"));
    Verify(!MoveCard(B,Bay(0),Bay(1)) && !MoveCard(A,Bay(0),Bay(0)) && !MoveCard(A,Bay(0),Bay(4)) &&
        !MoveCard(A,Bay(0),{Container::Stash,MaxStashSlots}),TEXT("stale, same, invalid and out-of-range stash"));
    Verify(MoveCard(B,Bay(1),Bay(3)) && At(0)==A && !At(1).IsValid() && At(2)==C && At(3)==B &&
        Intact(),TEXT("empty socket keeps other positions"));
    Verify(Reload(USlatroRunSaveGame::CurrentVersion) && At(0)==A && !At(1).IsValid() && At(2)==C &&
        At(3)==B && Intact(),TEXT("sparse round trip"));
    auto* Invalid=NewObject<USlatroRunSaveGame>();
    Invalid->Capture(*this);
    Invalid->BaySlots={0,2,2};
    Verify(!Invalid->CanRestore(*this),TEXT("duplicate socket"));
    Invalid->BaySlots={0,2,4};
    Verify(!Invalid->CanRestore(*this),TEXT("out of range socket"));
    Invalid->BaySlots={2,0,1};
    Verify(!Invalid->CanRestore(*this),TEXT("unordered sockets"));
    auto Copied=[&]()
    {
        TArray<FName> Result;
        VisitAbilities([&](const FSlatroTrigger& T){ if (T.Source.Copied()) Result.Add(T.Source.Id); });
        return Result;
    };
    Verify(Copied()==TArray<FName>{"compound_wizard","chip_starter"},TEXT("copy both fused circuits"));
    Verify(MoveCard(A,Bay(0),Bay(3)) && Copied()==TArray<FName>{"classic"} && At(0)==B && At(3)==A &&
        Intact(),TEXT("retarget copy on swap"));
    Verify(MoveCard(C,Bay(2),Bay(3)) && Copied().IsEmpty(),TEXT("no card to right"));
    Verify(MoveCard(B,Bay(0),Bay(1)) && At(1)==B && !At(0).IsValid(),TEXT("hole before first card"));
    const FGuid D=AddCard("seven_chip");
    Verify(D.IsValid() && At(0)==D && At(1)==B && At(2)==A && At(3)==C && BaySlots.IsEmpty(),TEXT("acquire into hole"));
    Verify(MoveJokerBetweenBagAndStash(A) && MoveCard(B,Bay(1),Bay(3)) && MoveJokerBetweenBagAndStash(A) &&
        At(1)==A && At(3)==B && Intact(),TEXT("existing storage commands"));
    for (const auto Locked:{Stage::Spinning,Stage::Scoring,Stage::GameOver})
    {
        Phase=Locked;
        Verify(!MoveCard(B,Bay(3),Bay(1)) && !ReorderActiveBag(0,3) && At(3)==B,TEXT("phase lock"));
    }
    Reset();
    MaxBagSlots=8;
    TArray<FGuid> Expected;
    Expected.SetNum(8);
    for (int32 I=0;I<5;++I) Expected[I]=AddCard("classic");
    FRandomStream Moves(551);
    for (int32 I=0;I<512;++I)
    {
        const int32 From=Moves.RandRange(0,7),To=Moves.RandRange(0,7);
        const bool Valid=Expected[From].IsValid() && From!=To;
        const bool Moved=MoveCard(Expected[From],Bay(From),Bay(To));
        if (Valid) Expected.Swap(From,To);
        bool Same=ActiveBag.Num()==5 && Moved==Valid;
        for (int32 K=0;K<8;++K) Same&=At(K)==Expected[K];
        Verify(Same,TEXT("mixed sparse moves across pages"));
    }
    auto Score=[&](bool SwapOrder)
    {
        Reset();
        const FGuid Add=AddCard("classic");
        AddCard("no_nudge_zen");
        if (SwapOrder) Verify(MoveCard(Add,Bay(0),Bay(1)),TEXT("swap add and multiply"));
        ReelIndices.Init(0,5);
        for (auto& Strip:ReelStrips) Strip[0].SymbolId="lemon";
        BuildQueue();
        return Queue.Last().Mult;
    };
    const double First=Score(false),Second=Score(true);
    Verify(First>Second,TEXT("multiply after addition changes settlement"));
    UE_LOG(LogTemp,Display,TEXT("SLATRO bay checks %d errors %d; add-first %.3f multiply-first %.3f"),Count,Errors,First,Second);
    Reset();
    return Errors==0;
}

// Repeat identical stops and investments with the same abilities in one or two slots.
bool USlatroGameSubsystem::CheckExpansion()
{
    if (!bNoSave || GetWorld()) return false;
    struct FCase { FName Id, Line; };
    const FCase Cases[]={
        {"cherry_chip","cherry"}, {"lemon_zest","lemon"}, {"bell_chime","bell"},
        {"clover_coin","clover"}, {"diamond_spark","diamond"}, {"crown_glow","crown"},
        {"seven_chip","seven"}, {"chip_starter","lemon"}, {"high_card_aid","high"},
        {"one_pair_chip","pair"}, {"two_pair_plus","twopair"}, {"triple_chip","triple"},
        {"flush_chip","flush"}, {"red_power","cherry"}, {"yellow_power","lemon"},
        {"left_anchor","lemon"}, {"mid_core","lemon"}, {"piggy_bank","lemon"},
        {"nudge_chip","lemon"}, {"spare_spin","lemon"}, {"neighbor_match","lemon"},
        {"odd_reels","lemon"}, {"even_reels","lemon"}, {"foil_collector","lemon"},
        {"cherry_jam","cherry"}, {"cool_circuit","clover"}, {"fullhouse_amp","fullhouse"},
        {"reel_trimmer","lemon"}, {"ticket_broker","lemon"}, {"voucher_chip","lemon"},
        {"interest_coil","lemon"}, {"combo_scholar","lemon"}, {"streak_capacitor","lemon"},
        {"boss_hunter","lemon"}, {"left_retrigger","lemon"}, {"right_retrigger","lemon"},
        {"cherry_xmult","cherry"}, {"lemon_xmult","lemon"}, {"bell_resonance","bell"},
        {"clover_xmult","clover"}, {"diamond_prism","diamond"}, {"crown_monarch","crown"},
        {"twopair_xmult","twopair"}, {"fullhouse_xmult","fullhouse"}, {"nudge_overdrive","lemon"},
        {"no_nudge_zen","lemon"}, {"rich_multiplier","lemon"}, {"poly_conductor","lemon"},
        {"foil_overclock","lemon"}, {"stash_reactor","lemon"}, {"first_xmult","lemon"},
        {"symmetry_xmult","lemon"}, {"rainbow_xmult","high"}, {"elite_slayer","lemon"},
    };
    TSet<FName> Unique;
    int32 Matches=0;
    for (const FCase& Entry:Cases)
    {
        if (!Jokers->GetRowMap().Contains(Entry.Id)) return false;
        Unique.Add(Entry.Id);
        for (int32 Level:{1,2,10})
        {
            auto Score=[&](bool Fused)
            {
                Dice.Initialize(90054);
                BeginRun(); EnterNode(0);
                TArray<FName> Line;
                Line.Init(Entry.Line,5);
                if (Entry.Line=="high") Line={"cherry","bell","diamond","clover","seven"};
                if (Entry.Line=="pair") Line={"lemon","lemon","seven","cherry","diamond"};
                if (Entry.Line=="twopair") Line={"lemon","lemon","seven","seven","diamond"};
                if (Entry.Line=="triple") Line={"lemon","lemon","lemon","seven","diamond"};
                if (Entry.Line=="flush") Line={"bell","bell","lemon","lemon","crown"};
                if (Entry.Line=="fullhouse") Line={"lemon","lemon","lemon","bell","bell"};
                ReelIndices.Init(0,5);
                for (int32 I=0;I<5;++I) ReelStrips[I][0].SymbolId=Line[I];
                Gold=20; TargetScore=1; SpinsLeft=3;
                if (Entry.Id=="boss_hunter" || Entry.Id=="elite_slayer") BlindIndex=1;
                if (Entry.Id!="no_nudge_zen") NudgesThisSpin=UsedNudges=2;
                ReelStrips[0].Pop();
                ReelStrips[0][0].EnhancementId="poly";
                ReelStrips[1][0].EnhancementId="foil";
                OwnedTickets.Add("golden_lever");
                OwnedVouchers.Add(Vouchers->GetRowNames()[0]);
                StorageStash.Add(CreateJokerInstance("classic"));
                LastHandId=EvaluatePayline();
                AddCard(Entry.Id);
                ActiveBag[0].Abilities[0].Level=Level;
                if (Fused) ActiveBag[0].Abilities.Add(CreateJokerInstance("edge_sniper").Abilities[0]);
                else AddCard("edge_sniper");
                BuildQueue();
                return Queue.Last();
            };
            const auto Split=Score(false);
            const bool Fired=Queue.ContainsByPredicate([](const FScoringStep& Step){return Step.JokerIndex==0;});
            const int32 Bonus=ClearBonus;
            const auto Combined=Score(true);
            if (Fired && Split.Chips==Combined.Chips && Split.Mult==Combined.Mult &&
                Split.Money==Combined.Money && Bonus==ClearBonus) ++Matches;
            else UE_LOG(LogTemp,Error,TEXT("SLATRO fused mismatch %s L%d"),*Entry.Id.ToString(),Level);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO 90 expansion IDs=%d matched fusion cases=%d/162"),Unique.Num(),Matches);
    BeginRun(); EnterNode(0);
    NudgesThisSpin=UsedNudges=2;
    return Unique.Num()==54 && Matches==162 && Spin() && NudgesThisSpin==0 && UsedNudges==2;
}

bool USlatroGameSubsystem::SimulateRuns(int32 Runs,int32 Reserve,bool bChooseWild,bool bChooseGears,bool bPreferDrive,int32 EnergyPolicy,bool bFacilities)
{
    using P=ESlatroGamePhase;
    using namespace SlatroRunTest;
    if (!bNoSave || GetWorld() || Runs<=0) return false;
    int32 Arrivals[4]={}, Visits[3]={}, Spent[3]={}, Poor[3]={};
    int32 Battles=0, Spins=0, FirstWin=0, Resumes=0, Most=0, AtCap=0;
    int32 WildRuns=0,WildSpins=0,WildPicks=0;
    int32 FreeOffered=0,Used[3]={},Skipped=0;
    TSet<FName> Services;
    TArray<double> Totals;
    double Sum=0,SumSq=0;
    int32 Forged=0, WithGear=0, Complete=0, JointMoves=0;
    int32 DriveRewardOffers=0,DriveClaims=0,DriveStock=0,DriveBuys=0,DriveCost=0,DriveWins=0;
    int32 FirstDrive[3]={};
    int32 Presented=0,Claims=0,Stock=0,Bought=0,PricePaid=0,FirstUse[3]={};
    int64 Generated=0,Debited=0,Heated=0,Cooled=0;
    int32 Idle=0,Live=0;
    TSet<ESlatroBossGimmick> Bosses;
    TSet<FName> SeenCards;
    TArray<int32> Wallets[4];
    for (int32 Seed=1;Seed<=Runs;++Seed)
    {
        Dice.Initialize(Seed);
        BeginRun();
        int32 Steps=0;
        bool HasWild=false,UsedDrive=false,UsedEnergy=false;
        double Total=0;
        while (Phase!=P::GameOver)
        {
            if (++Steps>160 || Ante<1 || Ante>4 || Gold<0) return false;
            Most=FMath::Max(Most,Gold);
            if (Phase==P::MapSelect)
            {
                if (!Route.Valid() || !Route.HasSingleStart()) return false;
                if (Route.Path.IsEmpty())
                {
                    if (MaxBagSlots!=Ante+3 || TargetScore!=ComputeTargetScore(Ante,0) ||
                        BlindReward!=ComputeBlindReward(Ante,0)) return false;
                    ++Arrivals[Ante-1];
                    Wallets[Ante-1].Add(Gold);
                    if (Seed%25==0 || Arrivals[Ante-1]==1)
                    {
                        auto* Save=NewObject<USlatroRunSaveGame>();
                        Save->Capture(*this);
                        TArray<uint8> Bytes;
                        if (!UGameplayStatics::SaveGameToMemory(Save,Bytes)) return false;
                        SavedRun=Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
                        bAtMenu=true;
                        if (!ResumeRun() || !Route.SameAs(Save->Route) || BossDeck!=Save->BossDeck ||
                            Gold!=Save->Gold || Dice.GetCurrentSeed()!=Save->Seed || TargetScore!=Save->TargetScore ||
                            BlindReward!=Save->BlindReward || RunSpins!=Save->RunSpins) return false;
                        ++Resumes;
                    }
                    if (Ante==4)
                    {
                        if (!FirstWin) FirstWin=Seed;
                        DriveWins+=UsedDrive;
                        if (!EnterNode(NextNode(*this)) || TargetScore!=125000 || BlindReward!=7) return false;
                        break;
                    }
                }
                if (!EnterNode(NextNode(*this))) return false;
                if (Phase==P::Ready)
                {
                    ++Battles;
                    if (Boss!=ESlatroBossGimmick::None) Bosses.Add(Boss);
                    if (TargetScore!=EncounterTarget(Ante,BlindIndex%3,Boss) ||
                        BlindReward!=ComputeBlindReward(Ante,BlindIndex%3)) return false;
                }
            }
            else if (Phase==P::Ready)
            {
                if (!Spin() || Phase!=P::Nudging) return false;
                ++Spins;
                if (!UsedDrive)
                {
                    for (const auto& Card:ActiveBag)
                        for (const auto& Ability:Card.Abilities) UsedDrive|=IsDriveId(Ability.JokerId) && HasDrive(Ability.JokerId);
                    if (UsedDrive) ++FirstDrive[Ante-1];
                }
                int32 Dir=0;
                for (int32 Reel=Nudge(*this,Dir);Reel!=INDEX_NONE;Reel=Nudge(*this,Dir))
                {
                    if (!NudgeReel(Reel,Dir)) return false;
                    JointMoves+=(MovedMask & (MovedMask-1))!=0;
                    NextNudge=0; // No real-time pause between simulated inputs.
                }
                for (int32 R=0;R<5;++R) if (CanChooseWild(R)) {++WildSpins; break;}
                if (bChooseWild && AutoWild()) ++WildPicks;
                const bool Active=EnergyVisible();
                if (Active && !UsedEnergy) {UsedEnergy=true;++FirstUse[Ante-1];}
                const int32 Count=ScoredSpinsThisRound;
                if (!Settle() || Queue.IsEmpty() || ScoredSpinsThisRound!=Count+1) return false;
                while (Cursor<Queue.Num()) AdvanceScore();
                AdvanceScore();
                Total+=LastGain;
                if (Active)
                {
                    ++Live;
                    Idle+=!(Energy.Produced || Energy.Heated || Energy.Spent || Energy.Cooled || Energy.Power || Energy.Heat);
                    Generated+=Energy.Produced; Debited+=Energy.Spent;
                    Heated+=Energy.Heated; Cooled+=Energy.Cooled;
                }
                const int32 Before=Gold, Prize=BlindReward+SpinsLeft+(SpinsLeft>=2?2:0)+ClearBonus;
                const int32 BaseInterest=FMath::Min(5,Before/5);
                const bool Won=RoundScore>=TargetScore;
                if (Gold<0 || !FMath::IsFinite(RoundScore)) return false;
                FinishScore();
                if (Won)
                {
                    if (Interest!=BaseInterest || Payout!=Prize+BaseInterest || Gold!=Before+Payout) return false;
                    AtCap+=Interest==5;
                }
                else if (Gold!=Before || Phase!=(SpinsLeft?P::Ready:P::GameOver)) return false;
            }
            else if (Phase==P::Reward)
            {
                for (FName Id:RewardChoices) {SeenCards.Add(Id); DriveRewardOffers+=IsDriveId(Id); Presented+=FSlatroEnergy::Owns(Id);}
                const int32 Chosen=Reward(*this,bPreferDrive,EnergyPolicy);
                Claims+=RewardChoices.IsValidIndex(Chosen) && FSlatroEnergy::Owns(RewardChoices[Chosen]);
                DriveClaims+=RewardChoices.IsValidIndex(Chosen) && IsDriveId(RewardChoices[Chosen]);
                if (!ClaimReward(Chosen)) return false;
            }
            else if (IsService())
            {
                const int32 K=Phase==P::Shop?0:Phase==P::Workshop?1:2;
                ++Visits[K];
                int32 Prices[5]={};
                if (K==0)
                {
                    int32 Cheapest=MAX_int32;
                    for (int32 I=0;I<5;++I)
                    {
                        SeenCards.Add(Offers[I]);
                        Prices[I]=OfferPrice(I);
                        Cheapest=FMath::Min(Cheapest,Prices[I]);
                    }
                    Poor[0]+=Gold<Cheapest;
                }
                if (K==1) Poor[1]+=Gold<EditCost("replace","cherry");
                const int32 Before=Gold;
                if (!Service(*this,Reserve,bPreferDrive,EnergyPolicy)) return false;
                if (K==0)
                {
                    for (int32 Slot=0;Slot<5;++Slot)
                        if (IsDriveId(Offers[Slot]))
                        {
                            ++DriveStock;
                            if (Sold(Slot)) {++DriveBuys; DriveCost+=Prices[Slot];}
                        }
                        else if (FSlatroEnergy::Owns(Offers[Slot]))
                        {
                            ++Stock;
                            if (Sold(Slot)) {++Bought; PricePaid+=Prices[Slot];}
                        }
                }
                if (K==2)
                    for (FName Site:ActiveEventStations)
                    {
                        if (!Facility(Site)) continue;
                        ++FreeOffered;
                        if (!bFacilities) continue;
                        // First usable offer. Keep both slots on the same opportunity budget.
                        FSlatroStationPlan Plan;
                        Plan.Offer=0; Plan.Index=0; Plan.Destination=0;
                        Plan.Enhancement="foil"; Plan.Inserts={"seven"}; Plan.Symbol="seven"; Plan.Cuts={0};
                        if (!ActiveBag.IsEmpty()) Plan.Source=ActiveBag[0].InstanceUid;
                        if (ActiveBag.Num()>1) Plan.Target=ActiveBag[1].InstanceUid;
                        if (!PreviewStation(Site,Plan).Allowed()) {++Skipped;continue;}
                        if (!ApplyStation(Site,Plan)) return false;
                        ++Used[Ante-1];
                        Services.Add(Site);
                    }
                if (bChooseGears && K==2 && !Gears.Offers.IsEmpty())
                {
                    // Fill links from the left. Keep the old independent-reel nudge
                    // policy to make the cost of a poor coupling observable.
                    const int32 Link=Gears.Links.IndexOfByPredicate([](const auto& L){return L.Kind==ESlatroGear::None;});
                    if (Link>=0)
                    {
                        int32 Pick=0;
                        for (int32 I=1;I<Gears.Offers.Num();++I)
                            if (int32(Gears.Offers[I])>int32(Gears.Offers[Pick])) Pick=I;
                        if (!ClaimGear(Pick,Link)) return false;
                        ++Forged;
                        WithGear+=Link==0;
                        Complete+=Link==3;
                    }
                }
                if (!HasWild && K==2)
                {
                    for (const auto& Strip:ReelStrips) for (const auto& F:Strip) HasWild|=F.bWild;
                    WildRuns+=HasWild;
                }
                Spent[K]+=Before-Gold;
                ContinueRun();
                if (Phase!=P::MapSelect) return false;
            }
            else if (Phase==P::VictoryEndlessPrompt)
            {
                if (Ante!=3 || Route.Path.Num()!=6 || MaxBagSlots!=7) return false;
                ContinueRun();
                if (Ante!=4 || Phase!=P::MapSelect) return false;
            }
            else return false;
        }
        Sum+=Total; SumSq+=Total*Total; Totals.Add(Total);
    }
    Totals.Sort();
    UE_LOG(LogTemp,Display,TEXT("SLATRO FACILITY policy=%d reserve=%d wild=%d gears=%d drive=%d energy=%d offers=%d used=%d/%d/%d skipped=%d sites=%d totalMean=%.1f var=%.3g p50=%.0f p99=%.0f max=%.0f endless=%d"),
        int(bFacilities),Reserve,int(bChooseWild),int(bChooseGears),int(bPreferDrive),EnergyPolicy,FreeOffered,Used[0],Used[1],Used[2],Skipped,Services.Num(),Sum/Runs,SumSq/Runs-FMath::Square(Sum/Runs),Totals[(Runs-1)/2],Totals[(Runs-1)*99/100],Totals.Last(),Arrivals[3]);
    if (bFacilities && (FreeOffered!=Used[0]+Used[1]+Used[2]+Skipped || Services.IsEmpty())) return false;
    UE_LOG(LogTemp,Display,TEXT("SLATRO POWER policy=%d drive=%d reserve=%d wild=%d gears=%d rewards=%d/%d buys=%d/%d spent=%d first=%d/%d/%d active=%d idle=%d power=%lld/%lld heat=%lld/%lld endless=%d"),
        EnergyPolicy,int(bPreferDrive),Reserve,int(bChooseWild),int(bChooseGears),Claims,Presented,Bought,Stock,PricePaid,
        FirstUse[0],FirstUse[1],FirstUse[2],Live,Idle,Generated,Debited,Heated,Cooled,Arrivals[3]);
    if (EnergyPolicy && (!Bought || !Claims || !Generated || !Debited || !Heated || !Cooled)) return false;
    if (bChooseGears)
        UE_LOG(LogTemp,Display,TEXT("SLATRO GEARS campaign reserve=%d runs=%d owners=%d forged=%d filled=%d linkedInputs=%d endless=%d"),
            Reserve,Runs,WithGear,Forged,Complete,JointMoves,Arrivals[3]);
    UE_LOG(LogTemp,Display,TEXT("SLATRO DRIVE policy=%d reserve=%d wild=%d gears=%d rewards=%d/%d buys=%d/%d spent=%d firstEquipped=%d/%d/%d winsWithDrive=%d endless=%d"),
        int(bPreferDrive),Reserve,int(bChooseWild),int(bChooseGears),DriveClaims,DriveRewardOffers,DriveBuys,DriveStock,DriveCost,
        FirstDrive[0],FirstDrive[1],FirstDrive[2],DriveWins,Arrivals[3]);
    if (bPreferDrive && (!DriveBuys || !DriveClaims || !DriveWins)) return false;
    UE_LOG(LogTemp,Display,TEXT("SLATRO WILD campaign reserve=%d choose=%d runs=%d acquired=%d spins=%d available=%d changed=%d endless=%d"),
        Reserve,int(bChooseWild),Runs,WildRuns,Spins,WildSpins,WildPicks,Arrivals[3]);
    UE_LOG(LogTemp,Display,TEXT("SLATRO RUN reserve=%d seeds=1..%d firstWin=%d battles=%d spins=%d bosses=%d cards=%d resumes=%d"),
        Reserve,Runs,FirstWin,Battles,Spins,Bosses.Num(),SeenCards.Num(),Resumes);
    UE_LOG(LogTemp,Display,TEXT("SLATRO ECON visits=%d/%d/%d netSpend=%d/%d/%d unaffordable=%d/%d peak=%d capped=%d"),
        Visits[0],Visits[1],Visits[2],Spent[0],Spent[1],Spent[2],Poor[0],Poor[1],Most,AtCap);
    for (int32 I=0;I<4;++I)
    {
        auto& W=Wallets[I];
        if (W.IsEmpty()) return false;
        W.Sort();
        UE_LOG(LogTemp,Display,TEXT("SLATRO RUN A%d entered=%d gold min=%d p50=%d p90=%d max=%d"),
            I+1,Arrivals[I],W[0],W[(W.Num()-1)/2],W[(W.Num()-1)*9/10],W.Last());
    }
    return Bosses.Num()==BossCount && SeenCards.Num()==Jokers->GetRowNames().Num() && Arrivals[0]==Runs && FirstWin>0 && Resumes>=4;
}
#endif

void USlatroHUDWidget::TestSession()
{
    using Phase=ESlatroGamePhase;
    auto& G=*Game;
    const bool Proof=G.bNoSave && (SessionMode=="BayProof" || SessionMode=="ScoreProof" || SessionMode=="LeverProof" || SessionMode=="EndQA");
    if(!Proof && (!G.bSessionQA || G.bNoSave)) {SessionMode=NAME_None;return;}
    const bool Campaign=SessionMode=="RunFirst" || SessionMode=="RunSecond" || SessionMode=="RunFinal" || SessionMode=="RunEndless";
    SessionNext=Clock+.36f;
    auto Expect=[&](bool Ok,const TCHAR* Detail)
    {
        if(!Ok) ++SessionErrors;
        UE_LOG(LogTemp,Display,TEXT("SLATRO SESSION %s %d %s %s"),*SessionMode.ToString(),SessionStep-1,Ok?TEXT("PASS"):TEXT("FAIL"),Detail);
    };
    auto Finish=[&]()
    {
        if (Campaign || SessionMode.ToString().StartsWith(TEXT("Keywords")) || SessionMode.ToString().StartsWith(TEXT("Station")) || SessionMode.ToString().StartsWith(TEXT("Energy")) || SessionMode.ToString().StartsWith(TEXT("Drive")) || SessionMode.ToString().StartsWith(TEXT("Gear")) || SessionMode.ToString().StartsWith(TEXT("Wild")) || SessionMode.ToString().StartsWith(TEXT("Map")) || SessionMode.ToString().StartsWith(TEXT("Circuit")))
            Expect(!bLayoutWarning,TEXT("session text bounds and minimum size"));
        UE_LOG(LogTemp,Display,TEXT("SLATRO SESSION %s errors=%d"),*SessionMode.ToString(),SessionErrors);
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots")/(SessionMode.ToString()+(SessionErrors?TEXT("Fail.png"):TEXT("Pass.png"))),true,false);
        SessionMode="EndQA";
    };
    if(SessionMode=="EndQA")
    {
        SessionMode=NAME_None;
        UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);
        return;
    }
    if(Clock>((Campaign || SessionMode=="CircuitExpansion")?100:55)) {Expect(false,TEXT("timeout")); Finish();return;}
    auto Shot=[&](FString Name)
    {
        if (Drum && bWorkshopView && Drum->FixtureCount())
        {
            const float Error=Drum->LegendProjectionError();
            UE_LOG(LogTemp,Display,TEXT("SLATRO FASCIA %s parts=%d maxError=%.6f"),*Name,Drum->FixtureCount(),Error);
            Expect(Error<.05f,TEXT("legend corners align to the input drawing"));
        }
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots")/(Name+TEXT(".png")),true,false);
        UE_LOG(LogTemp,Display,TEXT("SLATRO SNAP %s | phase %d, gold %d, score %.17g, hits %d"),*Name,int(Game->Phase),Game->Gold,Game->RoundScore,Hits.Num());
    };
    if (SessionMode=="PopProof" && G.Phase==Phase::Scoring)
    {
        SessionNext=Clock;
        const auto& Live=ScorePops.Live;
        using K=FSlatroScorePops::EKind;
        const int32 Spin=G.RunSpins;
        if (SessionStep==3 && Live.ContainsByPredicate([&](const auto& P)
            {return P.Kind==K::Chips && P.Reel==0 && P.Amount==42. && Clock-P.Born>.05f;}))
        {
            Expect(Live.Last().bStill==(Spin==4),TEXT("motion setting applied"));
            Shot(FString::Printf(TEXT("PopReel%d"),Spin));
            SessionStep=Spin==1?4:5;
        }
        if (SessionStep==4 && Live.ContainsByPredicate([&](const auto& P)
            {return P.Kind==K::Multiply && P.Card==3 && FMath::IsNearlyEqual(P.Amount,1.85) && Clock-P.Born>.06f;}))
        {
            Shot(TEXT("PopFactor"));
            ++SessionStep;
        }
        if (G.bScoreCommitted && SessionStep==5)
        {
            const bool Large=Spin==5;
            if (!Large && Live.Num()==1 && Clock-Live[0].Born<.06f) return;
            Expect((Large?Live.IsEmpty():Live.Num()==1 && Live[0].Kind==K::Score && Live[0].Amount==G.LastGain)
                && !G.Settle() && !Drag.Active(),TEXT("one final gain or silent large result"));
            Shot(FString::Printf(TEXT("PopTotal%d"),Spin));
            ++SessionStep;
        }
        return;
    }
    if (Campaign && G.Phase==Phase::Scoring)
    {
        if (G.ShownJokers>0 && !G.bScoreCommitted)
            Shot(FString::Printf(TEXT("RunChain%d"),G.Ante));
        return;
    }
    if (SessionMode=="RapidProof" && G.Phase==Phase::Scoring)
    {
        SessionNext=Clock;
        if (SessionStep==7 && G.ShownJokers>=12 && !G.bOverloading)
        {
            Shot(TEXT("RapidChain"));
            SessionStep=8;
        }
        if (SessionStep==8 && G.bOverloading && Clock-OverloadStart>.14f)
        {
            Expect(G.ShownJokers==100 && JokerSoundIndex==100 && G.FastJokers==215 && ScorePops.Live.IsEmpty() &&
                !G.RoundScore && !G.Settle(),TEXT("exact 101st transition and no tail requests"));
            Shot(TEXT("RapidOverload"));
            SessionStep=9;
        }
        return;
    }
    if(SessionMode=="StreakRead" && SessionStep==5 && G.Phase==Phase::Scoring)
    {
        SessionNext=Clock;
        if(G.Display.JokerIndex==0)
        {
            Shot(TEXT("CapacitorScoring"));
            ++SessionStep;
        }
        return;
    }
    if(!Proof && (G.Writing() || G.Phase==Phase::Scoring || G.Phase==Phase::Spinning)) return;
    auto& App=FSlateApplication::Get();
    auto ClickAt=[&](FVector2f Center,bool HoverOnly=false,bool Secondary=false,bool Chord=false)
    {
        const auto& Geo=GetCachedGeometry();
        const FVector2f Size=Geo.GetLocalSize();
        const float Scale=CabinetScale(Size);
        const FVector2f Point=FVector2f(Geo.LocalToAbsolute((Size-FVector2f(1920,1080)*Scale)*.5f+Center*Scale));
        TSet<FKey> Buttons;
        if (SessionMode=="KeywordsWrite" || SessionMode=="KeywordsRead" || SessionMode=="MapBrief")
        {
            if (HoverOnly) ProofHover=Center;
            else ProofHover.Reset();
        }
        if(HoverOnly)
        {
            NativeOnMouseMove(Geo,FPointerEvent(FSlateApplication::CursorPointerIndex,Point,Point,Buttons,EKeys::Invalid,0,FModifierKeysState()));
            return;
        }
        auto Window=App.FindWidgetWindow(TakeWidget());
        if (!Window) { Expect(false,TEXT("missing game window")); return; }
        auto Items=Window->GetHittestGrid().GetBubblePath(Point,0.f,false,0);
        FWidgetPath Path(Items);
        UE_LOG(LogTemp,Display,TEXT("SLATRO Pointer (%.0f, %.0f) visible %d, window %d, hit path %d"),Point.X,Point.Y,int(GetVisibility()),Window->IsVisible(),Path.Widgets.Num());
        for (int32 i=0;i<Path.Widgets.Num();++i)
            UE_LOG(LogTemp,Display,TEXT("SLATRO Hit %s"),*Path.Widgets[i].Widget->ToString());
        const auto Send=[&](FKey Key,bool Down)
        {
            if (Down) Buttons.Add(Key); else Buttons.Remove(Key);
            const FPointerEvent Pointer(FSlateApplication::CursorPointerIndex,Point,Point,Buttons,Key,0,FModifierKeysState());
            if (Down) App.RoutePointerDownEvent(Path,Pointer);
            else App.RoutePointerUpEvent(Path,Pointer);
        };
        const FKey Key=Secondary?EKeys::RightMouseButton:EKeys::LeftMouseButton;
        if (Chord) Send(EKeys::LeftMouseButton,true);
        Send(Key,true);
        Send(Key,false);
        if (Chord) Send(EKeys::LeftMouseButton,false);
    };
    auto Click=[&](FName Name,int Index=0,bool HoverOnly=false)
    {
        const auto* Match=Hits.FindByPredicate([&](const auto& H){return H.Action==Name && H.Index==Index;});
        if (!Match && (Name=="settings" || Name=="menu") && Modal.IsNone() && !G.bAtMenu)
        {
            // Wait for Slate to paint the menu before targeting the underlying command.
            Match=Hits.FindByPredicate([](const auto& H){return H.Action=="optionsmenu";});
            if (Match) PendingMenuTest=Name;
        }
        if (!Match) {Expect(false,*FString(TEXT("missing ")).Append(Name.ToString())); return;}
        ClickAt(FVector2f(Match->Rect.GetCenter()),HoverOnly);
        if (SessionMode=="ScoreProof" && PendingMenuTest=="settings" && SessionStep==13)
            Shot(TEXT("CabinetMenu"));
    };
    if (!PendingMenuTest.IsNone())
    {
        FName Target=PendingMenuTest;
        PendingMenuTest=NAME_None;
        Expect(Modal=="optionsmenu",TEXT("menu on top rail"));
        if(Modal=="optionsmenu")
        {
            const auto Tool=[&](FName Action) {return Hits.ContainsByPredicate([&](const auto& H){return H.Action==Action;});};
            Expect(Tool("settings") && Tool("menu") && Tool("stats") && Tool("help") && Tool("close") &&
                !Tool("lever") && !Tool("settle"),TEXT("menu isolates the cabinet"));
            Click(Target);
            if (SessionMode=="ScoreProof" && Target=="settings" && SessionStep==13)
                Shot(TEXT("CabinetOptions"));
        }
        return;
    }
    auto Visit=[&](ESlatroMapNodeType Type)
    {
        for (int32 Seed=1;Seed<=200;++Seed)
        {
            G.Route.Generate(Seed);
            const int32 Id=G.Route.Nodes.IndexOfByPredicate([&](const auto& N){return N.Type==Type;});
            if (Id<0) continue;
            G.Route.TraceTo(Id); G.Route.Path.Pop(); G.Route.Current=G.Route.Path.Last();
            G.Phase=Phase::MapSelect;
            G.Dice.Initialize(27);
            return G.EnterNode(Id);
        }
        return false;
    };
    if (SessionMode=="MapPriceWrite" || SessionMode=="MapPriceRead")
    {
        const bool Read=SessionMode=="MapPriceRead";
        auto Pick=[&](FName Id){Click("picktype",G.Symbols->GetRowNames().IndexOfByKey(Id));};
        auto Enabled=[&](){return Hits.ContainsByPredicate([](const auto& H){return H.Action=="applyedit";});};
        auto Quote=[&](int32 Cost,int32 Balance)
        {
            return G.Gold==Balance && G.EditCost("replace","seven")==Cost &&
                G.SavedRun && G.SavedRun->Gold==Balance && G.SavedRun->PaidReplacements==G.PaidReplacements;
        };
        if (SessionErrors) {Finish();return;}
        switch (SessionStep++)
        {
        case 0:
            if (Read) {Click("resume");break;}
            G.BeginRun(); G.Gold=27;
            Expect(Visit(ESlatroMapNodeType::Workshop),TEXT("price workshop"));
            break;
        case 1:
            Expect(G.Phase==Phase::Workshop && (Read?Quote(8,19) &&
                G.ReelStrips[0][0].SymbolId=="seven" && G.ReelStrips[1][0].SymbolId=="bell":Quote(3,27)),
                TEXT("workshop price and strips at entry"));
            Click("reels");break;
        case 2: Click("pickcell",Read?2:0);break;
        case 3: Pick(Read?"cherry":"seven");break;
        case 4:
            Expect(Enabled() && (Read?Quote(8,19):Quote(3,27)),TEXT("selection has no charge"));
            Shot(Read?TEXT("PriceResumed"):TEXT("PriceFirst"));break;
        case 5: Click("applyedit");break;
        case 6:
            Expect(!Enabled() && (Read?Quote(12,11):Quote(5,24)),TEXT("successful purchase increments once"));
            Click("close");break;
        case 7: Click("reels");break;
        case 8: Click("pickcell",Read?3:1);break;
        case 9: Pick(Read?"crown":"lemon");break;
        case 10: Expect(!Enabled(),TEXT("same symbol disabled"));Pick("bell");break;
        case 11:
            Expect(Enabled()!=Read && (Read?Quote(12,11):Quote(5,24)),TEXT("shared quote across reels after reopen"));
            Shot(Read?TEXT("PriceShort"):TEXT("PriceSecond"));break;
        case 12:
            if (!Read) Click("applyedit");
            else Click("close");
            break;
        case 13:
            if (!Read) {Expect(Quote(8,19),TEXT("second purchase saved"));Finish();return;}
            Expect(Quote(12,11) && G.ReelStrips[3][0].SymbolId=="crown",TEXT("cancel leaves price intact"));
            Click("next");break;
        case 14:
            Expect(G.Phase==Phase::MapSelect && Visit(ESlatroMapNodeType::Workshop) && !G.PaidReplacements,
                TEXT("fresh workshop resets price"));
            break;
        case 15:
            Expect(Quote(3,11),TEXT("reset saved on entry"));
            Click("reels");break;
        case 16: Click("pickcell",3);break;
        case 17: Pick("bell");break;
        case 18: Expect(Enabled() && Quote(3,11),TEXT("reset visible and affordable"));Shot(TEXT("PriceReset"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="PopProof")
    {
        switch (SessionStep++)
        {
        case 0:
            G.BeginRun();
            for (FName Id:{"lemon_battery","classic","first_strike","lemon_xmult"}) G.AddCard(Id);
            G.EnterNode(0);
            G.SpinsLeft=6;
            G.TargetScore=1.e9;
            for (int32 R=0;R<5;++R) for (auto& Cell:G.ReelStrips[R])
            {
                Cell.SymbolId="lemon";
                if (R<3) Cell.EnhancementId=R==0?"foil":R==1?"holo":"poly";
            }
            G.OnStateChanged.Broadcast();
            break;
        case 1:
            G.Speed=G.RunSpins==1?2.f:G.RunSpins==2 || G.RunSpins==4?4.f:1.f;
            bReducedMotion=G.RunSpins==3;
            if (G.RunSpins==4) G.ExtraChips=10000;
            Click("lever"); break;
        case 2:
            Expect(G.Phase==Phase::Nudging && ScorePops.Live.IsEmpty(),TEXT("preview has no payouts"));
            Click("settle");
            SessionNext=Clock;
            break;
        case 6:
            Expect(ScorePops.Live.IsEmpty() && G.RunSpins==G.ScoredSpinsThisRound &&
                G.LastGain==(G.RunSpins==1?40077:G.RunSpins==5?1215968:31968),
                TEXT("chip, +mult, factor, gain and expiry"));
            if (G.RunSpins<5 && !SessionErrors) SessionStep=1;
            else Finish();
            break;
        default: Expect(false,TEXT("missed score cue"));Finish();break;
        }
        return;
    }
    if (SessionMode=="KeywordsWrite" || SessionMode=="KeywordsRead")
    {
        if (SessionErrors) { Finish(); return; }
        auto Visible=[&](FName Context)
        {
            return Hint.Context==Context && Hint.bVisible && Hint.Bounds.Left>=28 && Hint.Bounds.Right<=1892 &&
                Hint.Bounds.Top>=14 && Hint.Bounds.Bottom<=1048;
        };
        if (SessionMode=="KeywordsRead")
        {
            switch (SessionStep++)
            {
            case 0: Click("resume"); break;
            case 1:
                Expect(G.Phase==Phase::Ready && G.ActiveBag.Num()==4 && G.StorageStash.Num()==1 &&
                    G.Energy.Power==18 && G.Energy.Heat==42 && G.ActiveBag[1].Abilities.Num()==2 &&
                    G.CircuitPreview(G.ActiveBag[0].Abilities[0],0).Contains(TEXT("2회로")),TEXT("saved values, fused copy target"));
                Click("card",0,true); break;
            case 2: Expect(Visible("blueprint"),TEXT("copy hover after reload")); Shot(TEXT("CopyTip")); break;
            case 3: Click("stash"); break;
            case 4: Click("card",0,true); break;
            case 5: Expect(bStash && Visible("reverse_amp"),TEXT("storage hover")); Shot(TEXT("StashTip")); break;
            case 6: Click("bag"); break;
            case 7: ClickAt({825,870},true); break;
            case 8: Expect(Visible("gear_2"),TEXT("reverse gear")); Shot(TEXT("GearTip")); break;
            case 9: Expect(Visit(ESlatroMapNodeType::Shop),TEXT("shop")); break;
            case 10: Click("buy",4,true); break;
            case 11: Expect(Visible(G.Offers[4]) && !G.Sold(4),TEXT("shop right edge with no purchase")); Shot(TEXT("ShopTip")); break;
            case 12: Expect(Visit(ESlatroMapNodeType::Event),TEXT("event")); break;
            case 13: ClickAt({880,715},true); break;
            case 14:
                Expect(Hint.bVisible && Hint.Context.ToString().StartsWith(TEXT("event_")),TEXT("facility concepts"));
                Shot(TEXT("EventTip")); break;
            case 15: Click("keywords");break;
            case 16:
                Expect(Modal=="keywords",TEXT("book from hub"));
                // Context jumps can land on any page. Reset the list before testing Next.
                Click("clearquery");break;
            case 17: Expect(BookPage==0,TEXT("first page")); Click("bookpage",1); break;
            case 18: Expect(BookPage==1,TEXT("page navigation")); Click("close");break;
            case 19:
                Expect(Modal.IsNone() && G.Phase==Phase::Event,TEXT("same screen after reading"));
                Click("keywords");break;
            default:
            {
                // Exercise the actual cabinet layout, once per entry and cartridge.
                // Only the isolated QA profile is used and no fixture edits are saved.
                const int32 I=SessionStep-21;
                SessionNext=Clock;
                if (Matches.IsValidIndex(I))
                {
                    BookEntry=Matches[I];
                    BookPage=I/SlatroKeywords::PageSize;
                    break;
                }
                const int32 Card=I-Matches.Num();
                if (Card==0)
                {
                    CloseBook();
                    Selected=G.ActiveBag[0].InstanceUid;
                    Modal="card";
                    Mouse=FVector2f(-100,-100);
                }
                const auto Items=G.Jokers->GetRowNames();
                if (Items.IsValidIndex(Card))
                {
                    auto& A=G.ActiveBag[0].Abilities[0];
                    A=G.CreateJokerInstance(Items[Card]).Abilities[0];
                    A.Level=10;
                    InspectedCard.Invalidate();
                    break;
                }
                Expect(Card==146 && Matches.Num()==G.Keywords->GetRowMap().Num(),TEXT("all glossary and level 10 card panels"));
                ResetSelection();
                SessionNext=Clock+.36f;
                Finish();
                break;
            }
            }
            return;
        }
        switch (SessionStep++)
        {
        case 0: if (G.bHasSlot) G.DeleteRun(); break;
        case 1: Click("play");break;
        case 2: ClickAt({1100,410},true);break;
        case 3:
            UE_LOG(LogTemp,Display,TEXT("SLATRO map pointer %s, context %s, hover %.3f"),*Mouse.ToString(),
                *Hint.Context.ToString(),FPlatformTime::Seconds()-Hint.Started);
            Expect(Hint.bVisible && Hint.Context.ToString().StartsWith(TEXT("boss_")),TEXT("map boss concepts"));
            Shot(TEXT("BossTip"));break;
        case 4: Click("node");break;
        case 5:
            for (FName Id:{"blueprint","heat_amp","power_chip","gear_master","reverse_amp"}) G.AddCard(Id);
            G.ActiveBag[1].Abilities.Add(G.CreateJokerInstance("transmission").Abilities[0]);
            G.Gears.Links[0].Kind=ESlatroGear::Reverse;
            ++G.Gears.Earned[int32(ESlatroGear::Reverse)];
            G.Energy.Heat=42;
            G.Energy.Power=18;
            G.SaveRun();
            break;
        case 6: Click("card",1,true); break;
        case 7:
            Expect(Visible("heat_amp") && !Drag.Active(),TEXT("delayed tooltip and bounds"));
            Shot(TEXT("FusedTip")); break;
        case 8: ClickAt(FVector2f(Hint.Bounds.GetCenter()),true); break;
        case 9: Expect(Visible("heat_amp"),TEXT("mouse can reach the tooltip")); ClickAt({1820,1000},true); break;
        case 10: Expect(!Hint.bVisible,TEXT("hover exit")); Click("card",1);break;
        case 11: Expect(Modal=="card" && Inspected=="heat",TEXT("multi circuit detail")); Shot(TEXT("CardHeat")); break;
        case 12: ClickAt({760,430},true); break;
        case 13: Expect(Inspected=="factor",TEXT("term hover"));Click("keywords"); break;
        case 14:
            Expect(Modal=="keywords" && KeywordSearch && KeywordSearch->Field && BookEntry=="factor",TEXT("context jump"));
            if (KeywordSearch && KeywordSearch->Field)
            {
                const auto& Geo=KeywordSearch->Field->GetCachedGeometry();
                UE_LOG(LogTemp,Display,TEXT("SLATRO search region %s size %s"),*Geo.GetAbsolutePosition().ToString(),*Geo.GetAbsoluteSize().ToString());
            }
            Shot(TEXT("Book")); break;
        case 15: ClickAt({296,219}); break;
        case 16:
            Expect(KeywordSearch->Field->HasKeyboardFocus(),TEXT("native search hit test"));
            for (TCHAR Ch:FString(TEXT("HEAT"))) App.ProcessKeyCharEvent(FCharacterEvent(Ch,FModifierKeysState(),0,false));
            break;
        case 17:
            Expect(Query.Equals(TEXT("heat"),ESearchCase::IgnoreCase) && BookEntry=="heat",TEXT("English input"));
            Shot(TEXT("HeatSearch")); break;
        case 18: Click("related",0); break;
        case 19:
            Expect(Query.IsEmpty() && BookEntry=="overheat",TEXT("related jump beyond filter"));
            Click("filter",1);break;
        case 20:
            KeywordSearch->Field->SetText(FText::FromString(TEXT("역회전"))); break;
        case 21:
            Expect(Filter==1 && BookEntry=="reverse" && Matches.Num()==1,TEXT("Korean query and category"));
            Shot(TEXT("ReverseSearch")); break;
        case 22: Click("filter",2);break;
        case 23: Expect(Matches.IsEmpty() && BookEntry.IsNone(),TEXT("empty result"));Click("clearquery");break;
        case 24: Expect(!Filter && Matches.Num()==G.Keywords->GetRowMap().Num(),TEXT("clear query"));Click("entry",2);break;
        case 25:
            Expect(BookEntry==Matches[2],TEXT("index choice"));
            ClickAt({1390,485},false,true); Expect(Modal=="keywords",TEXT("right click inert"));
            Click("close"); break;
        case 26:
            Expect(Modal=="card" && Inspected=="factor" && G.RunSpins==0,TEXT("return to selection")); Click("close");break;
        case 27: Click("card",2,true);break;
        case 28:
            Expect(Visible("power_chip") && G.CircuitPreview(G.ActiveBag[2].Abilities[0],2).Contains(TEXT("+270 ")),TEXT("preview after reading"));
            Shot(TEXT("PowerTip"));break;
        case 29: ClickAt({195,858},true);break;
        case 30:
            Expect(Visible("hud_power") && G.Energy.Heat==42 && G.Energy.Power==18 && G.RunSpins==0,
                TEXT("read-only resources and gameplay"));
            Shot(TEXT("EnergyTip")); break;
        case 31: Click("keywords"); break;
        case 32: Expect(BookEntry=="power",TEXT("HUD to guide")); ClickAt({296,219});break;
        case 33:
        {
            FKeyEvent Escape(EKeys::Escape,FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(Escape);
            App.ProcessKeyUpEvent(Escape);
            break;
        }
        case 34: Expect(Modal.IsNone() && G.RunSpins==0,TEXT("Escape releases focused search only"));break;
        default: Finish();break;
        }
        return;
    }
    if (SessionMode=="DragWrite" || SessionMode=="DragRead" || SessionMode=="StashWrite" || SessionMode=="StashRead")
    {
        if (SessionErrors) {Finish();return;}
        const auto& Geo=GetCachedGeometry();
        const FVector2f Size=Geo.GetLocalSize();
        const float Scale=CabinetScale(Size);
        auto Window=App.FindWidgetWindow(TakeWidget());
        if (!Window) {Expect(false,TEXT("drag window")); Finish();return;}
        const FSlatroBayLayout Layout{G.CardCapacity(TrayContainer())};
        auto Center=[&](int32 Index){return FVector2f(Layout.Socket(Index).GetCenter());};
        auto IdAt=[&](int32 Index)
        {
            const int32 Order=G.BayOrder(Index);
            return G.ActiveBag.IsValidIndex(Order)?G.ActiveBag[Order].InstanceUid:FGuid{};
        };
        enum class Input { Down,Move,Up,RightDown,RightUp,Double };
        auto Send=[&](FVector2f At,Input Kind)
        {
            const auto Screen=[&](FVector2f P){return FVector2f(Geo.LocalToAbsolute((Size-FVector2f(1920,1080)*Scale)*.5f+P*Scale));};
            const auto Point=Screen(At);
            auto Items=Window->GetHittestGrid().GetBubblePath(Point,0.f,false,0);
            FWidgetPath Path(Items);
            const bool Right=Kind==Input::RightDown || Kind==Input::RightUp;
            TSet<FKey> Buttons;
            if (Kind!=Input::Up) Buttons.Add(EKeys::LeftMouseButton);
            if (Kind==Input::RightDown) Buttons.Add(EKeys::RightMouseButton);
            const FKey Button=Kind==Input::Move?EKeys::Invalid:Right?EKeys::RightMouseButton:EKeys::LeftMouseButton;
            const FPointerEvent E(FSlateApplication::CursorPointerIndex,Point,Screen(Mouse),Buttons,Button,0,FModifierKeysState());
            if (Kind==Input::Double) App.RoutePointerDoubleClickEvent(Path,E);
            else if (Kind==Input::Move) App.RoutePointerMoveEvent(Path,E,false);
            else if (Kind==Input::Down || Kind==Input::RightDown) App.RoutePointerDownEvent(Path,E);
            else App.RoutePointerUpEvent(Path,E);
        };
        auto Start=[&](int32 From,FVector2f End)
        {
            Send(Center(From),Input::Down);
            Send(End,Input::Move);
        };
        auto Drop=[&](int32 From,int32 To)
        {
            Start(From,Center(To));
            Send(Center(To),Input::Up);
        };
        auto Escape=[&]()
        {
            FKeyEvent E(EKeys::Escape,FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(E);
            App.ProcessKeyUpEvent(E);
        };
        if (SessionMode=="StashWrite" || SessionMode=="StashRead")
        {
            using Box=ESlatroCardContainer;
            auto Store=[](int32 I){return FSlatroCardSlot{Box::Stash,I};};
            auto Bay=[](int32 I){return FSlatroCardSlot{Box::Equipped,I};};
            auto Is=[&](FSlatroCardSlot Address,FName Name)
            {
                const auto* C=G.CardAt(Address);
                return C && C->Abilities[0].JokerId==Name;
            };
            auto Grown=[&](FSlatroCardSlot Address)
            {
                const auto* C=G.CardAt(Address);
                return Is(Address,"compound_wizard") && C->IsFused() && C->Abilities[0].StoredMult==4.75 &&
                    C->Abilities[0].Level==3 && C->Abilities[1].JokerId=="chip_starter" && C->UpgradeCount==2;
            };
            const FVector2f Outside(1070,475),BagTab(653,192);
            auto Dwell=[&]()
            {
                Expect(Drag.SwitchAt>0,TEXT("switch armed"));
                AdvanceDrag(Drag.SwitchAt+.001);
            };
            if (SessionMode=="StashRead")
            {
                switch (SessionStep++)
                {
                case 0: Expect(G.bHasSlot && G.SavedRun && G.SavedRun->Version==USlatroRunSaveGame::CurrentVersion,TEXT("current stash on disk"));break;
                case 1: Click("resume");break;
                case 2:
                    Expect(G.BaySlots==TArray<int32>{0,1,2} || G.BaySlots.IsEmpty(),TEXT("compact equipped after reload"));
                    Expect(Grown(Bay(1)) && Is(Bay(0),"blueprint") && !G.CardAt(Bay(3)) &&
                        G.StashSlots==TArray<int32>{2,3} && Is(Store(2),"heat_amp") && Is(Store(3),"seven_chip"),
                        TEXT("restored exact slots and fused growth"));
                    Click("stash");break;
                case 3: Shot(TEXT("StashRestored"));Click("card",0);break;
                case 4:
                    Expect(Modal=="card" && G.CardAt(Store(2)) && Selected==G.CardAt(Store(2))->InstanceUid,
                        TEXT("sparse stash details")); Escape();break;
                case 5: Click("bag");break;
                case 6: Click("lever");break;
                case 7:
                    Expect(G.Phase==Phase::Nudging,TEXT("stopped in nudge phase"));
                    Start(1,Outside);Dwell();
                    Send(Center(2),Input::Up);
                    Expect(Grown(Store(2)) && Is(Bay(1),"heat_amp"),TEXT("nudge transfer"));
                    break;
                case 8:
                    Click("settle");
                    Expect(G.Phase==Phase::Scoring && !G.Queue.ContainsByPredicate([](const auto& Step)
                        {return Step.Caption.Contains(TEXT("복리 마법사"));}),TEXT("stored circuit not copied or fired"));
                    Start(2,BagTab); Send(BagTab,Input::Up);
                    Expect(!Drag.Active() && Grown(Store(2)),TEXT("scoring rejects stash drag"));
                    break;
                default: Expect(G.RunSpins==1 && !G.Settle(),TEXT("single settlement"));Finish();break;
                }
                return;
            }
            switch (SessionStep++)
            {
            case 0: if(G.bHasSlot) G.DeleteRun();break;
            case 1: Click("play");break;
            case 2: Click("node");break;
            case 3:
            {
                for (FName Id:{"blueprint","compound_wizard","classic","seven_chip","heat_amp"}) G.AddCard(Id);
                auto& C=G.ActiveBag[1];
                C.UpgradeCount=2; C.Abilities[0].Level=3; C.Abilities[0].StoredMult=4.75;
                C.Abilities.Add(G.CreateJokerInstance("chip_starter").Abilities[0]);
                G.SaveRun();
                break;
            }
            case 4:
            {
                Send(Center(1),Input::Down);
                Send(Center(1)+FVector2f(7.f/Scale,0),Input::Move);
                Expect(Drag.Active() && !Drag.bMoving,TEXT("7 Slate units stay a click"));
                Send(Center(1)+FVector2f(9.f/Scale,0),Input::Move);
                Expect(Drag.bMoving,TEXT("9 Slate units drag"));
                Send(FVector2f(959,227),Input::Move);
                Expect(Drag.SwitchAt<0,TEXT("gap does not switch"));
                Send(FVector2f(959,305+11.f/Scale),Input::Move);
                Expect(Drag.SwitchAt<0,TEXT("inside 12 unit buffer"));
                Send(Outside,Input::Move);
                AdvanceDrag(Drag.SwitchAt-.001);
                Expect(!bStash && Drag.SwitchAt>0,TEXT("no early switch"));
                Send(Center(2),Input::Move); AdvanceDrag(FPlatformTime::Seconds()+1.);
                Expect(!bStash && Drag.SwitchAt<0,TEXT("re-entry disarms"));
                Send(Outside,Input::Move);
                ProofDragSession=Drag.Session;
                Shot(TEXT("StashBefore"));break;
            }
            case 5:
                Expect(bStash && Drag.Session==ProofDragSession && Drag.bMoving && HasMouseCapture() &&
                    Drag.Card==IdAt(1) && Grown(Bay(1)) && !G.CardAt(Store(3)),TEXT("same captured session after real dwell"));
                Shot(TEXT("StashAfter"));
                G.SaveRun();break;
            case 6:
                Expect(G.SavedRun && G.SavedRun->ActiveBag.Num()==4 && G.SavedRun->StorageStash.Num()==1 &&
                    G.SavedRun->ActiveBag[1].InstanceUid==Drag.Card,TEXT("mid-drag save captures only committed state"));
                Send(Center(3)+FVector2f(-58,46),Input::Move);
                Send(Center(3),Input::RightDown); Send(Center(3),Input::RightUp);
                Expect(bStash && Drag.Target.Index==3 && Drag.Session==ProofDragSession && HasMouseCapture() &&
                    !Hint.bVisible && Modal.IsNone(),TEXT("right-click keeps capture and target without tooltips"));
                Shot(TEXT("StashPreview"));break;
            case 7:
                Send(Center(3),Input::Up);
                Expect(!Drag.Active() && bStash && Grown(Store(3)) && !G.CardAt(Bay(1)) && Is(Bay(2),"classic"),
                    TEXT("dropped into exact storage socket"));Shot(TEXT("StashStored"));break;
            case 8:
                Drop(3,2);Drop(2,0);
                Expect(Grown(Store(0)) && Is(Store(2),"heat_amp") && !G.CardAt(Store(3)),TEXT("reorder within storage"));
                Start(0,BagTab);break;
            case 9:
                Expect(!bStash && Drag.bMoving && HasMouseCapture(),TEXT("hover equipped tab"));
                Send(Center(1),Input::Up);
                Expect(bStash && Grown(Bay(1)) && !G.CardAt(Store(0)),TEXT("equip and stay in storage"));break;
            case 10: Click("bag");break;
            case 11: Start(1,Outside);break;
            case 12:
                Send(Center(2)+FVector2f(-60,50),Input::Move);
                Expect(bStash && Grown(Bay(1)) && Is(Store(2),"heat_amp"),TEXT("preview has not swapped yet"));
                Shot(TEXT("StashSwap"));break;
            case 13:
                Send(Center(2),Input::Up);
                Expect(bStash && Grown(Store(2)) && Is(Bay(1),"heat_amp"),TEXT("cross swap"));
                Shot(TEXT("StashSwapped"));break;
            case 14:
                Start(2,BagTab);Dwell(); Send(Center(1),Input::Up);
                Expect(bStash && Grown(Bay(1)) && Is(Store(2),"heat_amp"),TEXT("reverse swap"));
                Start(2,BagTab); Dwell(); Escape(); Send(Center(3),Input::Up);
                Expect(bStash && !Drag.Active() && Modal.IsNone() && Is(Store(2),"heat_amp"),TEXT("cross escape"));
                Start(2,BagTab); Dwell(); ApplicationActive(false); Send(Center(3),Input::Up);
                Expect(!Drag.Active() && bStash && Is(Store(2),"heat_amp"),TEXT("cross focus loss"));
                break;
            case 15: Click("bag");break;
            case 16:
            {
                Start(1,Outside); Dwell(); Send(BagTab,Input::Move); Dwell();
                Send(Outside,Input::Move); AdvanceDrag(FPlatformTime::Seconds()+2.);
                Expect(!bStash && Drag.bOpenedStash && Drag.SwitchAt<0,TEXT("no automatic oscillation"));
                Send(Outside,Input::Up);
                Expect(!Drag.Active() && Grown(Bay(1)),TEXT("outside drop cancelled"));
                Start(1,Outside); Dwell();
                G.ActiveBag[1].Abilities[0].StoredMult+=1;
                Send(Center(2),Input::Up);
                G.ActiveBag[1].Abilities[0].StoredMult-=1;
                Expect(!bStash && !Drag.Active() && Grown(Bay(1)),TEXT("source mutation rejects stale drop"));
                Start(1,Outside); Dwell();
                ++G.StorageStash[0].UpgradeCount;
                Send(Center(2),Input::Up);
                Expect(!bStash && !Drag.Active() && Grown(Bay(1)),TEXT("target mutation rejects stale drop"));
                for (int32 I=0;I<3;++I) G.AddCard("classic");
                break;
            }
            case 17:
                Start(1,Outside); Dwell(); Send(Center(2),Input::Up);
                Expect(bStash && G.StorageStash.Num()==4 && Grown(Store(2)) && Is(Bay(1),"heat_amp"),
                    TEXT("full storage swap"));
                Start(2,BagTab);Dwell(); Send(Center(1),Input::Up);
                Expect(Grown(Bay(1)) && Is(Store(2),"heat_amp"),TEXT("full reverse swap"));
                break;
            case 18:
                for (int32 I=0;I<3;++I)
                {
                    const auto* Temp=G.StorageStash.FindByPredicate([](const auto& Item){return Item.Abilities[0].JokerId=="classic";});
                    if (Temp) G.Sell(Temp->InstanceUid);
                }
                if (Is(Store(0),"heat_amp")) Drop(0,2);
                Click("bag");break;
            case 19: Start(3,Outside);Dwell(); Send(Center(3),Input::Up);break;
            default:
                Expect(bStash && !Drag.Active() && G.SavedRun && G.SavedRun->StashSlots==TArray<int32>{2,3} &&
                    G.SavedRun->ActiveBag.Num()==3 && Grown(Bay(1)),TEXT("last committed stash layout"));
                Finish();break;
            }
            return;
        }
        if (SessionMode=="DragRead")
        {
            switch (SessionStep++)
            {
            case 0:
                Expect(G.bAtMenu && G.SavedRun && G.SavedRun->Version==
                    (FParse::Param(FCommandLine::Get(),TEXT("SlatroFromV13"))?13:USlatroRunSaveGame::CurrentVersion),
                    TEXT("disk snapshot")); break;
            case 1: Click("resume"); break;
            case 2:
                Expect(G.SavedRun && G.SavedRun->Version==USlatroRunSaveGame::CurrentVersion &&
                    G.StashSlots.IsEmpty(),TEXT("current schema after resume"));
                Expect(G.Phase==Phase::Ready && G.ActiveBag.Num()==3 && G.BaySlots==TArray<int32>{1,2,5} &&
                    G.ActiveBag[0].Abilities[0].JokerId=="blueprint" && G.ActiveBag[1].IsFused() &&
                    G.ActiveBag[1].Abilities[0].Level==3 && G.ActiveBag[1].Abilities[0].StoredMult==3.25 &&
                    G.ActiveBag[2].Abilities[0].JokerId=="classic",TEXT("reopened layout and growth"));
                Shot(TEXT("DragRestored")); break;
            case 3:
                Click("lever"); Drop(1,2);
                Expect(!Drag.Active() && G.Phase==Phase::Spinning && G.RunSpins==1 &&
                    G.ActiveBag[0].Abilities[0].JokerId=="blueprint",TEXT("spin locks drag"));break;
            case 4:
                Expect(G.Phase==Phase::Nudging,TEXT("stops"));
                Drop(1,2);
                Expect(G.ActiveBag[0].IsFused(),TEXT("nudge window permits swap"));
                Drop(2,1);break;
            case 5:
                Click("settle"); Drop(1,2);
                Expect(!Drag.Active() && G.Phase==Phase::Scoring && G.ActiveBag[0].Abilities[0].JokerId=="blueprint" &&
                    G.Queue.ContainsByPredicate([](const auto& Step){return Step.JokerIndex==0 && Step.Caption.StartsWith(TEXT("복사"));}),
                    TEXT("score locked with copied circuit first"));break;
            default: Expect(G.RunSpins==1 && !G.Settle(),TEXT("no repeated settlement")); Finish();break;
            }
            return;
        }
        switch (SessionStep++)
        {
        case 0: if (G.bHasSlot) G.DeleteRun(); break;
        case 1: Click("play");break;
        case 2: Click("node");break;
        case 3:
            G.MaxBagSlots=6;
            G.AddCard("classic");
            G.AddCard("compound_wizard");
            G.AddCard("blueprint");
            G.ActiveBag[1].Abilities[0].Level=3;
            G.ActiveBag[1].Abilities[0].StoredMult=3.25;
            G.ActiveBag[1].Abilities.Add(G.CreateJokerInstance("chip_starter").Abilities[0]);
            break;
        case 4:
            Send(Center(0),Input::Down);
            Send(Center(0)+FVector2f(1,0),Input::Move);
            Expect(Drag.Active() && !Drag.bMoving && Modal.IsNone(),TEXT("below drag threshold"));
            Send(Center(0),Input::Up);
            Expect(Modal=="card" && Selected==IdAt(0),TEXT("short click still opens details"));break;
        case 5: Escape();break;
        case 6:
            Start(0,Center(1)+FVector2f(-40,54));
            Expect(Drag.bMoving && Drag.Target.Index==1 && IdAt(0)==Drag.Card && G.BaySlots.IsEmpty(),TEXT("drag is only a preview"));
            Send(Center(1),Input::RightDown); Send(Center(1),Input::RightUp);
            Expect(Drag.bMoving && Modal.IsNone() && IdAt(0)==Drag.Card,TEXT("right button inert"));
            Shot(TEXT("DragSwap"));break;
        case 7:
            Send(Center(1),Input::Up);
            Expect(!Drag.Active() && G.ActiveBag[0].IsFused() && G.ActiveBag[1].Abilities[0].JokerId=="classic",
                TEXT("occupied swap"));break;
        case 8:
        {
            const FGuid First=IdAt(0);
            const FVector2f Outside(617,460);
            Start(0,Outside); Send(Outside,Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First && Glide.Card==First,TEXT("outside returns"));
            Start(0,Center(1)); Send(Center(0),Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First && Modal.IsNone(),TEXT("same slot release"));
            Start(0,Center(2)); Escape(); Send(Center(2),Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First && Modal.IsNone(),TEXT("escape cancels without back"));
            Start(0,Center(1)); ApplicationActive(false); Send(Center(1),Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First,TEXT("deactivation cancels"));
            Start(0,Center(1)); App.GetUser(0)->ReleaseCursorCapture(); Send(Center(1),Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First,TEXT("capture loss cancels"));
            Start(0,Center(1));
            Expect(!DragValid(Geo.MakeChild(Size*.5f,FSlateLayoutTransform(2.f))),TEXT("DPI invalidates geometry"));
            CancelCardPress(); Send(Center(1),Input::Up);
            Start(0,Center(1)); Act("settings"); Send(Center(1),Input::Up);
            Expect(!Drag.Active() && IdAt(0)==First && bSettings,TEXT("screen change cancels"));
            break;
        }
        case 9: Escape();break;
        case 10:
        {
            const FGuid First=IdAt(0);
            Start(0,Center(3)+FVector2f(-38,61));
            Expect(Drag.Target.Index==3 && First==IdAt(0) && !IdAt(3).IsValid(),TEXT("empty preview"));
            Shot(TEXT("DragEmpty"));break;
        }
        case 11:
        {
            const FGuid First=IdAt(0);
            Send(Center(3),Input::Up);
            Expect(!IdAt(0).IsValid() && IdAt(3)==First && G.ActiveBag.Num()==3,TEXT("exact empty destination"));
            Send(Center(3),Input::Double);
            Send(Center(4),Input::Move); Send(Center(4),Input::Up);
            Expect(IdAt(4)==First,TEXT("Windows double-click re-grab"));
            Drop(4,2); Drop(4,1);
            Expect(IdAt(2)==First && G.ActiveBag[0].Abilities[0].JokerId=="blueprint" &&
                G.ActiveBag[2].Abilities[0].JokerId=="classic",TEXT("rapid re-grab without repaint"));
            break;
        }
        case 12: Start(4,FVector2f(1480,230));break;
        case 13: break;
        case 14:
            Expect(Page==1 && Drag.bMoving,TEXT("hover next page"));
            Send(Center(5),Input::Move); Send(Center(5),Input::Up);
            Expect(IdAt(5).IsValid() && !IdAt(4).IsValid() && G.ActiveBag.Num()==3,TEXT("second page drop"));
            break;
        default:
            Expect(G.SavedRun && G.SavedRun->BaySlots==TArray<int32>{1,2,5} &&
                G.SavedRun->ActiveBag.Num()==3 && G.SavedRun->ActiveBag[1].InstanceUid==IdAt(2),
                TEXT("latest async snapshot without manual save")); Finish();break;
        }
        return;
    }
    if (SessionMode=="PointerProof")
    {
        using Node=ESlatroMapNodeType;
        auto Press=[&](FKey Key)
        {
            const FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(Event);
            App.ProcessKeyUpEvent(Event);
        };
        // Route complete secondary clicks through the active Slate hit path, including a chord.
        auto Probe=[&](FName Target=NAME_None,bool Chord=false)
        {
            FVector2f Center(40,72);
            if (!Target.IsNone())
            {
                const auto* Hit=Hits.FindByPredicate([&](const auto& H){return H.Action==Target && H.Index==0;});
                if (!Hit) {Expect(false,*FString(TEXT("missing probe target ")).Append(Target.ToString()));return;}
                Center=FVector2f(Hit->Rect.GetCenter());
            }
            ClickAt(Center,true);
            const auto State=[&]()
            {
                return MakeTuple(G.Phase,G.bAtMenu,Modal,bSettings,bStash,bSwapping,Selected,StationId,bQuitAfterWrite,
                    G.Route.Current,G.RunSpins,G.NudgesLeft,G.SpinsLeft,G.ScoredSpinsThisRound,G.RoundScore,
                    G.Gold,G.PurchasedMask,G.ReelIndices,G.Dice.GetCurrentSeed(),LeverFocused());
            };
            const auto Before=State();
            for (int32 I=0;I<5;++I)
            {
                ClickAt(Center,false,true,Chord);
                if (!(Before==State())) {Expect(false,TEXT("secondary input changed navigation or game state"));return;}
            }
            Expect(true,TEXT("five secondary down/up pairs preserve state"));
        };
        if (SessionErrors) {Finish();return;}
        switch (SessionStep++)
        {
        case 0:
        {
            auto Window=App.FindWidgetWindow(TakeWidget());
            if (!Window || !Window->GetNativeWindow()) {Expect(false,TEXT("game window")); break;}
            const auto Mode=Window->GetWindowMode();
            // FNullWindow reports Fullscreen unconditionally under -RenderOffscreen.
            Shot(FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen"))?TEXT("PointerOffscreen"):
                Mode==EWindowMode::Windowed?TEXT("PointerWindowed"):
                Mode==EWindowMode::WindowedFullscreen?TEXT("PointerBorderless"):TEXT("PointerFullscreen"));
            if (G.bHasSlot) G.DeleteRun();
            break;
        }
        case 1: Probe("quit"); if (!SessionErrors) Click("play"); break;
        case 2:
            Expect(G.Phase==Phase::MapSelect,TEXT("new game map"));
            Probe("node"); Click("node"); Probe(); break;
        case 3:
            Expect(CanPull(),TEXT("ready"));
            Probe("optionsmenu"); Probe(NAME_None,true);
            for (FName Id:{"classic","cherry_pop","pair_boost","lemon_battery","diamond_cut"}) G.AddCard(Id);
            break;
        case 4: Probe("card"); Click("card"); break;
        case 5:
            Expect(Modal=="card" && Selected.IsValid(),TEXT("cartridge details"));
            Probe(); Press(EKeys::Escape); break;
        case 6: Expect(Modal.IsNone(),TEXT("Escape closes details")); Click("stash"); break;
        case 7:
            Expect(bStash && G.StorageStash.Num()==1,TEXT("storage"));
            Probe("card"); Click("bag"); break;
        case 8: Click("settings");break;
        case 9: Expect(bSettings,TEXT("settings")); Probe("done"); Press(EKeys::Escape); break;
        case 10:
            Expect(!bSettings,TEXT("Escape closes settings"));
            Press(EKeys::L); Probe("lever");
            Expect(LeverFocused(),TEXT("secondary click keeps lever focus")); Press(EKeys::Escape); break;
        case 11:
            Press(EKeys::SpaceBar);
            Expect(!LeverFocused() && G.RunSpins==0 && Modal.IsNone(),TEXT("no global spin"));
            Press(EKeys::Escape);break;
        case 12:
            Expect(Modal=="quit",TEXT("Escape opens quit confirmation"));
            Probe("exit"); if (!SessionErrors) Press(EKeys::Escape);break;
        case 13:
            Expect(Modal.IsNone(),TEXT("Escape cancels quit")); Click("menu"); Probe(); break;
        case 14:
            Expect(G.bAtMenu && G.SavedRun,TEXT("explicit menu saves"));
            Click("resume"); break;
        case 15:
            Expect(CanPull() && G.ActiveBag.Num()==4,TEXT("resume cabinet"));
            Click("lever");
            Expect(G.Phase==Phase::Spinning && G.RunSpins==1,TEXT("spinning")); Probe(); break;
        case 16:
            Expect(G.Phase==Phase::Nudging,TEXT("nudging")); Probe("settle");Click("up"); break;
        case 17:
            Expect(G.NudgesLeft==3 && G.CanSettle(),TEXT("left nudge"));
            Probe(); Click("settle");
            Expect(G.Phase==Phase::Scoring,TEXT("scoring")); Probe(); break;
        case 18:
            Expect(G.RunSpins==1 && G.ScoredSpinsThisRound==1 && !G.Settle(),TEXT("one settlement"));
            Probe(); G.Gold=100; Expect(Visit(Node::Shop),TEXT("shop setup"));break;
        case 19:
            Probe("buy"); Expect(Visit(Node::Event),TEXT("event setup"));break;
        case 20: Probe("station"); Click("station"); break;
        case 21:
            Expect(Modal=="facility" || Modal=="station",TEXT("event modal")); Probe();
            Press(EKeys::Escape);break;
        case 22: Expect(Modal.IsNone() && Visit(Node::Workshop),TEXT("workshop setup"));break;
        case 23: Probe("reels"); Click("reels"); break;
        case 24: Expect(Modal=="reels",TEXT("reel editor")); Probe(); Press(EKeys::Escape); break;
        case 25: Expect(Modal.IsNone(),TEXT("closed editor")); Click("menu");break;
        case 26: Expect(G.bAtMenu,TEXT("return to title")); Click("quit"); break;
        case 27:
            Expect(Modal=="quit",TEXT("explicit quit prompt")); Probe("exit");
            if (!SessionErrors) Shot(TEXT("PointerProofPass"));
            break;
        case 28: Click("exit");break;
        default: Expect(false,TEXT("confirmed exit failed"));Finish();break;
        }
        return;
    }
    if (SessionMode=="RapidProof" || SessionMode=="RapidRead")
    {
        auto& Settings=*G.Settings;
        const bool Reload=SessionMode=="RapidRead";
        auto CheckMix=[&](float ExpectedMachine,float ExpectedScore)
        {
            Expect(FMath::IsNearlyEqual(Mixer->MachineGain,ExpectedMachine,.00001f) &&
                FMath::IsNearlyEqual(Mixer->ScoreGain,ExpectedScore,.00001f),TEXT("independent sound gains"));
            Mixer->AuditMix();
            Click("testaudio");
            Expect(FX->AuditTestCues(),TEXT("same lever, chip and fanfare"));
        };
        auto AudibleClasses=[&]()
        {
            Expect(Mixer->VerifiedMix && Mixer->VerifiedMix->Load(),TEXT("actual sound class levels"));
            Expect(FX->CueMask && FX->CueMask->Load()==7,TEXT("active cues on expected sound classes"));
        };
        if (SessionErrors) { Finish(); return; }
        switch (SessionStep++)
        {
        case 0:
            if (Reload)
            {
                Expect(!Settings.bMuted && Settings.Master==80 && Settings.Machine==75 &&
                    Settings.Scoring==25 && G.Speed==4,TEXT("swapped levels restored in a fresh process"));
            }
            else if (G.bHasSlot) G.DeleteRun();
            break;
        case 1: Click("settings"); break;
        case 2:
            Expect(bSettings && G.bAtMenu,TEXT("open settings"));
            if (!Reload)
            {
                ChangeVolume(0,80); ChangeVolume(1,25); ChangeVolume(2,75);
                if (Settings.bMuted) Act("sound");
                for (int I=0;I<2 && G.Speed!=4;++I) Act("speed");
            }
            break;
        case 3:
            if (Reload) CheckMix(.60f,.20f);
            else CheckMix(.20f,.60f);
            break;
        case 4:
            AudibleClasses();
            if (Reload) { Finish(); return; }
            ChangeVolume(1,75); ChangeVolume(2,25);
            SessionStep=20; break;
        case 20: CheckMix(.60f,.20f); break;
        case 21: AudibleClasses(); Click("sound"); break;
        case 22:
        {
            Mixer->AuditMix();
            const int32 Before=FX->VoiceCount();
            Click("testaudio");
            Expect(FX->bMuted && !Mixer->MachineGain && !Mixer->ScoreGain && Before==FX->VoiceCount(),
                TEXT("mute blocks test cues"));
            break;
        }
        case 23:
            Expect(Mixer->VerifiedMix && Mixer->VerifiedMix->Load(),TEXT("audio thread confirms master mute"));
            Click("sound"); break;
        case 24: Click("done"); break;
        case 25: Click("play"); break;
        case 26: Click("node",0); break;
        case 27:
            Expect(G.Phase==Phase::Ready && !bSettings && Modal.IsNone() && !G.bAtMenu &&
                G.RunSpins==0 && G.SpinsLeft==4 && G.Speed==4,TEXT("ready before loading chain"));
            if (SessionErrors) break;
            G.MaxBagSlots=6; G.TargetScore=1.e9;
            for (int32 R=0;R<5;++R)
            {
                G.AddCard("blueprint");
                G.ActiveBag.Last().Abilities[0].Level=2;
                for (auto& F:G.ReelStrips[R]) F.SymbolId="lemon";
            }
            G.AddCard("lemon_battery");
            SessionStep=5; break;
        case 5:
            Expect(CanPull() && Hits.ContainsByPredicate([](const auto& H){ return H.Action=="lever"; }),
                TEXT("cabinet rendered with a lever hit target"));
            if (SessionErrors) break;
            Click("lever");
            Expect(G.Phase==Phase::Spinning && G.SpinsLeft==3 && G.RunSpins==1,TEXT("one lever debit"));
            break;
        case 6:
            Expect(G.Phase==Phase::Nudging && G.RunSpins==1 && G.SpinsLeft==3 && G.Speed==4,
                TEXT("single pull at 4x"));
            if (SessionErrors) break;
            Click("settle");
            Expect(G.Phase==Phase::Scoring && G.ScoredSpinsThisRound==1,TEXT("one score playback"));
            SessionNext=Clock; break;
        case 9:
            Expect(G.Phase==Phase::Ready && G.RoundScore==380880 && G.LastGain==G.RoundScore &&
                G.ShownJokers==100 && G.FastJokers==215 && G.RunSpins==1 && G.ScoredSpinsThisRound==1 &&
                !G.Settle() && !G.bOverloading,TEXT("315 triggers commit once"));
            Shot(TEXT("RapidPaid")); break;
        case 10: Finish();break;
        default: Expect(false,TEXT("missing fast playback phase")); Finish();break;
        }
        return;
    }
    if (SessionMode=="StationProof" || SessionMode=="StationWrite" || SessionMode=="StationRead")
    {
        const auto Setup=[&]()
        {
            G.BeginRun();
            for (int32 Seed=1;Seed<200;++Seed)
            {
                G.Route.Generate(Seed);
                const int32 At=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Event;});
                if (At<0) continue;
                G.Route.TraceTo(At);
                G.Phase=Phase::Event;
                G.ActiveEventStations={"copy_factory","power_plant"};
                G.StockStations(42);
                G.ReelStrips[0][0].SymbolId="lemon";G.ReelStrips[0][0].EnhancementId="gold";
                G.ReelStrips[1][2].SymbolId="cherry";G.ReelStrips[1][2].bWild=true;
                return true;
            }
            return false;
        };
        const int32 Step=SessionStep++;
        if (SessionMode=="StationProof")
        {
            const TArray<FName> Sites={"gear_forge","special_mod","power_plant","hot_foundry","copy_factory","circuit_lab",
                "reverse_lab","reel_expand","reel_compress","transmutation","machine_forge","tech_supply","power_plant","hot_foundry"};
            if (!Step)
            {
                Expect(Setup(),TEXT("facility camera"));
                G.AddCard("dual_motor"); G.AddCard("classic"); G.AddCard("micro_gen");
                G.ReelStrips[0].SetNum(20);
                for (int32 I=12;I<20;++I) G.ReelStrips[0][I]=G.ReelStrips[0][I-11];
                G.ReelStrips[0][5].bWild=true;
                G.ReelStrips[0][5].EnhancementId="poly";
                return;
            }
            const int32 Site=(Step-1)/4;
            if (!Sites.IsValidIndex(Site)) {Finish();return;}
            const auto Id=Sites[Site];
            switch ((Step-1)%4)
            {
            case 0:
                G.ActiveEventStations={Id,"fusion_forge"};
                G.StockStations(42);
                break;
            case 1:
                Click("station",0);
                StationPlan.Index=0; StationPlan.Destination=2; StationPlan.Offer=0;
                StationPlan.Source=G.ActiveBag[Site==12?2:0].InstanceUid; StationPlan.Target=G.ActiveBag[1].InstanceUid;
                StationPlan.bModify=Site>=12; StationPlan.Symbol="diamond"; StationPlan.Enhancement="glass";
                StationPlan.Inserts={"lemon","seven","crown"};StationPlan.Cuts={1,3,16};
                if (Id=="reel_expand") StationPlan.Reel=2;
                break;
            case 2:
                if (Id=="gear_forge") Expect(Modal=="gears" && !G.Gears.bClaimed && G.Gears.Offers.Num()==3,TEXT("forge panel"));
                else Expect(Modal=="facility" && G.PreviewStation(Id,StationPlan).Allowed(),*Id.ToString());
                Shot(TEXT("Panel_")+Id.ToString()+(StationPlan.bModify?TEXT("_alt"):TEXT(""))); break;
            case 3: Click("close"); break;
            }
            return;
        }
        if (SessionMode=="StationRead")
        {
            switch(Step)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::Event && G.ResolvedChoices.Contains("copy_factory") &&
                    G.ReelStrips[1][2].SymbolId=="lemon" && G.ReelStrips[1][2].EnhancementId=="gold" &&
                    G.ReelStrips[1][2].bWild && G.StationOffers("power_plant").Num()==3,TEXT("one receipt and stable stock"));
                Click("station",1);break;
            case 2: Click("grant",1);break;
            case 3: Shot(TEXT("StationGrant"));break;
            case 4: Click("commitstation");break;
            case 5:
                Expect(G.ActiveBag.Num()==1 && G.ActiveBag[0].Abilities[0].JokerId==G.StationOffers("power_plant")[1] &&
                    G.ResolvedChoices.Num()==2 && G.Gold==6,TEXT("second station once"));
                Shot(TEXT("StationUsed"));break;
            case 6: Click("next");break;
            case 7: Expect(G.Phase==Phase::MapSelect && !G.EnterNode(G.Route.Current) && G.ActiveBag.Num()==1,TEXT("no replay"));break;
            default: Finish();
            }
            return;
        }
        switch (Step)
        {
        case 0: Expect(Setup(),TEXT("two facilities")); G.SaveRun();break;
        case 1: Shot(TEXT("StationHub"));break;
        case 2: Click("station",0);break;
        case 3: Click("socket",0);break;
        case 4: Click("copytab",1);break;
        case 5: Click("socket",2);break;
        case 6: Shot(TEXT("StationBefore"));break;
        case 7: Click("close");break;
        case 8:
            Expect(Modal.IsNone() && G.ReelStrips[1][2].SymbolId=="cherry" && G.ResolvedChoices.IsEmpty(),TEXT("cancel"));
            Click("station",0);break;
        case 9: Click("socket",0);break;
        case 10: Click("copytab",1);break;
        case 11: Click("socket",2);break;
        case 12: Click("commitstation");break;
        case 13: Expect(G.SavedRun && G.SavedRun->ResolvedChoices.Contains("copy_factory") && Modal.IsNone(),TEXT("saved copy"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="EnergyWrite" || SessionMode=="EnergyRead")
    {
        auto Press=[&](FKey Key)
        {
            const FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(Event);
            App.ProcessKeyUpEvent(Event);
        };
        if (SessionMode=="EnergyRead")
        {
            switch (SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::Nudging && G.Energy.Power==2 && G.Energy.Produced==2 && G.RunSpins==1 &&
                    G.Energy.Paused.Contains("electric_control"),TEXT("restored production and disabled switch"));
                Click("energy");break;
            case 2:
                Press(EKeys::Enter);
                Expect(Modal=="energy" && G.Phase==Phase::Nudging && !G.ScoredSpinsThisRound,TEXT("panel blocks pending settlement"));
                Click("electric_control");break;
            case 3: Expect(!G.Energy.Paused.Num(),TEXT("enable debit")); Click("close");break;
            case 4: Click("settle");break;
            case 5:
                Expect(G.ScoredSpinsThisRound==1 && G.RunSpins==1 && G.Phase==Phase::Ready &&
                    G.LastGain==2880 && G.RoundScore==2880 && !G.Settle(),TEXT("one payment after cold resume"));
                Expect(G.Energy.Power==2 && G.Energy.Produced==7 && G.Energy.Spent==5 &&
                    G.Energy.Heat==10 && G.Energy.Heated==10 && G.NudgesLeft==6,TEXT("5 scoring reels, control and overvoltage"));
                Shot(TEXT("EnergyPaid"));break;
            case 6: Press(EKeys::P);break;
            case 7:
                Press(EKeys::SpaceBar); Press(EKeys::Enter);
                Expect(Modal=="energy" && G.RunSpins==1 && G.ScoredSpinsThisRound==1 &&
                    G.Energy.Power==2 && G.Energy.Heat==10,TEXT("P opens panel and blocks spin and duplicate payment"));
                Shot(TEXT("EnergyFlow"));break;
            default: Finish();
            }
            return;
        }
        switch (SessionStep++)
        {
        case 0:
            G.BeginRun(); G.MaxBagSlots=5;
            for (FName Id:{"micro_gen","reel_gen","electric_control","overvoltage","heat_gen"}) G.AddCard(Id);
            G.EnterNode(0); G.TargetScore=1.e9; G.Speed=4;
            for (auto& Strip:G.ReelStrips) for (auto& F:Strip) F.SymbolId="lemon";
            G.OnStateChanged.Broadcast();break;
        case 1: Expect(!G.Settle() && !G.RunSpins && !G.Energy.Power,TEXT("settle cannot spin")); Click("energy");break;
        case 2: Click("electric_control");break;
        case 3: Expect(G.Energy.Paused.Contains("electric_control"),TEXT("disable control")); Shot(TEXT("EnergyPanel"));break;
        case 4: Click("close");break;
        case 5: Click("lever");break;
        case 6:
            Expect(G.RunSpins==1 && G.Energy.Power==2 && !G.Energy.Spent && G.Phase==Phase::Nudging &&
                G.SavedRun && G.SavedRun->Energy.Power==2,TEXT("one spin ending, persisted"));
            Shot(TEXT("EnergySpin"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="DriveWrite" || SessionMode=="DriveRead")
    {
        auto Pick=[&](FName Id,int32 Value=0){ Click(Id,Value+1); };
        if (SessionMode=="DriveRead")
        {
            switch (SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::Nudging && G.Drive.Rows[2]==-1 && G.Hand=="jackpot" &&
                    G.UsesLeft("solo_drive")==0 && G.RunSpins==1 && G.NudgesLeft==4 &&
                    G.Drive.bReverse && !G.DriveAction("solo_drive",0),TEXT("v9 restores row, direction and spent input"));
                Shot(TEXT("DriveResumed"));break;
            case 2: Click("controls");break;
            case 3: Pick("parallel_cpu");break;
            case 4: Click("applydrive");break;
            case 5: Expect(G.Drive.Auxiliary==1,TEXT("bottom auxiliary selected")); Click("settle");break;
            case 6:
                Expect(G.ScoredSpinsThisRound==1 && G.RoundScore==5760 && G.LastGain==5760 &&
                    G.RunSpins==1 && G.Drive.Previous.Num()==5 && G.Drive.Previous[2].SymbolId=="lemon" &&
                    G.Phase==Phase::Ready && !G.Settle(),TEXT("two jackpots paid once, history captured"));
                Shot(TEXT("DrivePaid"));break;
            default: Finish();
            }
            return;
        }
        switch (SessionStep++)
        {
        case 0:
            G.BeginRun(); G.MaxBagSlots=5;
            for (FName Id:{"hold_control","solo_drive","reverse_cpu","parallel_cpu","variable_bus"}) G.AddCard(Id);
            G.EnterNode(0); G.TargetScore=1.e9; G.Speed=2;
            for (auto& Strip:G.ReelStrips) for (auto& F:Strip) F.SymbolId="lemon";
            G.ReelIndices.Init(0,5);
            G.ReelStrips[2][0].SymbolId="bell"; G.OnStateChanged.Broadcast();
            break;
        case 1: Click("controls");break;
        case 2: Click("pickreel",2);break;
        case 3: Pick("hold_control");break;
        case 4: Shot(TEXT("DriveHold"));break;
        case 5: Click("close");break;
        case 6: Expect(!G.Drive.Held && !G.RunSpins,TEXT("cancel hold selection"));Click("controls");break;
        case 7: Pick("hold_control");break;
        case 8: Click("applydrive");break;
        case 9: Expect(G.Drive.Held==4 && G.SavedRun && G.SavedRun->Drive.Held==4,TEXT("hold saved")); Click("lever");break;
        case 10: Expect(G.Phase==Phase::Nudging && G.ReelIndices[2]==0 && !G.Drive.Held && G.RunSpins==1,TEXT("held reel fixed on lever")); Click("controls");break;
        case 11: Click("pickreel",0);break;
        case 12: Pick("solo_drive");break;
        case 13: Click("applydrive");break;
        case 14: Expect(G.RunSpins==1 && G.NudgesLeft==4 && G.SpinsLeft==3 && !G.UsesLeft("solo_drive"),TEXT("one isolated reroll")); Click("controls");break;
        case 15: Click("pickreel",2);break;
        case 16: Pick("variable_bus",-1);break;
        case 17: Shot(TEXT("DrivePicker"));break;
        case 18: Click("applydrive");break;
        case 19: Expect(G.Drive.Rows[2]==-1 && G.Hand=="jackpot",TEXT("only center reel reads above")); Click("controls");break;
        case 20: Pick("reverse_cpu");break;
        case 21: Click("applydrive");break;
        case 22:
            Expect(G.SavedRun && G.SavedRun->Drive.bReverse && G.SavedRun->Drive.Rows==G.Drive.Rows &&
                G.SavedRun->Version==USlatroRunSaveGame::CurrentVersion && G.SavedRun->Drive.Spent.FindRef("solo_drive")==1,TEXT("save selected machine state"));
            Shot(TEXT("DriveSelected"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="GearForge" || SessionMode=="GearLegacy" || SessionMode=="GearWrite" || SessionMode=="GearRead")
    {
        using K=ESlatroGear;
        using Node=ESlatroMapNodeType;
        const bool Legacy=SessionMode=="GearLegacy";
        if (SessionMode=="GearForge" || Legacy)
        {
            const int32 Target=Legacy?3:2;
            auto Open=[&](){Click(Legacy?"gears":"station",0);};
            auto Targets=[&](FName Id){return Hits.FilterByPredicate([&](const auto& H){return H.Action==Id;}).Num();};
            auto Press=[&](FKey Key)
            {
                const FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
                App.ProcessKeyDownEvent(Event);
                App.ProcessKeyUpEvent(Event);
            };
            if (SessionErrors) {Finish();return;}
            switch (SessionStep++)
            {
            case 0: if (G.bHasSlot) G.DeleteRun();break;
            case 1: Click("play");break;
            case 2:
                Expect(Visit(Node::Event),TEXT("visit gear site"));
                G.ActiveEventStations={Legacy?FName("upgrade_altar"):FName("gear_forge"),"fusion_forge"};
                G.StockStations(42);
                if (Legacy) {G.bLegacyGear=true;G.Gears.Draw(42);}
                Expect(G.Gears.Offers.Num()==3,TEXT("three forge options"));
                if (SessionErrors) break;
                // A paid-out connection from an earlier visit. No other spares.
                G.Gears.Links[2].Kind=G.Gears.Offers[1];
                ++G.Gears.Earned[int32(G.Gears.Offers[1])];
                G.SaveRun();
                break;
            case 3: Open();break;
            case 4:
                Expect(Modal=="gears" && StationPlan.Offer==INDEX_NONE && Targets("pickgear")==3 &&
                    !Targets("gearlink") && !Targets("commitstation"),TEXT("offer first, no default purchase"));
                Shot(TEXT("GearOffers"));break;
            case 5:
                Click("pickgear",1);
                Expect(!G.Writing() && !G.Gears.bClaimed && StationPlan.Offer==1,TEXT("choice does not save"));
                break;
            case 6:
                Expect(Targets("gearlink")==3 && !Hits.ContainsByPredicate([](const auto& H)
                    {return H.Action=="gearlink" && H.Index==2;}),TEXT("same kind disabled only on occupied link"));
                Act("gearlink",2); Act("gearlink",4);
                Expect(!G.Writing() && !G.Gears.bClaimed,TEXT("invalid link cannot redeem"));
                break;
            case 7: Press(EKeys::Escape);break;
            case 8:
                Expect(Modal.IsNone() && !G.Gears.bClaimed && !G.Writing(),TEXT("escape cancels choice"));
                Press(EKeys::G);break;
            case 9: Expect(Modal=="gears" && !Targets("gearlink"),TEXT("G reopens without selection"));Click("pickgear",2);break;
            case 10: Click("close");break;
            case 11:
                Expect(Modal.IsNone() && !G.Gears.bClaimed && G.SavedRun && !G.SavedRun->Gears.bClaimed &&
                    G.Gears.Earned==G.SavedRun->Gears.Earned && G.Gears.Offers==G.SavedRun->Gears.Offers &&
                    G.Dice.GetCurrentSeed()==G.SavedRun->Seed && !G.Writing(),TEXT("close preserves stock and save"));
                Open();break;
            case 12: Click("pickgear",1);break;
            case 13: Click("pickgear",0);break;
            case 14:
                Expect(Targets("gearlink")==4 && StationPlan.Offer==0 && !G.Gears.bClaimed,TEXT("reselect before fitting"));
                Shot(TEXT("GearSelected"));break;
            case 15:
                Click("gearlink",Target);
                ClickAt(FVector2f(228+371*Target+173,735));
                Expect(Modal=="gears" && G.Gears.bClaimed && G.Gears.Links[Target].Kind==G.Gears.Offers[0],
                    TEXT("link click equips immediately"));
                break;
            case 16:
                Expect(!Targets("pickgear") && !Targets("gearlink") && G.SavedRun && G.SavedRun->Gears.bClaimed &&
                    G.Gears.Earned==G.SavedRun->Gears.Earned && G.Gears.Earned[int32(G.Gears.Offers[0])]==1 &&
                    G.Gears.Available(G.Gears.Offers[1])==(Legacy?0:1) && !G.ClaimGear(1,0) && G.Gold==6 &&
                    G.ResolvedChoices.Contains("gear_forge")==!Legacy,TEXT("single reward and former gear recovered"));
                Shot(TEXT("GearInstalled"));break;
            case 17: Click("close");break;
            case 18: Shot(TEXT("GearComplete"));break;
            case 19: Open();break;
            case 20:
                Expect(Modal=="gears" && !Targets("pickgear") && !Targets("gearlink") &&
                    G.Gears.Links[Target].Kind==G.Gears.Offers[0] && !G.ClaimGear(2,1),TEXT("read-only completed forge"));
                Shot(TEXT("GearReopened"));break;
            default: Finish();
            }
            return;
        }
        const TArray<int32> Expected={4,5,0,1,12};
        if (SessionMode=="GearRead")
        {
            switch (SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::Nudging && G.ReelIndices==Expected && G.Hand=="jackpot" &&
                    G.NudgesLeft==3 && G.WildSelections.FindRef(42)=="seven" && G.RunSpins==1 &&
                    !G.Gears.Links[3].bEngaged,TEXT("restore one linked input and hidden WILD"));
                Shot(TEXT("GearRestored"));break;
            case 2: Click("clutch",3);break;
            case 3:
                Expect(G.Gears.Links[3].bEngaged && G.SavedRun && G.SavedRun->Gears.Links[3].bEngaged &&
                    G.NudgesLeft==3,TEXT("clutch closes for free")); Click("clutch",3);break;
            case 4: Click("settle");Expect(!G.Settle() && !G.ToggleClutch(3),TEXT("frozen score"));break;
            case 5:
                Expect(G.Phase==Phase::Ready && G.RoundScore==8880 && G.ScoredSpinsThisRound==1 &&
                    G.RunSpins==1 && !G.Settle(),TEXT("battery pays once, no extra spin"));
                Shot(TEXT("GearPaid"));break;
            default: Finish();
            }
            return;
        }
        // Timestamps and actor rotations are sampled from the live world.
        static FQuat Start[5];
        if (SessionStep==19)
        {
            ++SessionStep;
            Shot(TEXT("GearMotion"));
            SessionNext=Clock+.30f;
            return;
        }
        switch (SessionStep++)
        {
        case 0: Click("resume");break;
        case 1:
            Expect(G.Phase==Phase::Event && G.Gears.bClaimed && G.Gears.Offers.Num()==3 &&
                G.Gears.Links[2].Kind==G.Gears.Offers[0] && !G.ClaimGear(1,0),TEXT("restore forge without reroll"));
            Click("station",0); SessionStep=40; break;
        case 40:
            Expect(Modal=="gears" && !Hits.ContainsByPredicate([](const auto& H)
                {return H.Action=="gearlink" || H.Action=="pickgear";}) && G.Gears.Available(G.Gears.Offers[1])==1,
                TEXT("recovered gear and completed forge on disk"));
            Shot(TEXT("GearReloaded"));break;
        case 41: Click("close");break;
        case 42: Click("next"); SessionStep=2;break;
        case 2: Expect(Visit(Node::Workshop),TEXT("workshop entry"));break;
        case 3: Click("gears");break;
        case 4: Click("gearlink",2);break;
        case 5: Click("swapgear");break;
        case 6: Click("gearlink",0);break;
        case 7:
            Expect(G.Gears.Links[0].Kind!=K::None && G.Gears.Links[2].Kind==K::None,TEXT("relocated"));
            Click("fitgear",0);break;
        case 8:
            Expect(!G.Gears.Installed(),TEXT("dismounted"));
            Shot(TEXT("GearWorkshop"));break;
        case 9:
            for (int32 I=1;I<=8;++I) if (G.Gears.Available(K(I))) { Click("fitgear",I);break; }
            break;
        case 10:
            Expect(G.Gears.Installed() && G.SavedRun && G.SavedRun->Gears.Installed(),TEXT("refitted"));
            Click("close");break;
        case 11:
            G.BeginRun(); G.EnterNode(0); G.AddCard("lemon_battery");
            for (int32 I=0;I<4;++I)
            {
                const K Types[]={K::Sync,K::Reverse,K::Accelerate,K::Clutch};
                G.Gears.Links[I].Kind=Types[I];
                ++G.Gears.Earned[int32(Types[I])];
            }
            G.TargetScore=1.e8; G.Speed=1;
            for (int32 R=0;R<5;++R)
            {
                G.ReelStrips[R].SetNum(5+2*R);
                for (auto& F:G.ReelStrips[R]) F.SymbolId="bell";
                G.ReelStrips[R][Expected[R]].SymbolId="lemon";
            }
            G.ReelStrips[2][8].bWild=true;
            break;
        case 12: Click("lever");break;
        case 13:
            // Force only the starting positions of the specified unequal-strip fixture.
            G.ReelIndices={0,6,8,10,12}; G.ShowPreview(); G.OnStateChanged.Broadcast();
            Expect(G.Phase==Phase::Nudging && G.RunSpins==1,TEXT("one lever pull"));break;
        case 14: Click("wild",2);break;
        case 15: Click("wildpick",G.Symbols->GetRowNames().IndexOfByKey("seven"));break;
        case 16: Click("gears",1);break;
        case 17: Shot(TEXT("GearTrain")); Click("close");break;
        case 18:
            if (!Drum || Drum->Pivots.Num()!=5) {Expect(false,TEXT("five drum pivots"));Finish();return;}
            for (int32 R=0;R<5;++R) Start[R]=Drum->Pivots[R]->GetRelativeRotation().Quaternion();
            Click("up",2); SessionNext=Clock+.035f;break;
        case 20:
            Expect(G.ReelIndices==Expected && G.NudgesLeft==3 && G.SavedRun && G.SavedRun->ReelIndices==Expected &&
                G.WildSelections.FindRef(42)=="seven" && !G.Cell(2).bWild,TEXT("one physical transaction"));
            for (int32 R=0;R<5;++R)
            {
                const double Degrees=FMath::RadiansToDegrees(Start[R].AngularDistance(Drum->Pivots[R]->GetRelativeRotation().Quaternion()));
                Expect(FMath::Abs(Degrees-(R==3?60.:R==4?0.:30.))<.1,TEXT("drum angular displacement"));
            }
            Shot(TEXT("GearShift"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="WildWrite")
    {
        G.Speed=4;
        auto Pick=[&](FName Id){Click("wildpick",G.Symbols->GetRowNames().IndexOfByKey(Id));};
        switch (SessionStep++)
        {
        case 0: if (G.bHasSlot) G.DeleteRun(); break;
        case 1: Click("play"); break;
        case 2:
        {
            // Two eligible cells and a reproducible positive draw, then use the actual bench and lever.
            int32 Id=INDEX_NONE;
            for (int32 Seed=1;Seed<100 && Id==INDEX_NONE;++Seed)
            {
                G.Route.Generate(Seed);
                Id=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Event && N.Floor==5;});
            }
            if (Id==INDEX_NONE) {Expect(false,TEXT("event path"));Finish();return;}
            G.Route.TraceTo(Id);
            G.ActiveEventStations={"overclock_bench","fusion_forge"}; G.StockStations(27);
            G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(ESlatroBossGimmick::NoCherry));
            G.AddCard("lemon_battery"); G.AddCard("center_amp");
            for (auto& Strip:G.ReelStrips) for (auto& Face:Strip)
            {
                Face.SymbolId="lemon"; Face.EnhancementId="foil";
            }
            G.ReelStrips[0][0].EnhancementId=G.ReelStrips[2][0].EnhancementId=NAME_None;
            const float Chance=G.EventStations->FindRow<FSlatroEventStationRow>("overclock_bench",TEXT("QA"))->WildChance;
            for (int32 Seed=1;Seed<=4096;++Seed)
            {
                FRandomStream Stream(Seed);
                for (int32 I=1;I>=0;--I) {Stream.RandRange(0,I); Stream.RandRange(0,5);}
                if (Stream.FRand()<Chance && Stream.FRand()<Chance) {G.Dice.Initialize(Seed);break;}
            }
            G.ChangePhase(Phase::Event);
            break;
        }
        case 3: Click("station"); break;
        case 4: Shot(TEXT("WildOffer")); break;
        case 5: Click("choice",1); break;
        case 6:
            Expect(G.ReelStrips[0][0].bWild && G.ReelStrips[2][0].bWild,TEXT("two event grants"));
            Shot(TEXT("WildGranted")); break;
        case 7: Click("next"); break;
        case 8: Click("node",G.Route.Nodes.Num()-1); break;
        case 9:
        {
            Expect(G.Boss==ESlatroBossGimmick::NoCherry,TEXT("cherry boss active"));
            G.TargetScore=1.e8;
            const auto Stops=G.ReelIndices;
            const int32 Meter=G.LuckMeter,Count=G.SampleCount;
            for (int32 Seed=1;Seed<=10000;++Seed)
            {
                G.Dice.Initialize(Seed); G.LuckMeter=Meter; G.ChooseStops();
                if (!G.ReelIndices[0] && !G.ReelIndices[2]) {G.Dice.Initialize(Seed); break;}
            }
            G.ReelIndices=Stops; G.LuckMeter=Meter; G.SampleCount=Count;
            Click("lever");
            Expect(G.Phase==Phase::Spinning && !G.ChooseWild(0,"seven") && G.RunSpins==1,TEXT("lock during spin"));
            break;
        }
        case 10:
            Expect(G.CanChooseWild(0) && G.CanChooseWild(2) && !G.CanChooseWild(1),TEXT("active centers only"));
            Shot(TEXT("WildReady"));break;
        case 11: Click("wild",0);break;
        case 12: Shot(TEXT("WildPicker"));break;
        case 13:
            for (FKey Key:{EKeys::Enter,EKeys::Escape})
            {
                const FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
                App.ProcessKeyDownEvent(Event);
                App.ProcessKeyUpEvent(Event);
            }
            Expect(Modal.IsNone() && G.Phase==Phase::Nudging && G.WildSelections.IsEmpty(),TEXT("cancel without settlement"));break;
        case 14: Click("wild",0);break;
        case 15: Pick("seven");break;
        case 16:
            Expect(G.Cell(0).SymbolId=="seven" && G.Cell(2).SymbolId=="lemon",TEXT("independent selection"));
            Click("wild",0);break;
        case 17: Pick("cherry");break;
        case 18: Click("wild",2);break;
        case 19: Pick("cherry");break;
        case 20:
            Expect(G.Phase==Phase::Nudging && G.SavedRun && G.SavedRun->WildSelections.Num()==2 &&
                G.Hand=="fullhouse",TEXT("two changes persisted before score"));
            Shot(TEXT("WildBoss"));break;
        case 21: Click("wild",2);break;
        case 22: Click("wildpick",INDEX_NONE); break;
        case 23:
        {
            Expect(G.Cell(0).SymbolId=="cherry" && G.Cell(2).SymbolId=="lemon" && G.WildSelections.Num()==1,
                TEXT("undo only the disabled center"));
            const FKeyEvent Open(EKeys::W,FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(Open); App.ProcessKeyUpEvent(Open);
            break;
        }
        case 24:
        {
            const FKey Numbers[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven};
            const int32 Index=G.Symbols->GetRowNames().IndexOfByKey("cherry");
            if (Index<0 || Index>=7) {Expect(false,TEXT("seven WILD keys"));Finish();return;}
            const FKeyEvent PickKey(Numbers[Index],FModifierKeysState(),0,false,0,0);
            App.ProcessKeyDownEvent(PickKey); App.ProcessKeyUpEvent(PickKey);
            break;
        }
        case 25:
            Expect(Modal.IsNone() && G.Cell(2).SymbolId=="cherry" && G.SavedRun && G.SavedRun->WildSelections.Num()==2,
                TEXT("keyboard selection commits and saves"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="WildRead")
    {
        G.Speed=4;
        switch (SessionStep++)
        {
        case 0: Expect(G.bHasSlot,TEXT("cold start with WILD save"));break;
        case 1: Click("resume");break;
        case 2:
            Expect(G.Phase==Phase::Nudging && G.Hand=="fullhouse" && G.Cell(0).SymbolId=="cherry" &&
                G.Cell(2).SymbolId=="cherry" && G.ReelStrips[0][0].SymbolId=="lemon" && G.RunSpins==1 &&
                G.CanChooseWild(2),TEXT("resume two overrides over natural strip"));
            Shot(TEXT("WildRestored")); break;
        case 3:
            Click("settle");
            Expect(!G.ChooseWild(0,"bell") && !G.Settle(),TEXT("no late change or second settlement"));break;
        case 4:
        {
            const auto& C=G.Combo("fullhouse");
            const double Total=(C.BaseChips+3*(G.Symbol("lemon").BaseChips+G.Enhancement("foil").Chips))*(C.BaseMult+15.);
            Expect(G.Phase==Phase::Ready && G.RoundScore==Total && G.ScoredSpinsThisRound==1 &&
                G.SpinsLeft==G.MaxSpins-1 && !G.ChooseWild(2,"bell") && !G.Settle(),
                TEXT("two muted cherries, three foil lemons and battery paid once"));
            Shot(TEXT("WildPaid"));break;
        }
        case 5: Click("lever");break;
        case 6:
            Expect(G.Phase==Phase::Nudging && G.WildSelections.IsEmpty() && G.RunSpins==2 &&
                G.ReelStrips[0][0].bWild && G.ReelStrips[2][0].bWild && G.Hand=="jackpot",
                TEXT("new spin retains upgrades, clears overrides"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="StreakWrite" || SessionMode=="StreakRead")
    {
        const bool Read=SessionMode=="StreakRead";
        G.Speed=4;
        switch (SessionStep++)
        {
        case 0:
            if (Read) Expect(G.bHasSlot,TEXT("cold start with capacitor save"));
            else if (G.bHasSlot) G.DeleteRun();
            break;
        case 1: Click(Read?"resume":"play"); break;
        case 2:
            if (Read)
                Expect(G.Phase==Phase::Ready && G.LastHandId=="jackpot" && G.RoundScore==2880 &&
                    G.ScoredSpinsThisRound==1,TEXT("restored last hand"));
            else
            {
                Expect(G.EnterNode(0),TEXT("enter first battle"));
                for (auto& Strip:G.ReelStrips) for (auto& Cell:Strip) Cell.SymbolId="lemon";
                G.TargetScore=1e8;
                G.AddCard("streak_capacitor");
            }
            break;
        case 3: Click("lever"); break;
        case 4:
            Expect(G.Phase==Phase::Nudging && G.Hand=="jackpot",TEXT("lemon payline"));
            if(Read) { G.Speed=1.f; SessionNext=Clock; }
            Click("settle"); break;
        case 5:
        case 6:
            Expect(SessionStep==(Read?7:6),TEXT("capacitor appears during the repeated hand only"));
            Expect(G.Phase==Phase::Ready && G.LastGain==(Read?7920:2880) &&
                G.RoundScore==(Read?10800:2880) && G.SavedRun && G.SavedRun->Version==USlatroRunSaveGame::CurrentVersion &&
                G.SavedRun->LastHandId=="jackpot" && G.SavedRun->RoundScore==G.RoundScore,
                TEXT("capacitor payout persisted once"));
            Shot(Read?TEXT("RepeatedHand"):TEXT("FirstHand")); SessionStep=7;break;
        default: Finish();
        }
        return;
    }
    if (Campaign)
    {
        const int32 Stage=SessionMode=="RunFirst"?1:SessionMode=="RunSecond"?2:SessionMode=="RunFinal"?3:4;
        SessionNext=Clock+.18f;
        G.Speed=4;
        if (SessionStep==0)
        {
            ++SessionStep;
            if (Stage==1 && G.bHasSlot) G.DeleteRun();
            return;
        }
        if (SessionStep==1)
        {
            ++SessionStep;
            // First winning seed of the 146-card sweep. Seed 1 is still tested by SimulateRuns.
            if (Stage==1) {G.Dice.Initialize(2); Click("play");}
            else {Expect(G.bHasSlot,TEXT("cold start save")); Click("resume");}
            return;
        }
        const auto* Save=G.SavedRun.Get();
        Expect(!G.bAtMenu && Save && Save->CanRestore(G) && Save->GamePhase==G.Phase &&
            Save->Route.SameAs(G.Route) && Save->BossDeck==G.BossDeck && Save->Seed==G.Dice.GetCurrentSeed() &&
            Save->Gold==G.Gold && Save->RunSpins==G.RunSpins && Save->RoundScore==G.RoundScore &&
            Save->TargetScore==G.TargetScore && Save->BlindReward==G.BlindReward && Save->MaxBagSlots==G.MaxBagSlots &&
            Save->ActiveBag.Num()==G.ActiveBag.Num(),TEXT("saved campaign checkpoint"));
        if (SessionErrors) {Finish(); return;}
        if (SessionStep==2)
        {
            ++SessionStep;
            if (Stage==4)
            {
                Expect(G.Phase==Phase::VictoryEndlessPrompt && G.MaxBagSlots==7,TEXT("resume victory"));
                Click("next");
            }
            else
            {
                Expect(G.Phase==Phase::MapSelect && G.Ante==Stage && G.Route.HasSingleStart() && G.Route.Path.IsEmpty() &&
                    G.MaxBagSlots==3+Stage && G.Jokers->GetRowNames().Num()==146 && G.BossDeck.Num()==G.BossCount,
                    TEXT("fresh ante map and slot count"));
                Shot(FString::Printf(TEXT("RunMap%d"),Stage));
            }
            return;
        }
        if (Stage==4 && SessionStep>=6)
        {
            // Additional isolated display fixtures after the uninterrupted campaign.
            switch (SessionStep++)
            {
            case 6:
                Expect((G.Phase==Phase::Ready || G.Phase==Phase::Reward) && G.ScoredSpinsThisRound==1 &&
                    G.RoundScore==G.LastGain && G.LastGain>0 && !G.Settle(),TEXT("endless first score, saved once"));
                Shot(TEXT("RunEndlessResult")); break;
            case 7: G.OpenMap(6); break;
            case 8: Shot(TEXT("RunSixMap")); break;
            case 9: G.OpenMap(7); break;
            case 10: Click("node",0); break;
            case 11: G.RoundScore=9420668; G.SaveRun(); break;
            default:
                Expect(G.Phase==Phase::Ready && G.RoundScore<G.TargetScore &&
                    FMath::CeilToDouble(G.TargetScore)==9420669,TEXT("fractional threshold still short"));
                Finish();
            }
        }
        else if (Stage==4 && SessionStep==4 && G.Phase==Phase::Ready)
        {
            Expect(G.Ante==4 && G.Route.HasSingleStart() && G.TargetScore==125000 && G.BlindReward==7 &&
                G.Route.Path.Num()==1 && G.RunSpins>=6,TEXT("first endless battle"));
            Shot(TEXT("RunEndlessBattle"));
            SessionStep=5;
        }
        else if (G.Phase==Phase::MapSelect)
        {
            if (G.Ante==Stage+1)
            {
                Expect(Stage<3 && G.Route.HasSingleStart() && G.MaxBagSlots==4+Stage && G.Route.Path.IsEmpty(),TEXT("boss advanced to next map"));
                Finish();
            }
            else if (Stage==4 && SessionStep==3)
            {
                ++SessionStep;
                Shot(TEXT("RunEndlessMap"));
            }
            else
            {
                Expect(G.Ante==Stage && G.Route.Valid(),TEXT("legal campaign path"));
                Click("node",SlatroRunTest::NextNode(G));
            }
        }
        else if (G.Phase==Phase::Ready)
        {
            Expect(G.TargetScore==G.EncounterTarget(Stage,G.BlindIndex%3,G.Boss,G.Circuit.Turn) &&
                G.BlindReward==G.ComputeBlindReward(Stage,G.BlindIndex%3),TEXT("current blind and reward"));
            if (G.BlindIndex%3==2 && SessionStep==3)
            {
                ++SessionStep;
                Shot(FString::Printf(TEXT("RunBoss%d"),Stage));
            }
            else Click("lever");
        }
        else if (G.Phase==Phase::Nudging)
        {
            if (!G.CanSettle()) return;
            int32 Dir=0;
            const int32 Reel=SlatroRunTest::Nudge(G,Dir);
            if (Reel==INDEX_NONE)
            {
                Click("settle");
                if (Stage==4) SessionStep=6;
            }
            else Click(Dir>0?"up":"down",Reel);
        }
        else if (G.Phase==Phase::Reward)
        {
            const int32 Pick=SlatroRunTest::Reward(G);
            if (Pick==INDEX_NONE) Click("skip");
            else Click("reward",Pick);
        }
        else if (G.IsService())
        {
            if (G.Phase==Phase::Workshop && SessionStep==3)
            {
                Shot(FString::Printf(TEXT("RunWorkshop%d"),Stage));
                SessionStep=30;
                return;
            }
            if (SessionStep==30) SessionStep=3;
            Expect(SlatroRunTest::Service(G),TEXT("campaign purchases and edits"));
            Click("next");
        }
        else
        {
            Expect(Stage==3 && G.Ante==3 && G.Phase==Phase::VictoryEndlessPrompt &&
                G.Route.Path.Num()==6 && G.MaxBagSlots==7,TEXT("campaign victory"));
            Finish();
        }
        return;
    }
    if (SessionMode=="CircuitBoss" || SessionMode=="CircuitExpansion")
    {
        // Enter each boss from the actual map and use the cabinet controls at 4x.
        using Kind=ESlatroBossGimmick;
        const int32 Frame=SessionStep++;
        if (!Frame)
        {
            if (G.bHasSlot) G.DeleteRun();
            G.Speed=4;
            return;
        }
        if (Frame==1) { Click("play");return; }
        const bool Expanded=SessionMode=="CircuitExpansion";
        const int32 Trial=(Frame-2)/7+(Expanded?9:0);
        if (Trial>=(Expanded?G.BossCount:9)) {Finish();return;}
        const Kind Boss=Kind(1+Trial);
        const auto& Row=G.BossRow(Boss);
        const int32 End=G.Route.Nodes.Num()-1;
        switch ((Frame-2)%7)
        {
        case 0:
            StopParticles(); Flame=Spark=Fusion=0;
            G.StartNewRun();
            G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(Boss));
            G.Route.TraceTo(G.Route.Nodes.Num()-2);
            for (auto& Strip:G.ReelStrips) for (auto& Cell:Strip)
                Cell.SymbolId=Boss==Kind::NoCherry?"cherry":"lemon";
            if (Boss==Kind::HighVoltage)
            {
                G.AddCard("classic");
                Expect(!G.DisabledCard(0),TEXT("single cartridge remains active"));
                G.AddCard("lemon_battery");
            }
            G.SaveRun();break;
        case 1:
            Expect(G.SavedRun && G.SavedRun->BossDeck==G.BossDeck && G.UpcomingBoss()==Boss &&
                   G.Route.CanEnter(End) && !Row.BossRule.IsEmpty(),TEXT("saved preview matches map"));
            Shot(TEXT("Preview_")+Row.BossGimmickId);break;
        case 2: Click("node",End);break;
        case 3:
            Expect(G.Phase==Phase::Ready && G.Boss==Boss && G.BlindName==Row.DisplayName &&
                   G.BossText==Row.BossRule && G.SpinsLeft==(Boss==Kind::LessSpin?3:4) &&
                   G.NudgesLeft==(Boss==Kind::HeavyLever?3:4),TEXT("boss entered with rule and budgets"));
            G.TargetScore=1000000;
            if (Boss==Kind::Overheat) G.ScoredSpinsThisRound=1;
            Click("lever");break;
        case 4:
        {
            Expect(G.Phase==Phase::Nudging && G.SavedRun && G.SavedRun->NoiseReel==G.NoiseReel &&
                (Boss==Kind::StaticNoise?(G.NoiseReel>=0 && G.NoiseReel<5):G.NoiseReel==INDEX_NONE),
                TEXT("spin and saved interference"));
            const bool Center=Hits.ContainsByPredicate([](const auto& H){return (H.Action=="up" || H.Action=="down") && H.Index==2;});
            Expect(Center==(Boss!=Kind::LockedReel) && G.CanNudge(1) && G.CanNudge(3),TEXT("central button hit regions"));
            if (Boss==Kind::LockedReel)
            {
                Act("up",2);
                Expect(!G.NudgeReel(2,-1) && G.NudgesLeft==4,TEXT("center lock blocks both directions"));
            }
            Shot(TEXT("Boss_")+Row.BossGimmickId);break;
        }
        case 5: Click("settle");break;
        case 6:
        {
            const double Chips=Boss==Kind::NoCherry?180:Boss==Kind::EdgeLock?216:Boss==Kind::StaticNoise?228:240;
            const double Mult=Boss==Kind::Overheat?10.32:Boss==Kind::HighVoltage?16:
                Boss==Kind::Furnace?15:Boss==Kind::Overdrive?14:12;
            Expect(G.Phase==Phase::Ready && G.Display.Chips==Chips && FMath::IsNearlyEqual(G.Display.Mult,Mult,.0001) &&
                G.Gold==(Boss==Kind::TaxMan?4:6) && G.RunSpins==1,*Row.BossGimmickId);
            break;
        }
        }
        return;
    }
    if (SessionMode=="CircuitV3")
    {
        switch (SessionStep++)
        {
        case 0: Expect(G.SavedRun && G.SavedRun->Version==3,TEXT("real v3 file"));Click("resume");break;
        case 1:
            Expect(G.Phase==Phase::Shop && G.SavedRun && G.SavedRun->Version==USlatroRunSaveGame::CurrentVersion && G.Sold(4) && !G.Buy(4) &&
                   G.Route.Path.Num()==2 && G.UpcomingBoss()==ESlatroBossGimmick::HeavyLever &&
                   G.Offers==G.SavedRun->Offers && G.Dice.GetCurrentSeed()==G.SavedRun->Seed,TEXT("v3 stock, path and preview"));
            Shot(TEXT("V3Shop"));break;
        case 2: Click("next");break;
        case 3: Expect(G.Phase==Phase::MapSelect && G.Route.Valid(),TEXT("v3 migrated route"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="CircuitEvents")
    {
        // Same two-panel event UI, with a repeatable fixture for each mutually exclusive choice.
        auto Prepare=[&](FName Id)
        {
            ResetSelection();
            G.Notice.Reset(); G.ResolvedChoices.Reset();
            G.ActiveEventStations={Id,"fusion_forge"}; G.StockStations(27);
            G.ChangePhase(Phase::Event);
        };
        auto SeedOutcome=[&](int32 Win)
        {
            for (int32 Seed=1;Seed<100;++Seed)
            {
                FRandomStream Stream(Seed);
                if (Stream.RandRange(0,1)==Win) { G.Dice.Initialize(Seed);return; }
            }
        };
        switch (SessionStep++)
        {
        case 0: if (G.bHasSlot) G.DeleteRun();break;
        case 1: Click("play");break;
        case 2:
        {
            int32 Id=INDEX_NONE;
            for (int32 Seed=1;Seed<100 && Id==INDEX_NONE;++Seed)
            {
                G.Route.Generate(Seed);
                Id=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Event && N.Floor==5;});
            }
            if (Id==INDEX_NONE) {Expect(false,TEXT("event path"));Finish();return;}
            G.Route.TraceTo(Id); G.Gold=20; G.AddCard("classic"); Prepare("black_market");break;
        }
        case 3: Shot(TEXT("ChoiceStations"));break;
        case 4: Click("station");break;
        case 5: Click("card");break;
        case 6: Shot(TEXT("BlackMarket"));break;
        case 7: Click("choice");break;
        case 8:
            Expect(G.ActiveBag.Num()==2 && G.ActiveBag[0].bIsCursed &&
                G.Joker(G.ActiveBag.Last().Abilities[0].JokerId).Tier()>=ESlatroRarity::Rare &&
                G.Gold==20 && !G.ChooseEvent("black_market",0,FGuid()),TEXT("gift, curse and single claim"));
            Prepare("black_market");break;
        case 9: Click("station");break;
        case 10: Click("card");break;
        case 11: Click("choice",1);break;
        case 12:
            Expect(!G.ActiveBag[0].bIsCursed && G.Gold==14,TEXT("purify"));
            Prepare("black_market");break;
        case 13: Click("station");break;
        case 14: Click("choice",2);break;
        case 15:
            Expect(G.ResolvedChoices.Contains("black_market") && G.ActiveBag.Num()==2 && G.Gold==14,TEXT("reject dealer"));
            Prepare("overclock_bench");break;
        case 16: Click("station");break;
        case 17: Click("choice",1);break;
        case 18:
        {
            int32 Count=0;
            for (const auto& Strip:G.ReelStrips) for (const auto& F:Strip) Count+=!F.EnhancementId.IsNone();
            Expect(Count==2 && G.Gold==14 && G.PendingSpinPenalty==0,TEXT("two distinct enhancements"));
            Prepare("overclock_bench");break;
        }
        case 19: Click("station");break;
        case 20: Click("choice",2);break;
        case 21:
            Expect(G.ResolvedChoices.Contains("overclock_bench") && !G.PendingSpinPenalty,TEXT("reject overclock"));
            Prepare("scrap_salvage");break;
        case 22: Click("station");break;
        case 23: Shot(TEXT("Salvage"));break;
        case 24: Click("choice",1);break;
        case 25:
            Expect(G.Gold==18 && G.OwnedTickets.IsEmpty(),TEXT("safe recovery"));
            Prepare("scrap_salvage");break;
        case 26: Click("station");break;
        case 27: SeedOutcome(1);Click("choice");break;
        case 28:
            Expect(G.Gold==28 && G.OwnedTickets.Num()==1,TEXT("risky win"));
            G.Gold=30;Prepare("scrap_salvage");break;
        case 29: Click("station");break;
        case 30: SeedOutcome(0);Click("choice");break;
        case 31:
            Expect(G.Gold==24 && G.OwnedTickets.Num()==1,TEXT("risky loss"));
            Prepare("overclock_bench");break;
        case 32: Click("station");break;
        case 33: Click("card");break;
        case 34: Shot(TEXT("Overclock"));break;
        case 35: Click("choice");break;
        case 36:
            Expect(G.SavedRun && G.SavedRun->PendingSpinPenalty==1 && G.ActiveBag[0].Abilities[0].Level==3 &&
                   G.SavedRun->ResolvedChoices.Contains("overclock_bench"),TEXT("overclock saved"));
            Shot(TEXT("ChoiceDone"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode=="CircuitRestore")
    {
        switch (SessionStep++)
        {
        case 0: Click("resume");break;
        case 1:
            Expect(G.Phase==Phase::Event && G.PendingSpinPenalty==1 && G.Gold==24 && G.ActiveBag.Num()==2 &&
                G.ActiveBag[0].Abilities[0].Level==3 && !G.ChooseEvent("overclock_bench",1,FGuid()) &&
                !Hits.ContainsByPredicate([](const auto& H){return H.Action=="station" && H.Index==0;}),TEXT("resolved event stays closed"));
            Click("next");break;
        case 2: Shot(TEXT("PenaltyPreview"));break;
        case 3: Click("node",G.Route.Nodes.Num()-1);break;
        case 4:
            Expect(G.Phase==Phase::Ready && !G.PendingSpinPenalty && G.SpinsLeft==G.MaxSpins-1-
                int(G.Boss==ESlatroBossGimmick::LessSpin),TEXT("one-shot spin penalty"));
            G.StartBlind(3);break;
        case 5: Expect(G.SpinsLeft==G.MaxSpins,TEXT("penalty expired"));break;
        default: Finish();
        }
        return;
    }
    if (SessionMode.ToString().StartsWith(TEXT("Map")))
    {
        using Node=ESlatroMapNodeType;
        const Node Types[]={Node::Battle,Node::Shop,Node::Elite,Node::Workshop,Node::Event,Node::Boss};
        auto FindPath=[&](const FSlatroRoute& Route)
        {
            TArray<int32> Path;
            TFunction<bool(int32)> Walk=[&](int32 Id)
            {
                const auto& N=Route.Nodes[Id];
                if (N.Type!=Types[Path.Num()]) return false;
                Path.Add(Id);
                if (N.Floor==6) return true;
                for (int32 To:N.Next) if (Walk(To)) return true;
                Path.Pop();
                return false;
            };
            for (int32 i=0;i<Route.Nodes.Num() && Route.Nodes[i].Floor==1;++i) if (Walk(i)) break;
            return Path;
        };
        auto Enter=[&](int32 Floor,bool HoverOnly=false)
        {
            const auto Path=FindPath(G.Route);
            if (Path.Num()!=6) {Expect(false,TEXT("missing test path"));return;}
            Click("node",Path[Floor-1],HoverOnly);
        };
        auto Snapshot=[&]()
        {
            const auto* R=G.SavedRun.Get();
            return R && R->Version==USlatroRunSaveGame::CurrentVersion && R->BossDeck==G.BossDeck && R->Route.SameAs(G.Route) && R->GamePhase==G.Phase &&
                R->Gold==G.Gold && R->Offers==G.Offers && R->PurchasedMask==G.PurchasedMask &&
                R->RewardChoices==G.RewardChoices && R->Seed==G.Dice.GetCurrentSeed() &&
                R->Machine.Sequence==G.Machine.Snapshot().Sequence && R->Machine.SpinId==G.Machine.Snapshot().SpinId;
        };
        auto CheckTargets=[&](int32 Count)
        {
            TSet<int32> Visible;
            for (const auto& H:Hits) if (H.Action=="node")
            {
                Expect(G.Route.CanEnter(H.Index) && !Visible.Contains(H.Index),TEXT("only reachable node targets"));
                Visible.Add(H.Index);
                if (Count==1 && G.Route.Path.IsEmpty())
                    Expect(H.Index==0 && FMath::Abs(H.Rect.GetCenter().Y-720.f)<1.f,TEXT("centered first battle"));
            }
            Expect(Visible.Num()==Count,TEXT("all and only active targets"));
        };
        if (SessionMode=="MapBrief" || SessionMode=="MapOldWrite" || SessionMode=="MapOldRead")
        {
            auto Key=[&](FKey K)
            {
                FKeyEvent Event(K,FModifierKeysState(),0,false,0,0);
                App.ProcessKeyDownEvent(Event);
                App.ProcessKeyUpEvent(Event);
            };
            if (SessionErrors) {Finish();return;}
            if (SessionMode=="MapOldRead")
            {
                switch (SessionStep++)
                {
                case 0:
                    Expect(G.SavedRun && G.SavedRun->Version==5,TEXT("legacy QA slot on disk"));
                    Click("resume");break;
                case 1:
                    CheckTargets(2);
                    Expect(Snapshot() && !G.Route.HasSingleStart(),TEXT("keep both old starts"));
                    Key(EKeys::Down);Key(EKeys::Down);break;
                case 2:
                    Expect(MapFocus==1 && Snapshot(),TEXT("second legacy start focused only"));
                    Shot(TEXT("BriefOld"));break;
                case 3: Key(EKeys::Enter);break;
                case 4:
                    Expect(G.Phase==Phase::Ready && G.Route.Current==1 && Snapshot() && MapFocus==INDEX_NONE,
                        TEXT("enter original second start once"));break;
                default: Finish();
                }
                return;
            }
            switch (SessionStep++)
            {
            case 0: if (G.bHasSlot) G.DeleteRun();break;
            case 1: Click("play");break;
            case 2:
                if (SessionMode=="MapOldWrite")
                {
                    if (G.Writing()) {--SessionStep;break;}
                    auto* Old=NewObject<USlatroRunSaveGame>();
                    Old->Capture(G);
                    Old->Version=5;
                    Old->BossDeck.SetNum(9);
                    for (int32 I=0;I<9;++I) Old->BossDeck[I]=ESlatroBossGimmick(I+1);
                    for (auto& Node:Old->Route.Nodes) for (int32& To:Node.Next) ++To;
                    const auto Extra=Old->Route.Nodes[0];
                    Old->Route.Nodes.Insert(Extra,0);
                    Expect(Old->CanRestore(G) && UGameplayStatics::SaveGameToSlot(Old,G.Slot(TEXT("ActiveRun")),0),
                        TEXT("write isolated v5 multi-start map"));
                    Finish();break;
                }
                for (int32 Seed=1;Seed<=10000;++Seed)
                {
                    G.Route.Generate(Seed);
                    if (G.Route.Nodes[0].Next.Num()==3 && G.Route.Nodes[1].Type==Node::Battle &&
                        G.Route.Nodes[2].Type==Node::Shop && G.Route.Nodes[3].Type==Node::Elite &&
                        FindPath(G.Route).Num()==6) break;
                }
                Expect(FindPath(G.Route).Num()==6,TEXT("all six node types"));
                G.Route.TraceTo(0);
                G.Gold=85;
                G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(ESlatroBossGimmick::Furnace));
                G.SaveRun();
                ClickAt({350,85},true);break;
            case 3:
                CheckTargets(3);
                Expect(Snapshot() && MapFocus==INDEX_NONE,TEXT("compare only reachable exits"));
                Shot(TEXT("BriefChoices"));break;
            case 4: Click("node",1,true);break;
            case 5: Shot(TEXT("BriefBattle"));break;
            case 6: Enter(2,true);break;
            case 7: Shot(TEXT("BriefShop"));break;
            case 8: ClickAt({667,720},true);break;
            case 9: Shot(TEXT("BriefCurrent"));break;
            case 10: ClickAt({1732,720},true);break;
            case 11:
                Expect(Snapshot() && G.ActiveEventStations.IsEmpty() && G.Offers.IsEmpty(),TEXT("hover cannot draw rewards or stock"));
                Shot(TEXT("BriefBoss"));break;
            case 12:
                ProofHover.Reset();
                Key(EKeys::Down);Key(EKeys::Right);
                Expect(MapFocus!=INDEX_NONE && G.Route.Nodes[MapFocus].Floor==3,TEXT("arrow key dispatch"));
                break;
            case 13:
                Expect(MapFocus!=INDEX_NONE && G.Route.Nodes[MapFocus].Floor==3 && Snapshot(),TEXT("inspect future floor"));
                Key(EKeys::Enter);break;
            case 14:
                Expect(G.Phase==Phase::MapSelect && Snapshot(),TEXT("locked focus cannot enter"));
                Shot(TEXT("BriefFuture"));break;
            case 15: Key(EKeys::Left);Key(EKeys::Down);Key(EKeys::Down);break;
            case 16:
                Expect(MapFocus==3 && Snapshot(),TEXT("cycle second floor without committing"));
                Shot(TEXT("BriefKeyboard"));break;
            case 17: Key(EKeys::Left);Key(EKeys::Enter);
                Expect(MapFocus==0 && Snapshot(),TEXT("past node cannot be revisited"));
                Key(EKeys::Right);Key(EKeys::Down);break;
            case 18:
                Expect(G.Route.CanEnter(MapFocus),TEXT("explicit exit focus"));
                Key(EKeys::Enter);break;
            case 19:
                Expect(G.Route.Path.Num()==2 && G.Route.Current==2 && MapFocus==INDEX_NONE &&
                    G.Phase==Phase::Shop && Snapshot(),TEXT("keyboard follows same route entry"));
                Click("next");break;
            case 20:
                Expect(Snapshot() && G.Route.Path.Num()==2,TEXT("return after keyboard entry"));
                ClickAt({667,720},true);break;
            case 21: Shot(TEXT("BriefPast"));break;
            case 22: ClickAt({880,577},true);break;
            case 23: Shot(TEXT("BriefBlocked"));break;
            case 24:
            case 26:
            {
                const int32 F=SessionStep==25?4:5;
                const int32 Id=FindPath(G.Route)[F-1];
                const int32 First=G.Route.Nodes.IndexOfByPredicate([F](const auto& N){return N.Floor==F;});
                const int32 Last=G.Route.Nodes.IndexOfByPredicate([F](const auto& N){return N.Floor==F+1;})-1;
                ClickAt({667.f+(F-1)*213.f,720.f+(Id-(First+Last)*.5f)*143.f},true);
                break;
            }
            case 25: Shot(TEXT("BriefWorkshop"));break;
            case 27:
                Expect(Snapshot() && G.ActiveEventStations.IsEmpty() && G.Offers.IsEmpty(),TEXT("no hidden stock generated"));
                Shot(TEXT("BriefEvent"));break;
            case 28:
                G.PendingSpinPenalty=1;
                ClickAt({1732,720},true);break;
            case 29: Shot(TEXT("BriefPenalty"));break;
            default:
            {
                // Exercise every public rule at the same node. Keep the real deck on disk.
                const int32 Index=SessionStep-31;
                if (Index<G.BossDeck.Num())
                {
                    G.BossDeck=G.SavedRun->BossDeck;
                    G.BossDeck.Swap(0,Index);
                }
                else
                {
                    G.BossDeck=G.SavedRun->BossDeck;
                    G.PendingSpinPenalty=0;
                    Expect(Snapshot(),TEXT("all boss previews preserve map and RNG"));
                    Finish();
                }
                break;
            }
            }
            return;
        }
        if (SessionMode=="MapForkWrite" || SessionMode=="MapForkRead")
        {
            const bool Read=SessionMode=="MapForkRead";
            G.Speed=4;
            switch (SessionStep++)
            {
            case 0:
                if (!Read && G.bHasSlot) G.DeleteRun();
                if (Read) Expect(G.bHasSlot,TEXT("saved first reward on disk"));
                break;
            case 1: Click(Read?"resume":"play"); break;
            case 2:
                if (Read)
                {
                    Expect(G.Phase==Phase::Reward && G.Route.Path.Num()==1 && G.RewardChoices.Num()==3 &&
                        Snapshot() && !G.EnterNode(1),TEXT("reward survives restart and gates the fork"));
                    CheckTargets(0);
                    Shot(TEXT("MapRewardResumed")); break;
                }
                CheckTargets(1);
                for (int32 Seed=1;Seed<=512;++Seed)
                {
                    G.Route.Generate(Seed);
                    if (G.Route.Nodes[0].Next.Num()==2) break;
                }
                Expect(G.Route.Nodes[0].Next.Num()==2 && G.Route.HasSingleStart(),TEXT("two-way fixture"));
                G.SaveRun(); break;
            case 3:
                if (Read) {Click("skip");break;}
                ClickAt({880,648});
                Expect(G.Phase==Phase::MapSelect && G.Route.Path.IsEmpty() && !G.EnterNode(1),
                    TEXT("locked second floor rejects click and direct entry"));
                Click("node",0); break;
            case 4:
                if (Read)
                {
                    CheckTargets(2);
                    Expect(G.Phase==Phase::MapSelect && Snapshot() && !G.ClaimReward(-1),TEXT("two exits after one skip"));
                    Shot(TEXT("MapTwoWays"));break;
                }
                Expect(G.Phase==Phase::Ready && G.Route.Current==0,TEXT("started at zero"));
                for (auto& Strip:G.ReelStrips) for (auto& Cell:Strip) Cell.SymbolId="lemon";
                Click("lever"); break;
            case 5:
                if (Read) {Click("node",2);break;}
                Expect(G.Phase==Phase::Nudging,TEXT("lever led to nudging"));
                Click("settle");break;
            case 6:
                if (Read)
                    Expect(G.Phase!=Phase::MapSelect && G.Route.Current==2 && G.Route.Path.Num()==2 &&
                        Snapshot(),TEXT("second outlet taken"));
                else
                    Expect(G.Phase==Phase::Reward && G.LastGain==2880 && G.RewardChoices.Num()==3 &&
                        Snapshot(),TEXT("first combat saved at reward"));
                break;
            default: Finish();
            }
        }
        else if (SessionMode=="MapStart")
        {
            switch(SessionStep++)
            {
            case 0:
                if (G.bHasSlot) G.DeleteRun();
                for (int32 Seed=1;Seed<=512;++Seed)
                {
                    FSlatroRoute A,B;
                    A.Generate(Seed); B.Generate(Seed);
                    if (!A.Valid() || !A.HasSingleStart() || !A.SameAs(B)) {Expect(false,TEXT("invalid map seed"));break;}
                }
                break;
            case 1: Click("play"); break;
            case 2:
                Expect(G.Phase==Phase::MapSelect && Snapshot(),TEXT("new run opens saved map"));
                for (int32 Seed=1;Seed<=10000;++Seed)
                {
                    G.Route.Generate(Seed);
                    if (G.Route.Nodes[0].Next.Num()==3 && FindPath(G.Route).Num()==6) break;
                }
                G.Gold=70;
                G.SaveRun(); break;
            case 3:
                CheckTargets(1);
                Expect(G.Route.HasSingleStart() && G.Route.Nodes[0].Next.Num()==3 && Snapshot(),
                    TEXT("single start with three outlets"));
                Shot(TEXT("MapFirst"));break;
            case 4: Enter(1);break;
            case 5:
                Expect(G.Phase==Phase::Ready && Snapshot(),TEXT("entered first battle"));
                G.RoundScore=G.TargetScore; G.FinishScore(); break;
            case 6:
                Expect(G.Phase==Phase::Reward && G.RewardChoices.Num()==3 && Snapshot(),TEXT("saved 3 choices"));
                Shot(TEXT("MapReward"));break;
            case 7: Click("reward",1);break;
            case 8:
                Expect(G.ActiveBag.Num()==1 && G.Phase==Phase::MapSelect && Snapshot() && !G.ClaimReward(1),TEXT("one claim"));
                CheckTargets(3);
                Shot(TEXT("MapBranch")); break;
            case 9: bProofHovered=false; Enter(2,true);break;
            case 10: Shot(TEXT("MapPreview")); break;
            case 11:
                Expect(bProofHovered,TEXT("shop preview rendered on the highlighted fork"));
                Enter(2);break;
            case 12:
                Expect(G.Phase==Phase::Shop && Snapshot() && G.Offers.Num()==8 && G.PurchasedMask==0 &&
                    G.ComboOffers.Num()==2 && !G.EditReel(0,0,"cut",NAME_None),TEXT("five cartridge shop"));
                Shot(TEXT("MapShop"));break;
            default: Finish();
            }
        }
        else if (SessionMode=="MapBuy" || SessionMode=="MapLeave")
        {
            const bool Purchase=SessionMode=="MapBuy";
            switch (SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::Shop && Snapshot() && G.Offers.Num()==8 && G.Sold(4)!=Purchase,TEXT("cold stock and wallet"));
                if (Purchase) Click("buy",4);
                else Shot(TEXT("MapSold"));
                break;
            case 2:
                Expect(G.Phase==Phase::Shop && G.Sold(4) && !G.Buy(4) && Snapshot(),TEXT("fifth slot locked after purchase"));
                if (!Purchase) Click("next");
                break;
            case 3:
                if (!Purchase) Expect(G.Phase==Phase::MapSelect && Snapshot() && G.Route.Path.Num()==2,TEXT("map exit saved"));
                break;
            default: Finish();
            }
        }
        else if (SessionMode=="MapResume")
        {
            switch (SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
                Expect(G.Phase==Phase::MapSelect && G.Route.Path.Num()==2 && Snapshot(),TEXT("cold branch resume"));
                Enter(3);break;
            case 2:
                Expect(G.Phase==Phase::Ready && G.BlindIndex==1,TEXT("elite ready"));
                G.RoundScore=G.TargetScore; G.FinishScore();break;
            case 3:
                Expect(Snapshot() && G.OwnedTickets.Num()==1 && G.RewardChoices.Num()==3 &&
                    !G.RewardChoices.ContainsByPredicate([&](FName Id){return G.Joker(Id).Tier()==ESlatroRarity::Common;}),TEXT("elite reward"));
                Shot(TEXT("MapElite"));break;
            case 4: Click("skip");break;
            case 5: Expect(!G.ClaimReward(-1) && Snapshot(),TEXT("no double skip"));Enter(4);break;
            case 6: Shot(TEXT("MapWorkshop"));break;
            case 7: Click("reels");break;
            case 8:
                Expect(Modal=="reels" && G.Phase==Phase::Workshop,TEXT("workshop editor"));
                Click("pickcell",0); SessionStep=80; break;
            case 80: Click("editmode",1); break;
            case 81: Click("picktype",G.Symbols->GetRowNames().IndexOfByKey(FName("seven"))); break;
            case 82:
                Expect(G.EditCost(EditType,EditSymbol)==5 && G.Gold>=5,TEXT("seven insertion price"));
                Shot(TEXT("MapBalance")); break;
            case 83: Click("applyedit"); break;
            case 84:
                Expect(G.ReelStrips[0].Num()==13 && G.ReelStrips[0][1].SymbolId=="seven" && Snapshot(),TEXT("workshop saved"));
                Click("close"); SessionStep=9; break;
            case 9: Click("next");break;
            case 10: Enter(5);break;
            case 11:
                Expect(G.Phase==Phase::Event && G.ActiveEventStations.Num()==2 && Snapshot(),TEXT("event"));
                Shot(TEXT("MapEvent"));break;
            case 12: Click("next");break;
            case 13: Shot(TEXT("MapBoss"));break;
            case 14: Enter(6);break;
            case 15:
                Expect(G.Phase==Phase::Ready && G.BlindIndex==2,TEXT("boss ready"));
                G.RoundScore=G.TargetScore; G.FinishScore();break;
            case 16:
                Expect(G.Ante==2 && G.Phase==Phase::MapSelect && G.Route.Valid() && G.Route.HasSingleStart() && G.Route.Path.IsEmpty() &&
                    G.MaxBagSlots==5 && Snapshot() && !bLayoutWarning,TEXT("all nodes, bounds, next ante"));
                Shot(TEXT("MapAnte2"));break;
            default: Finish();
            }
        }
        else if (SessionMode=="MapLegacy")
        {
            switch (SessionStep++)
            {
            case 0: Expect(G.SavedRun && G.SavedRun->Version==2,TEXT("real stage one file"));Click("resume");break;
            case 1:
                Expect(Snapshot() && G.Route.Valid() && G.Route.Path.Num()==6 && G.MaxBagSlots==5 &&
                    G.Phase==Phase::HubShopAndEvents && G.Offers.Num()==8 && G.AltarUseCount==1 &&
                    G.ActiveBag.Num()==2 && G.ActiveBag[0].IsFused(),TEXT("real legacy service retained"));
                Shot(TEXT("MapMigration"));break;
            case 2: Click("next");break;
            case 3: Expect(Snapshot() && G.Phase==Phase::MapSelect && G.Ante==2 && G.MaxBagSlots==5,TEXT("legacy boss paid once"));break;
            default: Finish();
            }
        }
        return;
    }
    if(SessionMode.ToString().StartsWith(TEXT("Cycle")))
    {
        auto Press=[&](FKey Key,bool Repeat=false)
        {
            const FKeyEvent Event(Key,FModifierKeysState(),0,Repeat,0,0);
            App.ProcessKeyDownEvent(Event);
            App.ProcessKeyUpEvent(Event);
        };
        auto& Settings=*G.Settings;
        auto HasSlot=[&](const TCHAR* Name){return UGameplayStatics::DoesSaveGameExist(G.Slot(Name),0);};
        auto Loaded=[&](){return Cast<USlatroRunSaveGame>(UGameplayStatics::LoadGameFromSlot(G.Slot(TEXT("ActiveRun")),0));};
        auto HasForge=[&]()
        {
            return G.ActiveBag.Num()==1 && G.ActiveBag[0].Abilities.Num()==2 &&
                   G.ActiveBag[0].Abilities[0].JokerId=="lucky_seven" &&
                   G.ActiveBag[0].Abilities[1].JokerId=="chain_reactor";
        };
        if(SessionMode=="CycleBoss")
        {
            switch(SessionStep++)
            {
            case 0:
                if(G.bHasSlot) G.DeleteRun();
                G.Speed=4.f;Settings.bMuted=false;Settings.Machine=78; Settings.Scoring=64;
                G.SaveSettings();Mixer->Apply(Settings);break;
            case 1: Click("play");break;
            case 2:
                G.Route.TraceTo(G.Route.Nodes.Num()-1);
                G.BossDeck.Swap(0,G.BossDeck.IndexOfByKey(ESlatroBossGimmick::HeavyLever));
                G.StartBlind(2); G.Gold=90;
                for(auto& Strip:G.ReelStrips) for(auto& F:Strip) F.SymbolId="seven";
                G.AddCard("lucky_seven"); G.AddCard("chain_reactor");
                G.ActiveBag[0].Abilities[0].Level=10;
                G.ActiveBag[1].Abilities[0].Level=6;
                Expect(G.MaxBagSlots==4 && G.Speed==4,TEXT("pre-boss capacity, 4x"));
                Click("settings");break;
            case 3:
                Press(EKeys::SpaceBar);
                Expect(bSettings && G.Phase==Phase::Ready && G.RunSpins==0,TEXT("settings block spin"));
                Shot(TEXT("LeverSettings")); break;
            case 4: Click("done"); break;
            case 5:
            {
                const auto Indices=G.ReelIndices;
                const int32 Seed=G.Dice.GetCurrentSeed();
                Press(EKeys::SpaceBar,true); Press(EKeys::SpaceBar); Press(EKeys::SpaceBar);
                Expect(!LeverFocused() && G.RunSpins==0 && G.Phase==Phase::Ready && G.SpinsLeft==4 &&
                    G.ReelIndices==Indices && G.Dice.GetCurrentSeed()==Seed,TEXT("global Space cannot move the reels or consume a draw"));
                Click("lever"); Press(EKeys::SpaceBar);
                Expect(G.RunSpins==1 && G.Phase==Phase::Spinning && G.SpinsLeft==3,TEXT("lever pulls once"));
                break;
            }
            case 6:
                Press(EKeys::SpaceBar);
                Expect(G.Phase==Phase::Nudging && G.RunSpins==1,TEXT("Space ignored before settlement"));
                // Separate the two batches so StopOldest never has to break an age tie.
                Expect(FX->AuditVoices(true),TEXT("older chip requests"));
                SessionNext=Clock+.03f;break;
            case 7:
                // Settle immediately plays its own sixth chip. Sample the group before that request.
                Expect(FX->AuditVoices(false),TEXT("shared concurrency on 5 component requests at 4x"));
                Click("settle");
                Expect(G.Phase==Phase::Scoring && G.Speed==4,TEXT("entered 4x settlement"));
                Press(EKeys::SpaceBar);
                break;
            case 8:
                Expect(FX->AuditMask && FX->AuditMask->Load()==28,TEXT("audio thread retained latest three"));
                Expect(G.Phase==Phase::MapSelect && G.Ante==2 && G.Route.Valid() && G.MaxBagSlots==5 && G.RunSpins==1 &&
                   G.ScoredSpinsThisRound==1 && G.LastGain>double(MAX_int64) && G.Records.BestSpinScore>=G.LastGain,
                   TEXT("boss clear grants one slot and uncapped high score"));
                Shot(TEXT("LargeScore"));break;
            case 9:
            {
                int32 Id=INDEX_NONE;
                for (int Seed=1;Seed<=100 && Id==INDEX_NONE;++Seed)
                {
                    G.Route.Generate(Seed);
                    Id=G.Route.Nodes.IndexOfByPredicate([](const auto& N){return N.Type==ESlatroMapNodeType::Event;});
                }
                G.Route.TraceTo(Id);
                G.Phase=Phase::Event;
                G.ActiveEventStations={"fusion_forge","upgrade_altar"};
                Expect(G.ActiveBag.Num()==2 && G.UseFusionForge(G.ActiveBag[0].InstanceUid,G.ActiveBag[1].InstanceUid),TEXT("fusion"));
                const FGuid Card=G.AddCard("classic");
                Expect(G.UseUpgradeAltar(Card),TEXT("altar")); break;
            }
            case 10:
            {
                auto* R=Loaded();
                Expect(R && R->MaxBagSlots==5 && R->AltarUseCount==1 && R->ActiveBag.Num()==2 &&
                    R->ActiveBag[0].IsFused() && R->ActiveBag[1].Abilities[0].Level==2,TEXT("forge and altar disk snapshot"));
                Click("settings");break;
            }
            case 11: Expect(bSettings,TEXT("open in-game settings"));Click("done");break;
            default: Finish();
            }
        }
        else if(SessionMode=="CycleEvents")
        {
            switch(SessionStep++)
            {
            case 0:
                Expect(Settings.Machine==78 && Settings.Scoring==64 && G.Speed==4 && G.Records.BestSpinScore>double(MAX_int64),TEXT("reload high and mix"));
                Shot(TEXT("LargeRecord"));break;
            case 1: Click("resume");break;
            case 2:
            {
                const bool Restored=!G.bAtMenu && G.MaxBagSlots==5 && G.AtService(Phase::Event) &&
                    G.ActiveBag.Num()==2 && G.ActiveBag[0].IsFused() && G.ActiveBag[0].Abilities[0].Level==10 &&
                    G.ActiveBag[1].Abilities[0].Level==2 && G.AltarUseCount==1 && G.RunBest>double(MAX_int64) &&
                    G.ActiveEventStations.Contains("fusion_forge") && G.ActiveEventStations.Contains("upgrade_altar");
                Expect(Restored,TEXT("cold restore boss, score, fusion, altar"));
                if(!Restored) {Finish(); break;}
                G.ActiveEventStations={"gambler_anvil","dismantle_bench"};
                for(int Seed=1;Seed<4096;++Seed)
                {
                    FRandomStream Trial(Seed);
                    if(Trial.FRand()>=.65f) {G.Dice.Initialize(Seed); break;}
                }
                Expect(G.UseGamblersAnvil(G.ActiveBag[0].InstanceUid) && G.bLastAnvilCursed,TEXT("anvil curse"));
                break;
            }
            case 3:
            {
                auto* R=Loaded();
                Expect(R && R->GambleUses==1 && R->bLastAnvilCursed,TEXT("curse disk snapshot"));
                Expect(G.ActiveBag.Num()==2 && G.UseDismantleBench(G.ActiveBag[1].InstanceUid,false),TEXT("dismantle upgraded card"));
                break;
            }
            default: Finish();
            }
        }
        else if(SessionMode=="CycleOver")
        {
            switch(SessionStep++)
            {
            case 0: Click("resume");break;
            case 1:
            {
                const bool Restored=HasForge() && G.ActiveBag[0].bIsCursed && G.ActiveBag[0].Abilities[1].Level==7 && G.bLastAnvilCursed && G.GambleUses==1 &&
                    G.bDismantled && G.ComboLevels.FindRef("pair")==2 && G.ActiveEventStations.Contains("gambler_anvil") &&
                    G.ActiveEventStations.Contains("dismantle_bench");
                Expect(Restored,TEXT("cold restore curse, dismantle, station locks and combo reward"));
                if(!Restored) {Finish();break;}
                Expect(!G.UseDismantleBench(G.ActiveBag[0].InstanceUid,false),TEXT("no second dismantle after reload"));
                G.Route.TraceTo(0); G.ActiveEventStations.Reset(); G.StartBlind(3); G.SpinsLeft=1; G.TargetScore=1.e30;
                for(auto& Strip:G.ReelStrips) for(auto& Cell:Strip) Cell.SymbolId="lemon";
                break;
            }
            case 2:
                Press(EKeys::SpaceBar);Expect(G.Phase==Phase::Ready && !LeverFocused() && G.SpinsLeft==1,TEXT("global Space ignored on resume"));
                Press(EKeys::L);Press(EKeys::SpaceBar);
                Expect(G.Phase==Phase::Spinning && G.SpinsLeft==0,TEXT("focused lever works on resume"));break;
            case 3: Press(EKeys::Enter);break;
            case 4:
                Expect(G.Phase==Phase::GameOver && !HasSlot(TEXT("ActiveRun")) &&
                    HasSlot(TEXT("UserSettings")) && HasSlot(TEXT("HighScore")),TEXT("actual game over deletes progress only"));
                Shot(TEXT("GameOver"));break;
            default:Finish();
            }
        }
        else
        {
            Expect(G.bAtMenu && !G.SavedRun && !G.bHasSlot && !HasSlot(TEXT("ActiveRun")) &&
                G.Records.BestSpinScore>double(MAX_int64) && Settings.Machine==78 &&
                Settings.Scoring==64 && G.Speed==4,TEXT("cold restart after game over"));
            Finish();
        }
        return;
    }
    if(Proof)
    {
        auto Press=[&](FKey Key,bool Repeat=false)
        {
            FKeyEvent Event(Key,FModifierKeysState(),0,Repeat,0,0);
            App.ProcessKeyDownEvent(Event);
            App.ProcessKeyUpEvent(Event);
        };
        auto Available=[&](FName Key)
        {
            return Hits.ContainsByPredicate([&](const FSlatroHit& H){return H.Action==Key;});
        };
        const FVector2f Bottom(1490,970),Handle(1810,475);
        if(SessionMode=="BayProof")
        {
            FApp::SetFixedDeltaTime(1./30.);
            FApp::SetUseFixedTimeStep(true);
            SessionNext=Clock;
            switch(SessionStep++)
            {
            case 0:
            {
                // Independent level-two score checks on the cooked catalog, with no disk saves.
                const FName Lemon[]={"lemon","lemon","lemon","lemon","lemon"};
                const FName Pair[]={"lemon","lemon","seven","cherry","diamond"};
                const FName High[]={"cherry","bell","diamond","clover","seven"};
                const FName Two[]={"lemon","lemon","seven","seven","diamond"};
                const FName Triple[]={"lemon","lemon","lemon","seven","diamond"};
                const FName Flush[]={"bell","bell","lemon","lemon","crown"};
                const FName Full[]={"lemon","lemon","lemon","bell","bell"};
                const FName Cherries[]={"cherry","cherry","cherry","cherry","cherry"};
                const FName Bells[]={"bell","bell","seven","cherry","diamond"};
                const FName Clovers[]={"clover","clover","seven","cherry","diamond"};
                const FName Gems[]={"diamond","diamond","seven","cherry","bell"};
                const FName Crowns[]={"crown","crown","seven","cherry","diamond"};
                struct FCase {FName Id; const FName* Line; double Chips,Mult; int Money=6;};
                const FCase Cases[]={
                    {"cherry_chip",Lemon,441.5,12},{"lemon_zest",Lemon,475,12},{"bell_chime",Flush,148,23.8},
                    {"clover_coin",Lemon,421,12,11},{"diamond_spark",Lemon,310,70.75},{"crown_glow",Flush,148,14.4},
                    {"seven_chip",High,132.25,1},{"red_power",High,92.3,5.7},{"yellow_power",Flush,336,28.5},
                    {"chip_starter",Lemon,322.25,12},{"high_card_aid",High,155.75,12.75},{"one_pair_chip",Pair,173.25,2},
                    {"two_pair_plus",Two,280,17.1},{"triple_chip",Triple,297.5,4},{"flush_chip",Flush,406.5,19.1},
                    {"left_anchor",Lemon,334,12},{"mid_core",Lemon,240,26.1},{"piggy_bank",Lemon,240,12},
                    {"nudge_chip",Lemon,357.5,12},{"spare_spin",Pair,208.5,16.1},{"neighbor_match",Lemon,240,49.6},
                    {"odd_reels",Pair,86.3,6.7},{"even_reels",Pair,102.75,9.05},{"foil_collector",Pair,72.2,2},
                    {"cherry_jam",Cherries,335.75,30.8},{"cool_circuit",Clovers,172.8,16.1},{"fullhouse_amp",Full,477,38.9},
                    {"reel_trimmer",Lemon,282.3,16.7},{"ticket_broker",Lemon,357.5,26.1},{"voucher_chip",Lemon,392.75,28.45},
                    {"interest_coil",Lemon,240,12,10},{"combo_scholar",Lemon,287,19.05},
                    {"streak_capacitor",Lemon,451.5,40.2},{"boss_hunter",Lemon,475,40.2},
                    {"left_retrigger",Lemon,264,12},{"right_retrigger",Lemon,264,12},
                    {"cherry_xmult",Cherries,230,34.6},{"lemon_xmult",Lemon,240,36},
                    {"bell_resonance",Bells,52,5.1},{"clover_xmult",Clovers,60,5.1},
                    {"diamond_prism",Gems,72,6.1},{"crown_monarch",Crowns,84,6.6},
                    {"twopair_xmult",Two,139,7.6},{"fullhouse_xmult",Full,148,21.5},
                    {"nudge_overdrive",Lemon,240,33.1},{"no_nudge_zen",Lemon,240,28.9},
                    {"rich_multiplier",Lemon,240,33.1,20},{"poly_conductor",Lemon,240,36.4},
                    {"foil_overclock",Lemon,300,30.4},{"stash_reactor",Lemon,240,19.1},
                    {"first_xmult",Lemon,240,36},{"symmetry_xmult",Lemon,240,48.7},
                    {"rainbow_xmult",High,50,3.4},{"elite_slayer",Lemon,240,33.1}
                };
                for (const auto& C:Cases)
                {
                    G.StartNewRun(); G.EnterNode(0);
                    G.ReelIndices.Init(0,5);
                    G.UsedNudges=G.SpinsLeft=2;
                    for (int32 r=0;r<5;++r)
                    {
                        auto& Face=G.ReelStrips[r][0];
                        Face.SymbolId=C.Id=="cherry_chip"?FName("cherry"):C.Id=="clover_coin"?FName("clover"):
                            C.Id=="diamond_spark"?FName("diamond"):C.Line[r];
                    }
                    if (C.Id=="reel_trimmer") G.ReelStrips[0].Pop();
                    if (C.Id=="ticket_broker") G.OwnedTickets.Add("golden_lever");
                    if (C.Id=="voucher_chip") G.OwnedVouchers.Add(G.Vouchers->GetRowNames()[0]);
                    if (C.Id=="streak_capacitor") G.LastHandId="jackpot";
                    if (C.Id=="boss_hunter" || C.Id=="elite_slayer") G.BlindIndex=1;
                    if (C.Id=="nudge_overdrive") G.NudgesThisSpin=2;
                    if (C.Id=="rich_multiplier" || C.Id=="interest_coil") G.Gold=C.Money;
                    if (C.Id=="poly_conductor") G.ReelStrips[0][0].EnhancementId="holo";
                    if (C.Id=="foil_overclock") for (int32 I:{0,1}) G.ReelStrips[I][0].EnhancementId="foil";
                    if (C.Id=="stash_reactor") G.StorageStash.Add(G.CreateJokerInstance("classic"));
                    if (C.Id=="foil_collector") G.ReelStrips[4].Last().EnhancementId="foil";
                    G.AddCard(C.Id);
                    G.ActiveBag[0].Abilities[0].Level=2;
                    G.BuildQueue();
                    const auto& S=G.Queue.Last();
                    bool Ok=FMath::Abs(S.Chips-C.Chips)<.001 && FMath::Abs(S.Mult-C.Mult)<.001 &&
                        S.Money==C.Money && G.Queue.ContainsByPredicate([](const FScoringStep& Step)
                        {
                            return Step.JokerIndex==0;
                        });
                    if (C.Id=="piggy_bank" || C.Id=="interest_coil")
                    {
                        G.RoundScore=G.TargetScore;
                        G.FinishScore();
                        const int32 Bonus=C.Id=="piggy_bank"?7:9;
                        Ok&=G.Payout==G.BlindReward+2+2+C.Money/5+Bonus && G.Gold==C.Money+G.Payout;
                    }
                    Expect(Ok,*FString(TEXT("cartridge ")).Append(C.Id.ToString()));
                }
                G.StartNewRun(); G.EnterNode(0); G.Dice.Initialize(51);break;
            }
            case 1: Shot(TEXT("BayEmpty"));break;
            case 2:
            {
                G.MaxBagSlots=5;
                G.AddCard("classic"); G.AddCard("neon_overdrive");
                auto& Hybrid=G.ActiveBag.Last();
                Hybrid.Abilities.Add(G.CreateJokerInstance("vampire_reel").Abilities[0]);
                Hybrid.Abilities.Add(G.CreateJokerInstance("compound_wizard").Abilities[0]);
                G.AddCard("blueprint");
                G.AddCard("curse_eater");
                G.ActiveBag.Last().bIsCursed=true;
                G.StorageStash.Add(G.CreateJokerInstance("stash_hoarder"));
                G.StorageStash.Add(G.CreateJokerInstance("lemon_battery"));
                break;
            }
            case 3: Shot(TEXT("BayEquipped"));break;
            case 4: Shot(TEXT("BayFusedTip"));break;
            case 5: Click("stash");break;
            case 6: Expect(bStash,TEXT("storage tab"));break;
            case 7: Shot(TEXT("BayStashTip"));break;
            case 8: Click("card",0);break;
            case 9: Shot(TEXT("BayAction"));break;
            case 10:
                Click("move");
                Expect(!bStash && G.ActiveBag.Num()==5 && SeatedCartridge==G.ActiveBag.Last().InstanceUid && SeatPhase()==0.f,TEXT("storage insert"));
                Shot(TEXT("BayInsert"));break;
            case 11: Shot(TEXT("BaySnap"));break;
            case 12: SessionNext=Clock+.31f;break;
            case 13:
                Expect(SeatPhase()==1.f,TEXT("cartridge latched")); Shot(TEXT("BayFull"));break;
            case 14:
                G.Gold=60;
                G.Phase=Phase::HubShopAndEvents; G.GenerateHubOffers();
                G.Offers[0]="fusion_reactor"; G.Offers[1]="minimalist"; G.Offers[2]="neon_overdrive"; G.Offers[3]="stash_hoarder"; G.Offers[4]="lemon_zest";
                G.ActiveEventStations={"fusion_forge","upgrade_altar"};
                G.ChangePhase(Phase::HubShopAndEvents);break;
            case 15: Shot(TEXT("BayShopTip"));break;
            case 16: Shot(TEXT("BayShop"));break;
            case 17: Click("events");break;
            case 18: Shot(TEXT("BayForge"));break;
            case 19: Click("station",0);break;
            case 20: Shot(TEXT("BayStation"));break;
            case 21: Click("close");G.ActiveEventStations={"gambler_anvil","dismantle_bench"};break;
            case 22: Shot(TEXT("BayAnvil"));break;
            case 23: Click("card",0);break;
            case 24: Click("swap");break;
            case 25: Click("card",0);break;
            case 26:
                Expect(!bStash && G.ActiveBag.Num()==5 && G.ActiveBag[0].Abilities[0].JokerId=="lemon_battery" &&
                       G.ActiveBag[0].InstanceUid==SeatedCartridge && SeatPhase()<1.f,TEXT("swap seats incoming cartridge"));
                Shot(TEXT("BaySwap"));break;
            case 27: Act("help");break;
            case 28: Shot(TEXT("BayHelp"));break;
            case 29: ResetSelection(); bEvents=false; G.MaxBagSlots=6; break;
            case 30: Click("settings");SessionStep=130;break;
            case 130: Click("motion");break;
            case 131: Click("done");SessionStep=31;break;
            case 31: Click("buy",0);break;
            case 32:
                Expect(bReducedMotion && G.ActiveBag.Num()==6 && SeatedCartridge==G.ActiveBag.Last().InstanceUid && Page==1,TEXT("purchase on second page with reduced motion"));
                Shot(TEXT("BayReduced"));break;
            case 33:
                G.Notice.Reset();
                G.PurchasedMask=0;
                G.ActiveBag.Reset();
                for (FName Id:{FName("piggy_bank"),FName("neighbor_match"),FName("minimalist"),FName("glass_alchemist"),FName("foil_collector")})
                    G.AddCard(Id);
                Page=0;
                G.Offers[0]="clover_coin"; G.Offers[1]="odd_reels"; G.Offers[2]="debt_collector"; G.Offers[3]="midas_touch"; G.Offers[4]="left_anchor";
                Shot(TEXT("BayTiers"));break;
            case 34:
                G.ActiveBag.Reset();
                G.AddCard("lemon_battery"); G.AddCard("lemon_zest"); G.AddCard("yellow_power");
                Click("reels");break;
            case 35:
                Click("pickcell",0); Click("picktype",G.Symbols->GetRowNames().IndexOfByKey(FName("lemon")));break;
            case 36:
                Expect(Modal=="reels" && EditIndex==0 && EditSymbol=="lemon",TEXT("customizer lemon synergies"));
                Shot(TEXT("BaySynergy"));break;
            case 37:
                Click("close"); G.ActiveBag.Reset();break;
            default:
            {
                const int Batch=SessionStep-39;
                const auto Items=G.Jokers->GetRowNames();
                const int32 Pages=(Items.Num()+4)/5;
                const bool bTray=Batch>=Pages;
                const int32 First=(Batch%Pages)*5;
                if(Batch>=Pages*2 || Items.Num()!=146)
                {
                    Expect(Items.Num()==146 && !bLayoutWarning,TEXT("146 shop and tray entries, text bounds and minimum size"));
                    Finish();break;
                }
                G.Notice.Reset();
                Page=0;
                G.MaxBagSlots=5;
                G.ActiveBag.Reset();
                for(int i=0;i<5;i++)
                {
                    G.Offers[i]=Items[(First+i)%Items.Num()];
                    if (bTray) G.AddCard(G.Offers[i]);
                }
                Shot(FString(bTray?TEXT("BayTray"):TEXT("BayOffers"))+FString::Printf(TEXT("%02d"),Batch%Pages+1));break;
            }
            }
            return;
        }
        if(SessionMode=="ScoreProof" && FParse::Param(FCommandLine::Get(),TEXT("GlassTrace")))
        {
            // Window pixels transcribed from the saved viewport, independent
            // of the cabinet layout, action rectangles and render transforms.
            const int Pass=SessionStep/12, Step=SessionStep++%12;
            if (Pass==3) {Finish();return;}
            const bool Classic=Pass==1;
            const FString Prefix=FString::Printf(TEXT("Glass%d"),Pass);
            FString Encoded;
            FParse::Value(FCommandLine::Get(),TEXT("GlassPoints="),Encoded);
            TArray<FString> Points;
            Encoded.ParseIntoArray(Points,TEXT("+"),true);
            const bool Sample=Encoded.IsEmpty();
            const auto& Geo=GetCachedGeometry();
            const FVector2f Size=Geo.GetLocalSize();
            const FIntPoint Pixels=GEngine->GameViewport->Viewport->GetSizeXY();
            auto Window=App.FindWidgetWindow(TakeWidget());
            if (!Window || Pixels.GetMin()<=0 || (!Sample && Points.Num()!=12))
            {
                Expect(false,TEXT("expected six real pixel pairs per view"));Finish();return;
            }
            auto Point=[&](int I)
            {
                FString X,Y;
                Points[(Classic?6:0)+I].Split(TEXT(":"),&X,&Y);
                const FVector2f Local(FCString::Atoi(*X)*Size.X/Pixels.X,FCString::Atoi(*Y)*Size.Y/Pixels.Y);
                return FVector2f(Geo.LocalToAbsolute(Local));
            };
            auto Send=[&](int From,int To=-1)
            {
                FVector2f Last=Point(From);
                for (int Stage:{0,1,2})
                {
                    if (Stage==1 && To<0) continue;
                    const auto Pos=Point(Stage && To>=0?To:From);
                    auto Items=Window->GetHittestGrid().GetBubblePath(Pos,0.f,false,0);
                    FWidgetPath Path(Items);
                    TSet<FKey> Buttons;
                    if (Stage!=2) Buttons.Add(EKeys::LeftMouseButton);
                    const FPointerEvent E(FSlateApplication::CursorPointerIndex,Pos,Last,Buttons,
                        Stage==1?EKeys::Invalid:EKeys::LeftMouseButton,0,FModifierKeysState());
                    if (!Stage) App.RoutePointerDownEvent(Path,E);
                    else if (Stage==1) App.RoutePointerMoveEvent(Path,E,false);
                    else App.RoutePointerUpEvent(Path,E);
                    Last=Pos;
                }
            };
            switch(Step)
            {
            case 0:
                if (Pass) Press(EKeys::F3);
                G.StartNewRun(); G.EnterNode(0);
                G.Dice.Initialize(51); G.TargetScore=1000000; G.Speed=1;
                G.AddCard("classic"); G.AddCard("lemon_battery"); G.AddCard("pair_boost");
                G.Notice.Reset();
                break;
            case 1:
                Expect(bWorkshopView!=Classic && G.ActiveBag.Num()==3 && G.Phase==Phase::Ready,TEXT("ready after view switch"));
                Shot(Prefix+TEXT("Ready"));
                if (Sample) SessionStep=(Pass+1)*12;
                break;
            case 2:
                if (G.ActiveBag.Num()==3)
                {
                    const auto A=G.ActiveBag[0].InstanceUid, B=G.ActiveBag[1].InstanceUid, C=G.ActiveBag[2].InstanceUid;
                    Send(0,1);
                    Expect(!Drag.Active() && G.ActiveBag.Num()==3 && G.BayOrder(0)==0 && G.BayOrder(1)==1 &&
                        G.ActiveBag[0].InstanceUid==B && G.ActiveBag[1].InstanceUid==A && G.ActiveBag[2].InstanceUid==C,
                        TEXT("physical card swap preserves instances and order"));
                }
                break;
            case 3:
                Shot(Prefix+TEXT("Swapped"));
                Send(2);
                Expect(G.RunSpins==0 && G.SpinsLeft==4 && Modal.IsNone() && !LeverFocused() && G.Phase==Phase::Ready,TEXT("bezel inactive"));
                break;
            case 4: Press(EKeys::H);break;
            case 5:
                Send(3);
                Expect(Modal=="help" && G.RunSpins==0 && G.SpinsLeft==4,TEXT("modal intercepts grip"));
                Shot(Prefix+TEXT("Blocked"));
                break;
            case 6: Press(EKeys::Escape);break;
            case 7:
                Send(3);
                Expect(G.Phase==Phase::Spinning && G.RunSpins==1 && G.SpinsLeft==3,TEXT("one pull, one debit"));
                SessionNext=Clock+1.85f;break;
            case 8:
                Expect(G.Phase==Phase::Nudging && G.NudgesLeft==4,TEXT("stopped unlocked"));
                Shot(Prefix+TEXT("Stopped"));break;
            case 9:
            {
                const auto Before=G.ReelIndices;
                Send(4);
                Expect(G.NudgesLeft==3 && G.ReelIndices[1]!=Before[1] && G.RunSpins==1,TEXT("second reel nudge"));
                break;
            }
            case 10:
                Shot(Prefix+TEXT("Nudged"));break;
            case 11:
                Send(5);
                Expect(G.ScoredSpinsThisRound==1 && G.RunSpins==1 && G.SpinsLeft==3 && G.Phase==Phase::Scoring,
                    TEXT("collect without spinning"));
                Shot(Prefix+TEXT("Collect"));
                SessionNext=Clock+4.f;break;
            }
            const FString Row=FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n"),Pass,Step,
                Pixels.X,Pixels.Y,int(bWorkshopView),int(G.Phase),int(G.SpinsLeft),int(G.RunSpins),int(G.NudgesLeft),
                int(G.ScoredSpinsThisRound),int(SessionErrors));
            FFileHelper::SaveStringToFile(Row,*(FPaths::ProjectSavedDir()/TEXT("GlassTrace.csv")),
                FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append);
            return;
        }
        if(SessionMode=="ScoreProof" && FParse::Param(FCommandLine::Get(),TEXT("CabinetFilm")))
        {
            // Capture only the isolated no-save test viewport at fixed simulation time.
            int Frame=SessionStep++;
            SessionNext=Clock;
            if (Frame==0)
            {
                FApp::SetFixedDeltaTime(1./30.);
                FApp::SetUseFixedTimeStep(true);
                G.StartNewRun(); G.EnterNode(0);
                G.Dice.Initialize(51); G.TargetScore=9500; G.Speed=1;
                G.AddCard("classic"); G.AddCard("lemon_battery"); G.AddCard("pair_boost");
                G.Notice.Reset();
            }
            if (Frame==39) Click("lever");
            if (Frame==103) Click("up",1);
            if (Frame==126) Click("down",1);
            if (Frame==157) Click("settle");
            if (Frame==247 || Frame==282) Press(EKeys::F3);
            if (Frame==260) Expect(!bWorkshopView,TEXT("film switched to 2D"));
            if (Frame==300) Expect(bWorkshopView && Drum && Drum->Assembled(),TEXT("film returned to 3D"));
            if (Frame==318)
            {
                Expect(G.RunSpins==1 && G.NudgesLeft==2 && G.ScoredSpinsThisRound==1 && G.RoundScore>0,TEXT("film input and settlement"));
                Finish();return;
            }
            if(Frame>=18) Shot(FString::Printf(TEXT("Film/Play%03d"),Frame-18));
            return;
        }
        if(SessionMode=="LeverProof")
        {
            // Isolated -game -SlatroTest run. Capture every frame at a fixed simulation step.
            const int32 Mode=SessionStep/48, Frame=SessionStep%48;
            if(Mode>=3) { Finish(); return; }
            SessionNext=Clock;
            ++SessionStep;
            if(Frame==0)
            {
                FApp::SetFixedDeltaTime(1./30.);
                FApp::SetUseFixedTimeStep(true);
                G.StartNewRun(); G.EnterNode(0);
                G.Speed=Mode==0?1.f:Mode==1?4.f:2.f;
                bReducedMotion=Mode==2;
                G.Dice.Initialize(51);
            }
            if(Frame==3)
            {
                if(Mode==0) ClickAt(Handle);
                else { Press(EKeys::L); Press(EKeys::SpaceBar); }
                Expect(G.Phase==Phase::Spinning && LeverPhase()==0.f,TEXT("lever starts on accepted input"));
            }
            if(Frame==5)
            {
                Press(EKeys::SpaceBar,true);
                ClickAt(Handle);
                Expect(G.RunSpins==1 && LeverPhase()>0.f,TEXT("no restart while pulled"));
            }
            if(Frame==8)
                Expect(FMath::IsNearlyEqual(LeverPhase(),5.f/(30.f*LeverDuration),.003f),
                       TEXT("lever follows game time during capture"));
            if (Frame>=2 && Frame<=47)
                Expect(Drum && Drum->ProjectionError()<.05f,TEXT("3D roller and tip stay on the input track"));
            if(Frame>=2 && Frame<=(Mode==0?31:Mode==1?21:17))
                Shot(FString::Printf(TEXT("Lever%d_%02d"),Mode,Frame-2));
            if(Frame==47)
                Expect(LeverPhase()==1.f && G.Phase==Phase::Nudging && G.RunSpins==1 && G.SpinsLeft==3,
                       TEXT("returned once, one spin consumed"));
            return;
        }
        switch(SessionStep++)
        {
        case 0:
            G.StartNewRun(); G.EnterNode(0);
            G.Dice.Initialize(51);
            G.Records.BestSpinScore=1.23e22;
            G.Records.BestAnte=8;
            G.Records.BestBlindsCleared=23;
            G.TargetScore=9500;
            G.Speed=1.f;
            break;
        case 1:
            Expect(Available("lever") && !Available("settle") && !LeverFocused(),TEXT("ready lever only"));
            Expect(Drum && Drum->ProjectionError()<.05f,TEXT("camera aligned to input drawing"));
            Expect(Available("keywords") && Available("hands") && Available("reels") && Available("optionsmenu") &&
                !Available("speed") && !Available("settings") && !Available("sound") && !Available("motion"),TEXT("four tools on rail"));
            Shot(TEXT("ScoreReady"));
            if (!FParse::Param(FCommandLine::Get(),TEXT("SlatroClassic")))
            {
                Expect(bWorkshopView && Drum && Drum->Assembled() && Drum->FixtureCount()>=24,TEXT("live machine and physical sockets"));
                SessionStep=131;
            }
            break;
        case 131:
        {
            auto Before=G.ReelIndices;
            const int Seed=G.Dice.GetCurrentSeed();
            Press(EKeys::F3);
            Expect(!bWorkshopView && Before==G.ReelIndices && Seed==G.Dice.GetCurrentSeed(),TEXT("2D switch cannot spin or consume RNG"));
            break;
        }
        case 132:
            Expect(Available("lever") && !Available("settle") && !bWorkshopView,TEXT("classic hit grid rebuilt"));
            Shot(TEXT("VaultClassic"));break;
        case 133:
            Press(EKeys::F3);
            Expect(bWorkshopView && G.SpinsLeft==4 && G.RunSpins==0,TEXT("3D restored without changing the run"));
            SessionStep=2;
            break;
        case 2:
        {
            const auto Indices=G.ReelIndices;
            const int32 Seed=G.Dice.GetCurrentSeed();
            Press(EKeys::SpaceBar); Press(EKeys::Enter); Press(EKeys::Up);
            ClickAt(Bottom); Press(EKeys::SpaceBar,true);
            Expect(G.RunSpins==0 && G.SpinsLeft==4 && G.NudgesLeft==4 && G.Phase==Phase::Ready &&
                !G.ScoredSpinsThisRound && G.ReelIndices==Indices && G.Dice.GetCurrentSeed()==Seed,
                TEXT("global Space, Enter, arrow and bottom cannot start or move reels"));
            Press(EKeys::L);
            Expect(LeverFocused() && G.RunSpins==0,TEXT("L selects actual lever without pulling"));
            Press(EKeys::SpaceBar,true);
            Expect(G.RunSpins==0,TEXT("held space ignored while focused"));
            break;
        }
        case 3: Shot(TEXT("LeverFocus"));break;
        case 4:
            Press(EKeys::Escape); Press(EKeys::SpaceBar);
            Expect(!LeverFocused() && G.RunSpins==0 && Modal.IsNone(),TEXT("escape releases lever"));
            Press(EKeys::H);break;
        case 5:
            Press(EKeys::L); Press(EKeys::SpaceBar);Press(EKeys::Enter);Press(EKeys::Up);ClickAt(Handle);ClickAt(Bottom);
            Expect(Modal=="help" && !Available("lever") && G.RunSpins==0 && !LeverFocused(),TEXT("help blocks cabinet"));
            Shot(TEXT("LeverHelp"));break;
        case 6: Press(EKeys::Escape);break;
        case 7:
            Press(EKeys::L); Press(EKeys::SpaceBar); Press(EKeys::SpaceBar,true); ClickAt(Handle);
            Expect(G.RunSpins==1 && G.SpinsLeft==3 && G.Phase==Phase::Spinning && !LeverFocused(),TEXT("one focused spin, no stale double click"));
            break;
        case 8:
            Press(EKeys::SpaceBar); Press(EKeys::L); Press(EKeys::Enter);Press(EKeys::Up);ClickAt(Bottom);ClickAt(Handle);
            Expect(G.RunSpins==1 && G.NudgesLeft==4 && G.Phase==Phase::Spinning && !Available("settle") && !Available("lever"),TEXT("locked during spin"));
            Shot(TEXT("ScoreSpin"));SessionNext=Clock+1.3f;break;
        case 9:
            Press(EKeys::SpaceBar);Press(EKeys::L);ClickAt(Handle);
            Expect(G.Phase==Phase::Nudging && Available("settle") && !Available("lever") && G.RunSpins==1 && G.NudgesLeft==4,TEXT("only settle enabled after stop"));
            Press(EKeys::Down);
            Press(EKeys::Enter); ClickAt(Bottom);
            Expect(G.NudgesLeft==3 && G.Phase==Phase::Nudging && !G.CanSettle(),TEXT("nudge lockout blocks early settlement"));
            break;
        case 10: Click("up",2); Expect(G.NudgesLeft==2,TEXT("mouse nudge"));break;
        case 11: Shot(TEXT("ScoreSettle"));break;
        case 12: Click("settings");break;
        case 13:
            Press(EKeys::Enter);Press(EKeys::Up);Press(EKeys::L);Press(EKeys::SpaceBar);ClickAt(Handle);ClickAt(Bottom);
            Expect(bSettings && !Available("settle") && G.NudgesLeft==2 && G.Phase==Phase::Nudging,TEXT("settings blocks settlement and nudge"));
            Click("done");break;
        case 14:
            Click("settle");ClickAt(Bottom);Press(EKeys::Enter);Press(EKeys::Enter,true);
            Expect(G.Phase==Phase::Scoring && G.ScoredSpinsThisRound==1 && G.RunSpins==1 && G.NudgesLeft==2,TEXT("one mouse settlement"));
            break;
        case 15:
            Press(EKeys::SpaceBar);Press(EKeys::Enter);Press(EKeys::L);Press(EKeys::Down);ClickAt(Handle);ClickAt(Bottom);
            Expect(G.Phase==Phase::Scoring && !Available("settle") && G.RunSpins==1 && G.ScoredSpinsThisRound==1 && G.NudgesLeft==2,TEXT("scoring locked"));
            Shot(TEXT("ScoreCounting"));break;
        case 16:
            if(G.Phase==Phase::Scoring) {--SessionStep;break;}
            Expect(G.RoundScore>0 && G.RoundScore==G.LastGain && G.ScoredSpinsThisRound==1,TEXT("result updated once"));
            G.StartNewRun(); G.EnterNode(0);G.BlindName=TEXT("보스 블라인드 · 가장자리 봉쇄");
            G.RoundScore=1234567; G.TargetScore=7654321; G.Records.BestSpinScore=7654321;
            break;
        case 17: Shot(TEXT("ScoreNormal"));break;
        case 18:
            G.RoundScore=1.23e12-123; G.TargetScore=1.23e12; G.LastGain=1.23e12-124;
            G.Records.BestSpinScore=1.23e22;G.RunBest=1.23e12-123;
            Mouse=FVector2f(-1,-1);break;
        case 19: Shot(TEXT("ScoreExtreme"));break;
        case 20: bProofHovered=false; ClickAt(FVector2f(239,900),true);break;
        case 21: ClickAt(FVector2f(239,900),true);Shot(TEXT("ScoreHover"));break;
        case 22: Expect(bProofHovered,TEXT("hover rendered"));Mouse=FVector2f(-1,-1);Press(EKeys::I);break;
        case 23:
            Press(EKeys::L);Press(EKeys::SpaceBar);Press(EKeys::Enter);ClickAt(Handle);
            Expect(Modal=="scores" && G.RoundScore==1.23e12-123 && G.Records.BestSpinScore==1.23e22 && !G.RunSpins,TEXT("details preserve full integers and block input"));
            Shot(TEXT("ScoreDetails"));break;
        case 24:
            Click("close");
            FSystemResolution::RequestResolutionChange(1360,900,EWindowMode::Windowed);
            SessionNext=Clock+1.25f;
            break;
        case 25:
            Shot(TEXT("ScoreResized"));break;
        case 26:
            G.StartNewRun(); G.EnterNode(0);G.TargetScore=999999;
            // A known five-lemon jackpot must award exactly 240 x 12, once.
            for(auto& Strip:G.ReelStrips) for(auto& Cell:Strip) Cell.SymbolId="lemon";
            G.Speed=2.f;
            Click("settings"); SessionStep=126;break;
        case 126:
            if (bWorkshopView) { Click("view"); SessionStep=134; }
            else Click("motion");
            break;
        case 134:
            Expect(bSettings && !bWorkshopView && Available("view"),TEXT("classic settings toggle"));
            Shot(TEXT("VaultOptions2D"));break;
        case 135:
            Click("view"); break;
        case 136:
            Expect(bSettings && bWorkshopView && Available("view"),TEXT("workbench settings toggle"));
            Click("motion"); SessionStep=127;break;
        case 127: Click("done");break;
        case 128:
            SessionStep=27;
            Click("lever");
            Expect(G.Phase==Phase::Spinning && G.RunSpins==1 && bReducedMotion,TEXT("mouse lever with reduced motion after resize"));
            SessionNext=Clock+1.f;break;
        case 27:
            Press(EKeys::Enter,true);
            Expect(G.CanSettle() && G.ScoredSpinsThisRound==0,TEXT("repeated enter ignored"));
            Press(EKeys::Enter);Press(EKeys::Enter);ClickAt(Bottom);
            Expect(G.Phase==Phase::Scoring && G.ScoredSpinsThisRound==1 && G.NudgesLeft==4 && G.RunSpins==1,TEXT("single enter settlement"));
            break;
        case 28:
            if(G.Phase==Phase::Scoring) {--SessionStep;break;}
            Expect(G.RoundScore==2880 && G.LastGain==2880 && G.Phase==Phase::Ready &&
                G.RunSpins==1 && G.ScoredSpinsThisRound==1,TEXT("one lever pull awards exactly 2880 once"));
            Shot(TEXT("ScoreFirst"));break;
        case 29:
            Expect(!LeverFocused() && !Available("settle") && Available("lever"),TEXT("lever focus released after payout"));
            for(int i=0;i<3;++i)
            {
                ClickAt(Bottom);
                Press(EKeys::Enter);
                Press(EKeys::Enter,true);
                Press(EKeys::SpaceBar);
                Press(EKeys::SpaceBar,true);
            }
            SessionNext=Clock+1.3f;break;
        case 30:
            Expect(G.RoundScore==2880 && G.LastGain==2880 && G.Phase==Phase::Ready &&
                G.RunSpins==1 && G.ScoredSpinsThisRound==1 && G.SpinsLeft==3 && G.NudgesLeft==4,
                TEXT("no duplicate score, spin or nudge on repeated global input after payout"));
            UE_LOG(LogTemp,Display,TEXT("SLATRO RECHECK pulls=%d settles=%d score=%.17g spinsLeft=%d nudgesLeft=%d"),
                G.RunSpins,G.ScoredSpinsThisRound,G.RoundScore,G.SpinsLeft,G.NudgesLeft);
            Shot(TEXT("ScoreRetry"));break;
        default: Finish();
        }
        return;
    }
    auto& S=*G.Settings;
    if(SessionMode=="Write")
    {
        switch(SessionStep++)
        {
        case 0: if(G.bHasSlot) G.DeleteRun(); break;
        case 1: Expect(G.bAtMenu && !G.SavedRun,TEXT("empty menu")); Shot(TEXT("MainMenu"));break;
        case 2: Click("settings");break;
        case 3:
            Expect(bSettings,TEXT("settings"));
            ChangeVolume(0,80); ChangeVolume(1,25); ChangeVolume(2,75);
            if(S.bMuted) Act("sound");
            if(!S.bReduced) Act("motion");
            if(!S.bCRT) Click("crt");
            for(int i=0;i<2 && G.Speed!=4;i++) Act("speed");
            break;
        case 4: Mixer->AuditMix(); Click("testaudio"); Shot(TEXT("Settings"));break;
        case 5: Click("sound");break;
        case 6: Mixer->AuditMix(); Expect(S.bMuted,TEXT("mute"));Click("sound");break;
        case 7: Click("done"); break;
        case 8: Click("play");break;
        case 9: Expect(!G.bAtMenu && G.Gold==6 && G.SavedRun,TEXT("new run")); Click("node",0);SessionStep=100;break;
        case 100: Click("lever"); SessionStep=10;break;
        case 10: Expect(G.Phase==Phase::Nudging && G.SavedRun && G.SavedRun->SpinsLeft==3,TEXT("spin")); Click("menu");break;
        case 11: Expect(G.bAtMenu && G.SavedRun && G.SavedRun->GamePhase==Phase::Nudging,TEXT("menu after save"));Click("resume");break;
        case 12:
            Expect(!G.bAtMenu && G.SpinsLeft==3,TEXT("resume"));
            G.RoundScore=G.TargetScore-1;
            Click("settle"); break;
        case 13:
            Expect(G.RoundScore>=G.TargetScore && G.SavedRun && G.SavedRun->RoundScore==G.RoundScore && G.SavedRun->GamePhase==Phase::Reward && G.SavedRun->RewardChoices.Num()==3,TEXT("settle and clear autosave"));
            G.ClaimReward(-1); G.StartBlind(4); G.MigrateRoute(443); G.Gold=100;
            G.AddCard("compound_wizard");
            if(!G.ActiveBag.IsEmpty())
            {
                auto& Card=G.ActiveBag[0];
                Card.Abilities.Append(G.CreateJokerInstance("vampire_reel").Abilities);
                Card.Abilities[0].StoredMult=2.1f; Card.Abilities[1].Level=3; Card.bIsCursed=true;
            }
            G.StorageStash.Add(G.CreateJokerInstance("lemon_battery"));
            G.OwnedTickets={"golden_lever"}; G.ComboLevels.Add("pair",3);
            G.Phase=Phase::HubShopAndEvents; G.GenerateHubOffers(); G.ChangePhase(Phase::HubShopAndEvents);
            break;
        case 14: Expect(G.Offers.Num()==8 && G.SavedRun && G.SavedRun->Offers==G.Offers,TEXT("stock autosave"));break;
        case 15: Click("buy");break;
        case 16:
            Expect(G.Gold<100 && G.SavedRun && G.SavedRun->Gold==G.Gold,TEXT("buy autosave"));
            while(G.ReelStrips[4].Num()<20) G.ReelStrips[4].Add(FReelCell(G.ReelStrips[4][1]));
            G.ReelStrips[4][19].EnhancementId="gold";
            G.ReelStrips[4][19].SymbolId="seven";
            G.Notice.Reset();Click("reels"); break;
        case 17: Click("pickcell",99); break;
        case 18: Click("picktype",G.Symbols->GetRowNames().IndexOfByKey(FName("lemon"))); break;
        case 19: Shot(TEXT("ReelCustomizer"));break;
        case 20: Click("applyedit");break;
        case 21:
            Expect(G.SavedRun && G.SavedRun->ReelStrips[4].Cells.Num()==20 && G.SavedRun->ReelStrips[4].Cells.Last().SymbolId=="lemon" && G.SavedRun->ReelStrips[4].Cells.Last().EnhancementId=="gold",TEXT("reel 5 cell 20 keep enhancement"));
            Click("close");break;
        case 22: Click("settings"); break;
        case 23: Click("manual"); break;
        case 24:
            Expect(G.Notice.Contains(TEXT("저장했습니다")),TEXT("manual save"));
            Click("done");
            G.ActiveEventStations={"upgrade_altar","fusion_forge"};
            if(!G.StorageStash.IsEmpty()) Expect(G.UseUpgradeAltar(G.StorageStash[0].InstanceUid),TEXT("upgrade event"));
            break;
        case 25:
            Expect(G.SavedRun && G.SavedRun->AltarUseCount==1 && G.SavedRun->StorageStash.Num()==1 && G.SavedRun->StorageStash[0].Abilities[0].Level==2,TEXT("event autosave"));
            G.OwnedVouchers.Add("vip_discount");
            G.GambleUses=1; G.LuckMeter=55; G.LastGain=12345678; G.UpdateRecords();
            for(int i=0;i<25;i++){G.Gold=200+i; G.SaveRun();}
            break;
        case 26: Expect(G.SavedRun && G.SavedRun->Gold==224,TEXT("latest snapshot")); Click("menu"); break;
        case 27: Shot(TEXT("Continue"));break;
        default: Finish();
        }
        return;
    }
    switch(SessionStep++)
    {
    case 0:
        Expect(G.bAtMenu && G.SavedRun && G.SavedRun->Gold==224,TEXT("cold start"));
        Expect(G.Records.BestSpinScore>=12345678 && S.Master==80 && S.Machine==25 && S.Scoring==75 && S.bCRT && S.bReduced && !S.bMuted && G.Speed==4,TEXT("profile"));
        Mixer->AuditMix();Shot(TEXT("Reload"));break;
    case 1: Click("play"); break;
    case 2: Expect(Modal=="new",TEXT("overwrite prompt"));Shot(TEXT("Overwrite"));break;
    case 3: Click("close");break;
    case 4: Click("resume");break;
    case 5:
        Expect(!G.bAtMenu && G.SavedRun && G.Phase==Phase::HubShopAndEvents && G.Gold==224 && G.LuckMeter==55 && G.GambleUses==1 && G.Sold(0) &&
            G.Offers==G.SavedRun->Offers && G.ActiveEventStations==G.SavedRun->ActiveEventStations && G.Dice.GetCurrentSeed()==G.SavedRun->Seed,TEXT("hub and RNG"));
        Expect(G.AltarUseCount==1 && G.ComboLevels.FindRef("pair")==3 && G.OwnedVouchers.Contains("vip_discount") && G.OwnedTickets.Contains("golden_lever"),TEXT("events and inventory"));
        Expect(G.StorageStash.Num()==1 && !G.ActiveBag.IsEmpty() && G.ActiveBag[0].bIsCursed && G.ActiveBag[0].Abilities.Num()==2 &&
            FMath::IsNearlyEqual(G.ActiveBag[0].Abilities[0].StoredMult,2.1f) && G.ActiveBag[0].Abilities[1].Level==3 && G.ReelStrips[4].Num()==20 &&
            G.ReelStrips[4].Last().SymbolId=="lemon" && G.ReelStrips[4].Last().EnhancementId=="gold",TEXT("cards and strips"));
        Shot(TEXT("RestoredHub"));break;
    case 6: Click("settings");break;
    case 7: Click("erase");break;
    case 8: Expect(Modal=="erase",TEXT("delete prompt")); Shot(TEXT("Delete"));break;
    case 9: Click("eraseyes");break;
    case 10: Expect(G.bAtMenu && !G.bHasSlot && !G.SavedRun,TEXT("delete"));Click("play");break;
    case 11: G.SaveRun();G.SaveRun();G.ChangePhase(Phase::GameOver);break;
    case 12:
        Expect(!G.bHasSlot && !UGameplayStatics::DoesSaveGameExist(G.Slot(TEXT("ActiveRun")),0) &&
            UGameplayStatics::DoesSaveGameExist(G.Slot(TEXT("HighScore")),0) && UGameplayStatics::DoesSaveGameExist(G.Slot(TEXT("UserSettings")),0),TEXT("game over, pending writes, persistent slots"));
        Click("menu");break;
    case 13: Expect(G.bAtMenu,TEXT("return from game over")); Click("play");break;
    case 14: Click("node",0);SessionStep=101;break;
    case 101: Click("lever");SessionStep=15;break;
    case 15: Click("settle"); Act("menu"); break;
    case 16: Expect(G.bAtMenu && G.SavedRun && G.SavedRun->RoundScore>0,TEXT("menu during scoring"));Click("play");break;
    case 17: Click("restart");break;
    case 18: Expect(!G.bAtMenu && G.SavedRun && G.SavedRun->RoundScore==0 && G.Gold==6 && G.Records.BestSpinScore>=12345678 && S.Master==80,TEXT("confirmed overwrite"));Click("menu");break;
    case 19: Click("settings");break;
    case 20: Click("erase");break;
    case 21: Click("eraseyes");break;
    case 22: Expect(G.bAtMenu && !G.bHasSlot,TEXT("main menu delete"));break;
    default: Finish();
    }
}
