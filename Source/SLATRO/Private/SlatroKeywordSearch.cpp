#include "SlatroHUDWidget.h"
#include "SlatroKeywords.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBox.h"
#include "Framework/Application/SlateApplication.h"

TSharedRef<SWidget> USlatroKeywordSearch::RebuildWidget()
{
    return SNew(SBox)
        .Visibility(EVisibility::SelfHitTestInvisible)
        .VAlign(VAlign_Center)
        [
            SAssignNew(Field,SEditableText)
            .Font_Lambda([this](){
                return Host->InterfaceStyle(22.f*USlatroHUDWidget::CabinetScale(Host->GetCachedGeometry().GetLocalSize()));
            })
            .ColorAndOpacity(FLinearColor(.94f,.91f,.77f))
            .HintText(FText::FromString(TEXT("한글 · English 검색")))
            .AllowContextMenu(false)
            .OnTextChanged_Lambda([this](const FText& T)
            {
                if (Host && Host->Modal=="keywords") Host->FilterBook(T.ToString(),Host->Filter);
            })
            .OnKeyDownHandler_Lambda([this](const FGeometry&,const FKeyEvent& E)
            {
                if (E.GetKey()!=EKeys::Escape) return FReply::Unhandled();
                Host->CloseBook();
                return FReply::Handled();
            })
        ];
}

void USlatroKeywordSearch::ReleaseSlateResources(bool bChildren)
{
    Super::ReleaseSlateResources(bChildren);
    Field.Reset();
}

void USlatroHUDWidget::UpdateSearchGeometry(FVector2f Size)
{
    if (!KeywordSearch || KeywordSearch->LastSize==Size) return;
    KeywordSearch->LastSize=Size;
    const float Scale=CabinetScale(Size);
    const FVector2f Origin=(Size-FVector2f(1920,1080)*Scale)*.5f;
    KeywordSearch->SetPositionInViewport(FVector2D(Origin+FVector2f(155,198)*Scale),false);
    KeywordSearch->SetDesiredSizeInViewport(FVector2D(505,51)*Scale);
}

void USlatroHUDWidget::FilterBook(const FString& Text,int32 Category,FName Jump)
{
    Query=Text;
    Filter=Category;
    Matches=Game->SearchTerms(Query,Filter);
    const int32 Pick=FMath::Max(0,Matches.IndexOfByKey(Jump));
    BookEntry=Matches.IsValidIndex(Pick)?Matches[Pick]:NAME_None;
    BookPage=Pick/SlatroKeywords::PageSize;
}

void USlatroHUDWidget::CloseBook()
{
    if (KeywordSearch) KeywordSearch->SetVisibility(ESlateVisibility::Collapsed);
    Modal=BookReturn;
    BookReturn=NAME_None;
    Hint={};
    Hits.Reset();
    SetKeyboardFocus();
}

void USlatroHUDWidget::BookAction(FName Action,int32 Index)
{
    using namespace SlatroKeywords;
    if (Action=="keywords")
    {
        if (Game->bAtMenu || bSettings || bSwapping || Drag.Active() ||
            (!Modal.IsNone() && Modal!="card" && Modal!="help") ||
            Game->Phase==ESlatroGamePhase::Spinning || Game->Phase==ESlatroGamePhase::Scoring) return;
        const auto Terms=Hint.bVisible?Game->TermsFor(Hint.Context):TArray<FName>{};
        const FName Focus=Modal=="card"?Inspected:Terms.IsEmpty()?NAME_None:Terms[0];
        BookReturn=Modal;
        Modal="keywords";
        Hint={};
        Hits.Reset();
        if (!KeywordSearch)
        {
            KeywordSearch=CreateWidget<USlatroKeywordSearch>(GetOwningPlayer());
            KeywordSearch->Host=this;
            KeywordSearch->AddToViewport(30);
        }
        KeywordSearch->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        UpdateSearchGeometry(GetCachedGeometry().GetLocalSize());
        if (KeywordSearch->Field) KeywordSearch->Field->SetText(FText::GetEmpty());
        FilterBook(TEXT(""),0,Focus);
    }
    else if (Action=="close") CloseBook();
    else if (Action=="filter" && Index>=0 && Index<=Categories) FilterBook(Query,Index);
    else if (Action=="entry" && Matches.IsValidIndex(Index)) BookEntry=Matches[Index];
    else if (Action=="bookpage" && Matches.IsValidIndex(Index*PageSize))
    {
        BookPage=Index;
        BookEntry=Matches[BookPage*PageSize];
    }
    else if (Action=="related" || Action=="clearquery")
    {
        const auto* K=Game->Keyword(BookEntry);
        const auto Related=K?Ids(K->Related):TArray<FName>{};
        const FName Jump=Action=="related" && Related.IsValidIndex(Index)?Related[Index]:NAME_None;
        if (KeywordSearch && KeywordSearch->Field) KeywordSearch->Field->SetText(FText::GetEmpty());
        FilterBook(TEXT(""),0,Jump);
    }
}
