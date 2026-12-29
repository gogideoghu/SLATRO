// The cabinet is one paint surface. Keep the glossary and its hover runs in
// the same coordinate space and font metrics. Only explicit controls add hits.
void FTable::Glossary()
{
    using namespace SlatroKeywords;
    const int32 Total=U.Matches.Num();
    Panel(78,58,1764,964,Slate,Edge,22);
    Cog(153,128,42,Mint);
    Text(TEXT("키워드 도감"),215,87,380,78,36,Pearl,ETypeFace::Bold,-1);
    Text(TEXT("SLATRO    /    FIELD GUIDE"),605,95,535,62,20,Muted,ETypeFace::Body,-1);
    Text(N(Total)+TEXT("개  /  ")+N(G.Keywords->GetRowMap().Num()),1340,97,220,58,21,Mint,ETypeFace::Body,1);
    Btn("close",0,TEXT("닫기  ESC"),1590,95,205,62);
    Inset(124,190,603,67);
    Box(130,200,4,47,Mint,2);
    Btn("clearquery",0,TEXT("×"),668,198,50,50,Steel,Pearl,26);
    float X=768;
    for (int32 I=0;I<=Categories;++I)
    {
        const float W=I==0?82:I==5?190:I==1?128:146;
        const bool On=I==U.Filter;
        Btn("filter",I,Category(I),X,190,W,66,On?Mint:Steel,On?Ink:Pearl,19);
        X+=W+7;
    }
    Inset(124,278,603,598);
    for (int32 I=0;I<PageSize;++I)
    {
        const int32 Pick=U.BookPage*PageSize+I;
        if (!U.Matches.IsValidIndex(Pick)) break;
        const auto Id=U.Matches[Pick];
        const auto& K=*G.Keyword(Id);
        const float Y=288+I*64;
        const bool On=Id==U.BookEntry;
        const bool Over=Hit("entry",Pick,135,Y,581,60);
        const uint32 Hue=FParse::HexNumber(*K.Tint);
        Box(135,Y,581,60,On?Steel:Over?Slate:Deck,6);
        if (On || Over) Box(135,Y+6,6,48,Hue,3);
        Icon(K.Icon,151,Y+6,48);
        Text(K.Korean,212,Y,174,60,21,On?Hue:Pearl,ETypeFace::Bold,-1);
        Text(K.English,393,Y,308,60,18,On?Pearl:Muted,ETypeFace::Body,1);
    }
    if (!Total)
    {
        Text(TEXT("검색 결과가 없습니다"),146,495,560,58,26,Pearl);
        Btn("clearquery",0,TEXT("전체 목록 보기"),265,579,320,66,Mint,Ink);
    }
    Btn(U.BookPage>0?FName("bookpage"):NAME_None,U.BookPage-1,TEXT("<  이전"),124,900,165,69);
    Text(N(Total?U.BookPage+1:0)+TEXT("   /   ")+N((Total+PageSize-1)/PageSize),301,900,249,69,25);
    Btn((U.BookPage+1)*PageSize<Total?FName("bookpage"):NAME_None,U.BookPage+1,TEXT("다음  >"),562,900,165,69);
    Inset(768,278,1028,691);
    const auto* Row=G.Keyword(U.BookEntry);
    if (!Row)
    {
        Text(TEXT("분류를 바꾸거나 한국어 또는 영어 이름을 입력하세요."),810,547,940,92,24,Muted);
        return;
    }
    const auto& K=*Row;
    const uint32 Hue=FParse::HexNumber(*K.Tint);
    Box(790,298,984,124,Deck,10);
    Box(790,298,6,124,Hue,3);
    Icon(K.Icon,815,311,98);
    Text(K.Korean,938,306,492,62,34,Hue,ETypeFace::Bold,-1);
    Text(K.English,938,367,492,42,21,Pearl,ETypeFace::Body,-1);
    Text(Category(K.Category),1450,312,299,42,19,Muted,ETypeFace::Body,1);
    Text(G.KeywordValue(K.Metric),1436,359,313,48,23,Hue,ETypeFace::Body,1);
    Text(K.Summary,805,436,951,55,24,Pearl,ETypeFace::Bold,-1);
    Paragraph(K.Detail,805,496,951,84,20,Muted,2);
    const TCHAR* Labels[]={TEXT("조건"),TEXT("시점"),TEXT("대상"),TEXT("지속"),TEXT("초기화"),TEXT("중첩")};
    const FString* Data[]={&K.Condition,&K.Timing,&K.Target,&K.Duration,&K.Reset,&K.Stacking};
    for (int32 I=0;I<6;++I)
    {
        const float L=790+(I%2)*496,T=589+(I/2)*74;
        Box(L,T,488,68,Deck,7);
        Text(Labels[I],L+14,T,82,68,18,Hue,ETypeFace::Bold,-1);
        Paragraph(*Data[I],L+99,T+2,373,64,18,Pearl,2);
    }
    Text(TEXT("관련 키워드"),795,817,340,48,19,Muted,ETypeFace::Body,-1);
    const auto Neighbors=Ids(K.Related);
    const float Step=990.f/FMath::Max(1,Neighbors.Num());
    for (int32 I=0;I<Neighbors.Num();++I)
    {
        const auto& Other=*G.Keyword(Neighbors[I]);
        Btn("related",I,Other.Korean,791+Step*I,870,Step-10,68,Steel,FParse::HexNumber(*Other.Tint),21);
    }
}

