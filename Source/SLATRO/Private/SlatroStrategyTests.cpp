#include "SlatroGameSubsystem.h"

#if WITH_EDITOR
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
// Shared visible-row policy used by the packaged RunFirst..RunEndless sessions.
namespace SlatroRunTest
{
    int32 Nudge(const USlatroGameSubsystem& G,int32& Direction);
    int32 Value(const USlatroGameSubsystem& G,FName Id,bool bPreferDrive,int32 EnergyPolicy);
}

namespace SlatroStrategies
{
    using Game=USlatroGameSubsystem;
    using P=ESlatroGamePhase;
    using K=ESlatroGear;
    using Node=ESlatroMapNodeType;
    enum EPlan {Seven,Wild,Sync,Control,Bank,Discharge,Heat,Loop,Parallel,Memory,Classic,Count};
    struct FPlan
    {
        const TCHAR* Name;
        // The last card is removed in the matched ablation.
        TArray<FName> Cards;
        TArray<FName> Related;
        bool Wants(FName Id) const {return Cards.Contains(Id) || Related.Contains(Id);}
    };
    const FPlan Plans[]={
        {TEXT("seven"),{"seven_chip","red_power","all_in_jackpot","lucky_seven"},{"turbo_motor"}},
        {TEXT("wild"),{"conversion_dynamo","power_chip","lemon_battery","wild_amp"},{}},
        {TEXT("sync"),{"transmission","resonance_amp","gear_dynamo","gear_master"},{"chain_drive"}},
        {TEXT("control"),{"solo_drive","hold_control","fine_control","island_circuit"},{"forecast_sensor"}},
        {TEXT("bank"),{"micro_gen","reel_gen","power_bank","power_amp"},{"super_bank","power_chip","nudge_gen"}},
        {TEXT("discharge"),{"micro_gen","reel_gen","nudge_gen","discharge"},{"jackpot_gen","compound_plant"}},
        {TEXT("heat"),{"heat_gen","heat_bank","runaway","heat_amp"},{"immortal_engine"}},
        {TEXT("loop"),{"reel_gen","electric_control","overvoltage","thermo_gen"},{"micro_gen","nudge_gen","electric_motor","discharge"}},
        {TEXT("parallel"),{"upper_sensor","dual_reader","center_focus","parallel_cpu"},{"variable_bus","lower_sensor"}},
        {TEXT("memory"),{"memory_core","record_circuit","adaptive_memory","symbol_copier"},{"full_restore"}},
        {TEXT("general"),{"cherry_pop","golden_bell","pair_boost","classic"},{"cherry_chip","spin_addict","lemon_battery","first_strike"}}
    };
    static_assert(UE_ARRAY_COUNT(Plans)==Count);

    bool Core(const Game& G,int32 Plan)
    {
        auto Has=[&](FName Id){return G.HasDrive(Id);};
        const bool Power=Has("micro_gen") || Has("reel_gen") || Has("nudge_gen") || Has("jackpot_gen");
        switch (Plan)
        {
            case Seven:
            {
                int32 Tuned=0;
                for (const auto& Strip:G.ReelStrips)
                    Tuned+=Strip.FilterByPredicate([](const auto& F){return F.SymbolId=="seven";}).Num()>=2;
                return Tuned>=3 && (Has("seven_chip") || Has("lucky_seven") || Has("red_power"));
            }
            case Wild:
                for (const auto& Strip:G.ReelStrips) for (const auto& F:Strip)
                    if (F.bWild && (Has("wild_amp") || Has("conversion_dynamo"))) return true;
                return false;
            case Sync:
                return G.Gears.Links.ContainsByPredicate([](const auto& Link){return Link.Kind==K::Sync;}) &&
                    (Has("transmission") || Has("gear_master") || Has("resonance_amp"));
            case Control: return Has("solo_drive") || Has("hold_control");
            case Bank: return Power && (Has("power_amp") || Has("power_chip"));
            case Discharge: return Power && Has("discharge");
            case Heat: return Has("heat_gen") && (Has("heat_amp") || Has("runaway"));
            case Loop: return Power && (Has("electric_control") || Has("electric_motor") || Has("discharge")) &&
                Has("overvoltage") && Has("thermo_gen");
            case Parallel: return Has("parallel_cpu");
            case Memory: return Has("memory_core") || Has("symbol_copier") || Has("full_restore");
            case Classic:
            {
                int32 Found=0;
                for (FName Id:Plans[Classic].Cards) Found+=Has(Id);
                for (FName Id:Plans[Classic].Related) Found+=Has(Id);
                return Found>=2;
            }
        }
        return false;
    }