void FTable::FocusTerm(FName Id,float X,float Y,float W,float H)
{
    if (!Hover(X,Y,W,H)) return;
    auto& Tip=U.Hint;
    const double Now=FPlatformTime::Seconds();
    if (Tip.Context!=Id || Tip.Action!="term" || Now-Tip.Last>.11)
    {
        Tip={};
        Tip.Action="term";
        Tip.Context=Id;
        Tip.Started=Now;
    }
    Tip.Last=Now;
    if (Now-Tip.Started>=.18) U.Inspected=Id;
}

void FTable::CardGuide(const FJokerCardInstance& J)
{
    const auto& Main=G.Joker(J.Abilities[0].JokerId);
    const int32 Slot=G.ActiveBag.IndexOfByPredicate([&](const auto& C){return C.InstanceUid==J.InstanceUid;});
    TArray<FName> Terms;
    for (const auto& A:J.Abilities)
        for (FName Id:G.TermsFor(A.JokerId)) Terms.AddUnique(Id);
    if (U.InspectedCard!=J.InstanceUid || !Terms.Contains(U.Inspected))
    {
        U.InspectedCard=J.InstanceUid;
        U.Inspected=Terms.IsEmpty()?NAME_None:Terms[0];
        U.Hint={};
    }
    Panel(90,131,1740,736);
    Text(U.bStash?TEXT("창고 카트리지"):TEXT("장착 카트리지"),142,152,289,65,26,Mint,ETypeFace::Bold,-1);
    Text(TEXT("밑줄이나 키워드에 마우스를 올려 규칙을 확인하세요."),445,152,790,65,19,Muted,ETypeFace::Body,-1);
    Btn("keywords",0,TEXT("도감  K"),1375,155,190,56,Steel,Mint);
    Btn("close",0,TEXT("닫기  ESC"),1580,155,195,56);
    Inset(135,235,305,464);
    Icon(*Main.TextureName,164,284,247);
    Text(Main.DisplayName,146,532,283,58,25,Pearl,ETypeFace::Bold);
    Text(Main.Rarity+TEXT("   ·   ")+N(J.Abilities.Num())+TEXT("회로"),149,593,277,41,19,AlloyFor(Main.Tier()));
    Text(J.bIsCursed?TEXT("저주  ·  정산마다 -$1"):J.IsFused()?TEXT("융합 카트리지"):TEXT("카트리지"),150,640,275,42,18,J.bIsCursed?Violet:Muted);
    const float Step=FMath::Min(232.f,468.f/J.Abilities.Num());
    for (int32 I=0;I<J.Abilities.Num();++I)
    {
        const auto& A=J.Abilities[I];
        const float Y=235+(468-Step*J.Abilities.Num())*.5f+Step*I;
        const float Pad=(Step-156.f)*.25f;
        Inset(456,Y,783,Step-5);
        Text(G.Joker(A.JokerId).DisplayName+TEXT("  Lv.")+N(A.Level),475,Y+3+Pad,303,40,22,Pearl,ETypeFace::Bold,-1);
        Text(G.CircuitPreview(A,Slot),782,Y+3+Pad,438,40,18,Mint,ETypeFace::Body,1);
        Paragraph(AbilityText(A),475,Y+44+2*Pad,745,60,19,Pearl,2,-1,A.JokerId);
        const auto Keys=G.TermsFor(A.JokerId);
        const float ChipWidth=FMath::Min(211.f,750.f/FMath::Max(1,Keys.Num()));
        for (int32 K=0;K<Keys.Num();++K)
        {
            const auto& Term=*G.Keyword(Keys[K]);
            const float X=475+K*ChipWidth,T=Y+106+3*Pad;
            FocusTerm(Keys[K],X,T,ChipWidth-7,39);
            const uint32 C=FParse::HexNumber(*Term.Tint);
            Box(X,T,ChipWidth-7,39,Keys[K]==U.Inspected?Steel:Deck,6);
            Icon(Term.Icon,X+4,T+3,33);
            Text(Term.Korean,X+43,T,ChipWidth-56,39,18,C,ETypeFace::Bold);
        }
    }
    Inset(1255,235,520,464);
    if (const auto* K=G.Keyword(U.Inspected))
    {
        const uint32 C=FParse::HexNumber(*K->Tint);
        Icon(K->Icon,1279,256,85);
        Text(K->Korean,1383,257,365,45,26,C,ETypeFace::Bold,-1);
        Text(K->English,1383,303,365,36,18,Muted,ETypeFace::Body,-1);
        Paragraph(K->Summary,1280,359,467,80,21,Pearl,2);
        Paragraph(K->Detail,1280,450,467,128,19,Muted,4);
        Box(1280,590,467,2,Steel);
        Text(TEXT("발동  ·  ")+K->Timing,1280,601,467,39,18,C,ETypeFace::Body,-1);
        Text(TEXT("초기화  ·  ")+K->Reset,1280,643,467,39,18,Pearl,ETypeFace::Body,-1);
    }
    Box(138,715,1635,2,Edge);
}

void FTable::Summaries(const TArray<FName>& Terms,float X,float Y,float W)
{
    Panel(X,Y,W,62+Terms.Num()*91,Well,Edge,12);
    Text(TEXT("관련 키워드"),X+22,Y+8,240,41,19,Muted,ETypeFace::Bold,-1);
    if (U.Modal.IsNone()) Text(TEXT("도감  K"),X+W-174,Y+8,150,41,18,Mint,ETypeFace::Body,1);
    for (int32 I=0;I<Terms.Num();++I)
    {
        const auto& K=*G.Keyword(Terms[I]);
        const float T=Y+51+91*I;
        const uint32 Hue=FParse::HexNumber(*K.Tint);
        Box(X+10,T,W-20,87,Deck,7);
        Icon(K.Icon,X+20,T+15,54);
        Text(K.Korean,X+90,T+2,W-260,36,19,Hue,ETypeFace::Bold,-1);
        Text(G.KeywordValue(K.Metric),X+W-218,T+2,193,36,18,Pearl,ETypeFace::Body,1);
        if (W<600) Paragraph(K.Summary,X+90,T+32,W-108,55,18,Pearl,2);
        else Text(K.Summary,X+90,T+39,W-112,40,18,Pearl,ETypeFace::Body,-1);
    }
}