    // Editor-only alternatives use the same wallet, strip operations and visit order.
    enum class EEditPlan { Normal, Defer, Rebuild, Skip };
    struct FVisit
    {
        int32 Stage=0,Floor=0,Before=0,After=0,Replaced=0,Cost=0,Pairs=0,PairCost=0,Enhanced=0;
        int32 Reels[5]={};
        int32 Variety=0,Desired=0,Blocked=0,NextWin=0,NextPaid=0;
    };
    struct FSample
    {
        TArray<FVisit> Workshops;
        int32 First=0,Battles=0,Wins=0,Bosses=0,BossWins=0,Spins=0,Nudges=0,Spent=0,Paid=0;
        int32 Seen=0,Taken=0,Changes=0,Endless=0,EndWin=0,EndPlayed=0,Failure=0,Actions=0;
        int64 Produced=0,Consumed=0,Heated=0,Cooled=0;
        double Points=0,Peak=0;
        TArray<double> Gains;
        double Stage[4]={};
        int32 Played[4]={};
    };

    int32 Path(const Game& G,int32 Plan)
    {
        int32 Best=-1,Rank=-1;
        const bool Events=Plan!=Seven && Plan!=Classic;
        for (int32 I=0;I<G.Route.Nodes.Num();++I)
        {
            if (!G.Route.CanEnter(I)) continue;
            const Node Type=G.Route.Nodes[I].Type;
            const int32 Weight=Type==Node::Event?(Events?6:3):Type==Node::Workshop?5:Type==Node::Shop?4:
                Type==Node::Elite && G.Ante==1?2:Type==Node::Elite?0:1;
            if (Weight>Rank) {Rank=Weight;Best=I;}
        }
        return Best;
    }

    // One offer decision per reward/shop/station. Count shown cards even if unaffordable.
    bool Offer(Game& G,int32 Plan,bool Reserve,FSample& Sample,FName Site=NAME_None)
    {
        const bool Shop=G.Phase==P::Shop, Reward=G.Phase==P::Reward;
        const auto& Pool=Shop?G.Offers:Reward?G.RewardChoices:G.StationOffers(Site);
        const auto& Spec=Plans[Plan];
        auto Rank=[&](FName Id)
        {
            if (Spec.Wants(Id)) return G.HasDrive(Id)?7:Spec.Cards.Contains(Id)?10:9;
            if (G.IsDriveId(Id) || FSlatroEnergy::Owns(Id)) return 0;
            return SlatroRunTest::Value(G,Id,false,0);
        };
        int32 Best=INDEX_NONE,Value=0;
        const bool Full=G.ActiveBag.Num()>=G.MaxBagSlots;
        for (int32 I=0;I<(Shop?5:Pool.Num());++I)
        {
            const FName Id=Pool[I];
            Sample.Seen+=Spec.Wants(Id);
            const int32 V=Rank(Id);
            if (V<=Value || (Full && (V<7 || (G.StorageStash.Num()>=G.MaxStashSlots && !(Shop && G.UpgradeLevel(Id)))))) continue;
            if (Shop && (V<3 || G.OfferPrice(I)+(Reserve?6:0)>G.Gold)) continue;
            Best=I; Value=V;
        }
        if (Best<0) return !Reward || G.ClaimReward(INDEX_NONE);
        const FName Id=Pool[Best];
        const int32 Old=G.StorageStash.Num();
        FSlatroStationPlan Pick;
        Pick.Offer=Best;
        if (!(Shop?G.Buy(Best):Reward?G.ClaimReward(Best):G.ApplyStation(Site,Pick))) return false;
        Sample.Taken+=Spec.Wants(Id);
        if (G.StorageStash.Num()>Old)
        {
            int32 Worst=-1,Low=Value;
            for (int32 I=0;I<G.ActiveBag.Num();++I)
            {
                const FName Current=G.ActiveBag[I].Abilities[0].JokerId;
                if (!Spec.Wants(Current) && Rank(Current)<Low) {Low=Rank(Current);Worst=I;}
            }
            if (Worst>=0)
            {
                if (!G.SwapCards(G.ActiveBag[Worst].InstanceUid,G.StorageStash.Last().InstanceUid)) return false;
                ++Sample.Changes;
            }
        }
        return true;
    }