void FTable::PartTip()
{
    if (U.Modal=="card" || U.Modal=="keywords") return;
    auto& Tip=U.Hint;
    if (U.Drag.Active() || U.GlideProgress()<1.f || G.bOverloading || U.bSwapping)
    {
        Tip={};
        return;
    }
    // A painted preview has no Slate hit target; keep it open when crossing
    // a different hotspot underneath. A click still reaches that control.
    const bool OverPanel=U.Hint.bVisible && U.Hint.Modal==U.Modal && U.Hint.bStash==U.bStash &&
        U.Hint.Bounds.ContainsPoint(U.Mouse) && !U.Hint.Anchor.ContainsPoint(U.Mouse);
    if (OverPanel) HintContext=NAME_None;
    const FSlatroHit* Hot=OverPanel?nullptr:U.Hits.FindByPredicate([this](const FSlatroHit& H)
    {
        return (H.Action=="card" || (H.Action=="buy" && H.Index<5)) && H.Rect.ContainsPoint(U.Mouse);
    });
    const auto& List=U.bStash?G.StorageStash:G.ActiveBag;
    const double Now=FPlatformTime::Seconds();
    const bool SameLayer=Tip.Modal==U.Modal && Tip.bStash==U.bStash;
    if (Hot || !HintContext.IsNone())
    {
        const FName Action=Hot?Hot->Action:FName("area");
        const int32 Index=Hot?Hot->Index:INDEX_NONE;
        const FSlateRect Anchor=Hot?Hot->Rect:HintAnchor;
        FGuid Card;
        FName Context=HintContext;
        if (Action=="card")
        {
            if (!List.IsValidIndex(Index) || List[Index].Abilities.IsEmpty() ||
                (U.Modal=="station" && G.IsChoice(U.StationId) && U.Selected==List[Index].InstanceUid))
            { Tip={}; return; }
            Card=List[Index].InstanceUid;
            Context=List[Index].Abilities[0].JokerId;
        }
        if (Action=="buy")
        {
            if (!G.Offers.IsValidIndex(Index) || G.Sold(Index)) { Tip={}; return; }
            Context=G.Offers[Index];
        }
        if (!SameLayer || Tip.Action!=Action || Tip.Index!=Index || Tip.Context!=Context ||
            Tip.Card!=Card || Tip.Anchor.Left!=Anchor.Left || Tip.Anchor.Top!=Anchor.Top)
        {
            Tip={};
            Tip.Action=Action;
            Tip.Index=Index;
            Tip.Card=Card;
            Tip.Context=Context;
            Tip.Modal=U.Modal;
            Tip.bStash=U.bStash;
            Tip.Anchor=Anchor;
            Tip.Started=Now;
        }
        Tip.Last=Now;
        if (Now-Tip.Started<.18) return;
        Tip.bVisible=true;
    }
    else if (!Tip.bVisible || !SameLayer) { Tip={}; return; }
    else if (Tip.Bounds.ContainsPoint(U.Mouse)) Tip.Last=Now;
    else if (Now-Tip.Last>.1) { Tip={}; return; }

    const int32 I=Tip.Index;
    const bool Shop=Tip.Action=="buy", Card=Tip.Action=="card";
    if ((Card && (!List.IsValidIndex(I) || List[I].InstanceUid!=Tip.Card)) ||
        (Shop && (!G.Offers.IsValidIndex(I) || G.Offers[I]!=Tip.Context || G.Sold(I))))
    { Tip={}; return; }
    const auto& Anchor=Tip.Anchor;
    const float Ease=U.bReducedMotion?0.f:FMath::Clamp(float(.26-(Now-Tip.Started))*88.f,0.f,7.f)+float(Now-Tip.Last)*42;
    TArray<FName> Keys=G.TermsFor(Tip.Context);
    if (Keys.IsEmpty()) { Tip={}; return; }
    if (Card)
        for (const auto& A:List[I].Abilities)
            for (FName Id:G.TermsFor(A.JokerId)) Keys.AddUnique(Id);
    // The full, per-circuit list is always accessible in the selected card.
    if (Keys.Num()>5) Keys.SetNum(5);
    if (Tip.Context=="boss_overdrive" && U.Modal.IsNone())
    {
        // Leave the existing eleven-step sequence unobscured.
        Tip.Bounds=FSlateRect(48,481,698,543+Keys.Num()*91);
        Summaries(Keys,48,481,650);
        return;
    }
    if (U.Modal.IsNone() && (Tip.Context=="hud_power" || Tip.Context=="hud_goal" || Tip.Context=="hud_run"))
    {
        // The original exact-score popover occupies the center of the cabinet.
        const float Top=Tip.Context=="hud_power"?560.f-Ease:285.f+Ease;
        Tip.Bounds=FSlateRect(60,Top,532,Top+62+Keys.Num()*91);
        Summaries(Keys,60,Top,472);
        return;
    }
    const float Side=665, W=695;
    const bool Cursed=Card && List[I].bIsCursed;
    const int Count=Card?List[I].Abilities.Num():Shop?1:0;
    const float H=Count?62+Count*146+(Cursed?46:0):0;
    const float Width=Side+(Count?W+10:0);
    const float Height=FMath::Max(H,62.f+91*Keys.Num());
    const float X=FMath::Clamp(float(Anchor.GetCenter().X)-Width*.5f,55.f,1865.f-Width);
    const bool Above=Anchor.Bottom+Height+22>1022 && Anchor.Top>Height+56;
    const float Y=FMath::Clamp(Above?Anchor.Top-Height-8-Ease:Anchor.Bottom+8+Ease,45.f,1024.f-Height);
    Tip.Bounds=FSlateRect(X,Y-9,X+Width,Y+Height+9);
    Summaries(Keys,X+Width-Side,Y,Side);
    if (!Count) return;

    FJokerAbilityInstance Offer;
    FString Location;
    if (Shop)
    {
        Offer.JokerId=Tip.Context;
        Offer.Level=1;
        Offer.StoredMult=G.Joker(Offer.JokerId).InitialStoredMult;
        for (const auto& J:G.ActiveBag)
        {
            if (J.bIsCursed || J.Abilities.Num()!=1 || J.Abilities[0].JokerId!=Offer.JokerId) continue;
            Offer=J.Abilities[0];
            Offer.Level=FMath::Min(10,Offer.Level+1);
            break;
        }
        Location=Offer.Level>1?TEXT("구매 시 카트리지 강화"):TEXT("상점 카트리지");
    }
    else Location=U.bStash?TEXT("보관 카트리지"):TEXT("장착 카트리지");

    const uint32 Accent=Cursed?Violet:Shop?Gold:U.bStash?Blue:Mint;
    Panel(X,Y,W,H,Well,Accent,12);
    Box(X+7,Y+7,W-14,45,Deck,6);
    Text(Location,X+22,Y+7,325,45,18,Accent,ETypeFace::Body,-1);
    const FString Note=Shop?Dollars(G.OfferPrice(I)):U.bStash?FString(TEXT("장착 시 발동")):
        Count>1?FString(TEXT("클릭  ·  융합 회로별 상세")):FString(TEXT("클릭  ·  상세 보기"));
    Text(Note,X+351,Y+7,W-373,45,17,Pearl,ETypeFace::Body,1);
    for (int k=0;k<Count;++k)
    {
        const auto& A=Shop?Offer:List[I].Abilities[k];
        const auto& D=G.Joker(A.JokerId);
        const float Top=Y+55+k*146;
        if (k>0) Box(X+17,Top,W-34,2,Steel);
        Icon(*D.TextureName,X+17,Top+26,82);
        Text(D.DisplayName+TEXT("  Lv.")+N(A.Level),X+112,Top+4,W-216,41,23,Pearl,ETypeFace::Bold,-1);
        Text(D.Rarity,X+W-92,Top+4,68,41,18,AlloyFor(D.Tier()),ETypeFace::Body,1);
        const auto Preview=G.CircuitPreview(A,Card && !U.bStash?I:INDEX_NONE);
        Paragraph(AbilityText(A),X+112,Top+44,W-134,Preview.IsEmpty()?88:62,20,Pearl,2,-1,A.JokerId);
        Text(Preview,X+112,Top+105,W-134,37,18,Mint,ETypeFace::Body,-1);
    }
    if (Cursed) Text(TEXT("저주 카트리지  ·  장착 시 정산마다 -$1  ·  판매 불가"),X+16,Y+H-54,W-32,44,17,Violet);
}