    bool Visit(Game& G,int32 Plan,bool Reserve,FSample& Sample,EEditPlan Edits)
    {
        const int32 Before=G.Gold;
        const FName Desired=Plan==Seven?"seven":"cherry";
        if (G.Phase==P::Shop)
        {
            if (!Offer(G,Plan,Reserve,Sample)) return false;
        }
        else if (G.Phase==P::Workshop)
        {
            auto& V=Sample.Workshops.AddDefaulted_GetRef();
            V.Stage=G.Ante;
            V.Floor=G.Route.Path.Num();
            V.Before=Before;
            for (int32 I=0;I<12;++I) for (int32 R=0;R<5;++R)
            {
                const auto& Strip=G.ReelStrips[R];
                if (!Strip.IsValidIndex(I)) continue;
                const int32 Budget=G.Gold-(Reserve?6:0);
                if (Strip[I].SymbolId==Desired)
                {
                    if (Strip[I].EnhancementId.IsNone() && Budget>=G.EditCost("enhance","glass"))
                    {
                        if (!G.EditReel(R,I,"enhance","glass")) return false;
                        ++V.Enhanced;
                    }
                    continue;
                }
                if (Edits==EEditPlan::Skip || Strip[(I+Strip.Num()-1)%Strip.Num()].SymbolId==Desired ||
                    Strip[(I+1)%Strip.Num()].SymbolId==Desired) continue;
                const auto Cost=G.EditCost("replace",Desired);
                const auto Pair=G.EditCost("add",Desired)+G.EditCost("cut",NAME_None);
                if (Edits==EEditPlan::Defer && Cost>Pair) continue;
                if (Edits==EEditPlan::Rebuild && Cost>Pair && Budget>=Pair && Strip.Num()<20 &&
                    !Strip[I].bWild && Strip[I].EnhancementId.IsNone())
                {
                    if (!G.EditReel(R,I,"add",Desired) || !G.EditReel(R,I,"cut",NAME_None)) return false;
                    ++V.Pairs;
                    V.PairCost+=int32(Pair);
                    continue;
                }
                if (Budget<Cost) {V.Blocked=1;continue;}
                if (!G.EditReel(R,I,"replace",Desired)) return false;
                ++V.Replaced;
                ++V.Reels[R];
                V.Cost+=int32(Cost);
            }
            V.After=G.Gold;
            for (const auto& Strip:G.ReelStrips)
            {
                TSet<FName> Ids;
                for (const auto& Face:Strip) {Ids.Add(Face.SymbolId); V.Desired+=Face.SymbolId==Desired;}
                V.Variety+=Ids.Num();
            }
        }
        else if (G.Phase==P::Event)
        {
            for (const FName Id:G.ActiveEventStations)
            {
                if (Id=="scrap_salvage" || Id=="overclock_bench") {if (!G.ChooseEvent(Id,1,{})) return false;}
                else if (Id=="gear_forge" && Plan==Sync)
                {
                    const int32 Pick=G.Gears.Offers.IndexOfByKey(K::Sync);
                    const int32 Link=G.Gears.Links.IndexOfByPredicate([](const auto& L){return L.Kind==K::None;});
                    if (Pick>=0 && Link>=0 && !G.ClaimGear(Pick,Link)) return false;
                }
                else if (Id=="special_mod")
                {
                    FSlatroStationPlan Pick;
                    Pick.Index=0; Pick.Reel=0; Pick.Enhancement="foil";
                    if (G.PreviewStation(Id,Pick).Allowed() && !G.ApplyStation(Id,Pick)) return false;
                }
                else if (Id=="circuit_lab" || Id=="power_plant" || Id=="hot_foundry" || Id=="tech_supply")
                {
                    if (!Offer(G,Plan,Reserve,Sample,Id)) return false;
                }
            }
        }
        else return false;
        Sample.Spent+=FMath::Max(0,Before-G.Gold);
        G.ContinueRun();
        return G.Phase==P::MapSelect;
    }
}

bool USlatroGameSubsystem::CheckStrategies()
{
    using namespace SlatroStrategies;
    if (GetWorld() || !bNoSave || Jokers->GetRowNames().Num()!=146) return false;
    int32 Descriptions=0;
    FString Policy;
    FParse::Value(FCommandLine::Get(),TEXT("ReelPolicy="),Policy);
    const EEditPlan Edits=Policy=="defer"?EEditPlan::Defer:Policy=="rebuild"?EEditPlan::Rebuild:
        Policy=="skip"?EEditPlan::Skip:EEditPlan::Normal;
    if (!Policy.IsEmpty() && Edits==EEditPlan::Normal) return false;
    FString Visits=TEXT("plan,mode,seed,ante,floor,before,after,replace,cost,pairs,paircost,glass,r1,r2,r3,r4,r5,variety,desired,blocked,nextwin,nextpaid\n");
    for (FName Id:Jokers->GetRowNames())
    {
        const auto& Row=Joker(Id);
        for (int32 Lv=1;Lv<=10;++Lv)
        {
            const FString Text=Describe(Id,Lv);
            if (Text.IsEmpty() || Text.Contains(TEXT("{")) || Text.Contains(TEXT("}")) ||
                (Lv==1 && Text!=Row.DescLv1) || (Lv==2 && Text!=Row.DescLv2) || (Lv==3 && Text!=Row.DescLv3))
            {
                UE_LOG(LogTemp,Error,TEXT("Q14 text mismatch %s %d"),*Id.ToString(),Lv);
                return false;
            }
            ++Descriptions;
        }
    }

    // All live policies have the same information and input limits. No lookahead
    // into the reward RNG, replaying a decision, or resetting a losing run.
    auto Play=[&](int32 Plan,FSample& S,int32 Fixture)
    {
        const bool Fixed=Fixture>0;
        NextNudge=0;
        int32 Held=INDEX_NONE;
        if (Plan==Control && HasDrive("hold_control"))
            for (int32 R=0;R<5;++R) if (Cell(R).SymbolId=="seven")
            {
                if (DriveAction("hold_control",R)) {++S.Actions;Held=R;} break;
            }
        if (!Spin() || Phase!=P::Nudging || Spin()) return false;
        ++S.Spins;
        if (Fixed)
        {
            // Supply an identical stop tape to all 22 matched configurations.
            // Controls still earn their own additional moves.
            FRandomStream Tape(Fixture*173+S.Spins);
            for (int32 R=0;R<5;++R)
            {
                const int32 At=Tape.RandRange(0,11);
                if (R!=Held) ReelIndices[R]=At;
            }
            Dice.Initialize(Fixture*269+S.Spins);
            ShowPreview();
        }
        if (Plan==Control && HasDrive("solo_drive"))
            for (int32 R=0;R<5;++R) if (!ScoresReel(R))
            {
                S.Actions+=DriveAction("solo_drive",R);
                NextNudge=0;
                break;
            }
        const int32 Budget=Fixed?1:NudgesLeft+1;
        for (int32 Action=0;Action<Budget;++Action)
        {
            int32 Dir=0,R=INDEX_NONE;
            if (Plan==Seven) for (int32 I=0;I<5 && R<0;++I)
                if (CanNudge(I) && Cell(I).SymbolId!="seven")
                    for (int32 Step:{-1,1}) if (Cell(I,Step).SymbolId=="seven") {R=I;Dir=Step;break;}
            if (R<0) R=SlatroRunTest::Nudge(*this,Dir);
            if (R<0) break;
            if (!NudgeReel(R,Dir)) return false;
            S.Actions+=(MovedMask & (MovedMask-1))!=0;
            NextNudge=0;
            ++S.Nudges;
        }
        if (Plan==Memory)
        {
            if (HasDrive("memory_core") && Drive.Previous.Num()==5)
                for (int32 R=0;R<5;++R) if (Drive.Previous[R].SymbolId!=Cell(R).SymbolId &&
                    EvaluateWith(R,Drive.Previous[R].SymbolId)!=Hand &&
                    ComboOrder.IndexOfByKey(EvaluateWith(R,Drive.Previous[R].SymbolId))<ComboOrder.IndexOfByKey(Hand))
                {S.Actions+=DriveAction("memory_core",R);break;}
            if (HasDrive("symbol_copier"))
            {
                int32 Best=ComboOrder.IndexOfByKey(Hand),From=-1,Delta=0;
                for (int32 R=0;R<5;++R) for (int32 D:{-1,1}) if (ReelIndices.IsValidIndex(R+D))
                {
                    const int32 Rank=ComboOrder.IndexOfByKey(EvaluateWith(R+D,Cell(R).SymbolId));
                    if (Rank<Best) {From=R;Delta=D;Best=Rank;}
                }
                if (From>=0) S.Actions+=DriveAction("symbol_copier",From,Delta);
            }
            if (HasDrive("full_restore") && LastHandId=="jackpot" && Hand!="jackpot")
                S.Actions+=DriveAction("full_restore",0);
        }
        if (Plan==Parallel && HasDrive("upper_sensor"))
        {
            const int32 Original=ComboOrder.IndexOfByKey(Hand);
            if (DriveAction("upper_sensor",0,-1))
            {
                if (ComboOrder.IndexOfByKey(Hand)>=Original) DriveAction("upper_sensor",0,0);
                else ++S.Actions;
            }
        }
        S.Actions+=AutoWild();
        const int32 Previous=ScoredSpinsThisRound;
        if (!Settle() || Settle() || Queue.IsEmpty() || Phase!=P::Scoring) return false;
        for (int32 Step=0;Step<=Queue.Num()+3 && !bScoreCommitted;++Step) AdvanceScore();
        if (!bScoreCommitted || !FMath::IsFinite(LastGain) || !FMath::IsFinite(RoundScore) ||
            ScoredSpinsThisRound!=Previous+1 || Energy.Power<0 || Energy.Heat<0) return false;
        S.Points+=LastGain;
        S.Gains.Add(LastGain);
        S.Stage[Ante-1]+=LastGain;
        ++S.Played[Ante-1];
        S.Peak=FMath::Max(S.Peak,LastGain);
        S.Produced+=Energy.Produced; S.Consumed+=Energy.Spent;
        S.Heated+=Energy.Heated; S.Cooled+=Energy.Cooled;
        const bool Won=RoundScore>=TargetScore;
        const int32 Before=Gold;
        FinishScore();
        if (Won)
        {
            ++S.Wins; S.Paid+=Gold-Before;
            for (FVisit& V:S.Workshops)
                if (!V.NextWin) {V.NextWin=1; V.NextPaid=Gold-Before;}
        }
        return !Settle() && Gold>=0 && Phase!=P::Scoring;
    };

    constexpr int32 Runs=512;
    FString Results=TEXT("plan,mode,seed,points,peak,first,battles,wins,bosses,bosswins,spins,nudges,gold,spent,paid,seen,taken,changes,endless,endplayed,endwin,failure,produced,consumed,heated,cooled,actions,stage1,stage2,stage3,stage4,played1,played2,played3,played4,gains\n");
    auto Report=[&](int32 Plan,int32 Mode,int32 Seed,const FSample& S)
    {
        // Retain individual settlements for tail statistics without flooding the build log.
        Results.Appendf(TEXT("%s,%d,%d,%.17g,%.17g,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lld,%lld,%lld,%lld,%d,%.17g,%.17g,%.17g,%.17g,%d,%d,%d,%d"),
            Plans[Plan].Name,Mode,Seed,S.Points,S.Peak,S.First,S.Battles,S.Wins,S.Bosses,S.BossWins,
            S.Spins,S.Nudges,Gold,S.Spent,S.Paid,S.Seen,S.Taken,S.Changes,S.Endless,S.EndPlayed,S.EndWin,S.Failure,
            S.Produced,S.Consumed,S.Heated,S.Cooled,S.Actions,
            S.Stage[0],S.Stage[1],S.Stage[2],S.Stage[3],S.Played[0],S.Played[1],S.Played[2],S.Played[3]);
        for (int32 I=0;I<S.Gains.Num();++I)
        {
            Results.AppendChar(I?'|':',');
            Results.Appendf(TEXT("%.17g"),S.Gains[I]);
        }
        Results+=TEXT("\n");
        for (const FVisit& V:S.Workshops)
            Visits.Appendf(TEXT("%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n"),
                Plans[Plan].Name,Mode,Seed,V.Stage,V.Floor,V.Before,V.After,V.Replaced,V.Cost,V.Pairs,V.PairCost,
                V.Enhanced,V.Reels[0],V.Reels[1],V.Reels[2],V.Reels[3],V.Reels[4],V.Variety,V.Desired,V.Blocked,V.NextWin,V.NextPaid);
    };
    for (int32 Plan=0;Plan<SlatroStrategies::Count;++Plan)
    {
        const auto& Spec=Plans[Plan];
        for (FName Key:Spec.Cards) if (!Jokers->GetRowMap().Contains(Key)) return false;
        for (FName Key:Spec.Related) if (!Jokers->GetRowMap().Contains(Key)) return false;
        for (int32 Seed=1;Seed<=Runs;++Seed)
        {
            for (int32 Mode=0;Mode<4;++Mode)
            {
                FSample S;
                Dice.Initialize(Seed); BeginRun();
                if (Mode<2)
                {
                    for (int32 I=0;I<3+Mode;++I) if (!AddCard(Spec.Cards[I]).IsValid()) return false;
                    if (Plan==Seven) for (auto& Strip:ReelStrips)
                        for (auto& F:Strip) if (F.SymbolId=="cherry") F.SymbolId="seven";
                    if (Plan==Wild) for (int32 R:{0,2}) ReelStrips[R][0].bWild=true;
                    if (Plan==Sync)
                    {
                        for (auto& Link:Gears.Links) Link.Kind=K::Sync;
                        Gears.Earned[int32(K::Sync)]=4;
                    }
                    if (!EnterNode(0)) return false;
                    TargetScore=1.e90;
                    for (int32 T=0;T<4;++T)
                        if (!Play(Plan,S,Seed))
                        {
                            UE_LOG(LogTemp,Error,TEXT("matched fail %s seed %d turn %d"),Spec.Name,Seed,T);
                            return false;
                        }
                    if (S.Spins!=4 || S.Nudges>4) return false;
                    Report(Plan,Mode,Seed,S);
                    continue;
                }
                for (int32 Action=0;Phase!=P::GameOver && Ante<=4;++Action)
                {
                    if (Action>350 || Gold<0) return false;
                    if (Phase==P::MapSelect)
                    {
                        if (!Route.Valid() || !Route.HasSingleStart() || !EnterNode(Path(*this,Plan))) return false;
                        if (Phase==P::Ready)
                        {
                            ++S.Battles;
                            if (!S.First && Core(*this,Plan)) S.First=S.Battles;
                            S.Bosses+=BlindIndex%3==2;
                            S.EndPlayed+=Ante==4;
                        }
                    }
                    else if (Phase==P::Ready)
                    {
                        const int32 Wins=S.Wins;
                        const bool IsBoss=BlindIndex%3==2, Endless=Ante==4;
                        if (!Play(Plan,S,0))
                        {
                            UE_LOG(LogTemp,Error,TEXT("campaign fail %s seed %d phase %d"),Spec.Name,Seed,int32(Phase));
                            return false;
                        }
                        if (S.Wins>Wins)
                        {
                            S.BossWins+=IsBoss;
                            S.EndWin+=Endless;
                        }
                        if (Phase==P::GameOver) S.Failure=1+BlindIndex%3;
                    }
                    else if (Phase==P::Reward)
                    {
                        if (!Offer(*this,Plan,Mode==3,S)) return false;
                    }
                    else if (IsService())
                    {
                        if (!Visit(*this,Plan,Mode==3,S,Edits)) return false;
                    }
                    else if (Phase==P::VictoryEndlessPrompt)
                    {
                        S.Endless=1; ContinueRun();
                    }
                    else return false;
                }
                if (S.Battles-S.Wins!=int(Phase==P::GameOver) || S.EndWin>S.EndPlayed || S.Taken>S.Seen) return false;
                Report(Plan,Mode,Seed,S);
            }
        }
        UE_LOG(LogTemp,Display,TEXT("Q14 POLICY %s matched=%d campaigns=%d"),Spec.Name,2*Runs,2*Runs);
    }
    const FString File=FPaths::ProjectSavedDir()/TEXT("SlatroStrategies.csv");
    if (!FFileHelper::SaveStringToFile(Visits,*(FPaths::ProjectSavedDir()/TEXT("SlatroWorkshops.csv")),
        FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
    if (!FFileHelper::SaveStringToFile(Results,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        UE_LOG(LogTemp,Error,TEXT("Unable to write %s"),*File);
        return false;
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO Q14 policies=%d descriptions=%d paired=%d campaigns=%d"),int32(SlatroStrategies::Count),Descriptions,Runs*SlatroStrategies::Count*2,Runs*SlatroStrategies::Count*2);
    return true;
}
#endif
