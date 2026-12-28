#include "SlatroHUDWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"

bool USlatroHUDWidget::CanDragCard() const
{
    return Game && !Game->bAtMenu && !Game->Busy() && Game->CanManage() && !bQuitAfterWrite &&
        !bStash && !bSwapping && !bSettings && Modal.IsNone();
}

float USlatroHUDWidget::GlideProgress() const
{
    if (bReducedMotion || Glide.Time<0 || !CanDragCard()) return 1.f;
    return FMath::SmoothStep(0.f,.16f,Clock-Glide.Time);
}

FReply USlatroHUDWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geo,const FPointerEvent& Event)
{
    // Windows can report a quick second grab as a double click instead of down.
    if (CanDragCard() && !Drag.Active() && Event.GetEffectingButton()==EKeys::LeftMouseButton)
    {
        MoveMouse(Geo,Event);
        const FSlatroBayLayout Layout{Game->MaxBagSlots};
        if (Game->BayOrder(Layout.At(FMath::Clamp(Page,0,Layout.Pages()-1),Mouse))!=INDEX_NONE)
            return NativeOnMouseButtonDown(Geo,Event);
    }
    return Super::NativeOnMouseButtonDoubleClick(Geo,Event);
}

void USlatroHUDWidget::BeginCardPress(int32 Order,const FGeometry& Geo,const FPointerEvent& Event)
{
    Glide={};
    Drag.Session=FGuid::NewGuid();
    Drag.Card=Game->ActiveBag[Order].InstanceUid;
    Drag.From={ESlatroCardContainer::Equipped,Game->BaySlot(Order)};
    Drag.Target=Drag.From;
    Drag.User=Event.GetUserIndex();
    Drag.Pointer=Event.GetPointerIndex();
    Drag.Phase=Game->Phase;
    Drag.Capacity=Game->MaxBagSlots;
    Drag.StartPage=Drag.From.Index/FSlatroBayLayout::PerPage;
    Page=Drag.StartPage;
    Drag.Size=Geo.GetLocalSize();
    Drag.Scale=Geo.GetAccumulatedLayoutTransform().GetScale();
    Drag.Press=FVector2f(Event.GetScreenSpacePosition());
    Drag.Grab=Mouse-FVector2f(FSlatroBayLayout{Drag.Capacity}.Socket(Drag.From.Index).GetTopLeft());
    Drag.Slots=Game->BaySlots;
    for (const auto& C:Game->ActiveBag) Drag.Order.Add(C.InstanceUid);
}

bool USlatroHUDWidget::DragValid(const FGeometry& Geo) const
{
    if (!Drag.Active() || !CanDragCard() || Drag.Phase!=Game->Phase || Game->MaxBagSlots!=Drag.Capacity ||
        Drag.Size!=FVector2f(Geo.GetLocalSize()) || Drag.Scale!=Geo.GetAccumulatedLayoutTransform().GetScale() ||
        Game->BaySlots!=Drag.Slots || Game->ActiveBag.Num()!=Drag.Order.Num()) return false;
    for (int32 I=0;I<Drag.Order.Num();++I)
        if (Drag.Order[I]!=Game->ActiveBag[I].InstanceUid) return false;
    return true;
}

void USlatroHUDWidget::TrackCard(const FGeometry& Geo,const FPointerEvent& Event)
{
    if (!DragValid(Geo)) { CancelCardPress(); return; }
    MoveMouse(Geo,Event);
    const float Travel=(FVector2f(Event.GetScreenSpacePosition())-Drag.Press).SizeSquared();
    if (!Drag.bMoving && Travel<FSlateApplication::Get().GetDragTriggerDistanceSquared()) return;
    Drag.bMoving=true;
    Drag.Target.Index=FSlatroBayLayout{Drag.Capacity}.At(Page,Mouse);
    const bool OverPage=Hits.ContainsByPredicate([this](const FSlatroHit& H)
        {return H.Action=="page" && H.Rect.ContainsPoint(Mouse);});
    if (!OverPage) Drag.PageHover=-1;
    else if (Drag.PageHover<0) Drag.PageHover=Clock;
}

void USlatroHUDWidget::CancelCardPress(bool bReturn)
{
    if (!Drag.Active()) return;
    const int32 User=Drag.User;
    const uint32 Pointer=Drag.Pointer;
    Page=Drag.StartPage;
    if (bReturn && Drag.bMoving) Glide={Drag.Card,{},Mouse-Drag.Grab,{},Clock};
    Drag={}; // Capture loss can synchronously call back here.
    if (FSlateApplication::IsInitialized())
    {
        const auto Owner=FSlateApplication::Get().GetUser(User);
        if (Owner && Owner->DoesWidgetHaveCapture(GetCachedWidget(),Pointer)) Owner->ReleaseCapture(Pointer);
    }
}

FReply USlatroHUDWidget::NativeOnMouseButtonUp(const FGeometry& Geo,const FPointerEvent& Event)
{
    if (!Drag.Active()) return Super::NativeOnMouseButtonUp(Geo,Event);
    if (!Drag.Owns(Event) || Event.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Handled();
    const FGuid Session=Drag.Session;
    TrackCard(Geo,Event);
    if (Session!=Drag.Session) return FReply::Handled();
    const auto Press=MoveTemp(Drag);
    Drag={};
    const FSlatroBayLayout Layout{Press.Capacity};
    const int32 SocketIndex=Layout.At(Page,Mouse);
    if (!Press.bMoving)
    {
        if (SocketIndex==Press.From.Index) Act("card",Game->BayOrder(SocketIndex));
    }
    else
    {
        const int32 Other=Game->BayOrder(SocketIndex);
        const FGuid OtherId=Other==INDEX_NONE?FGuid{}:Game->ActiveBag[Other].InstanceUid;
        const bool Moved=SocketIndex==Press.Target.Index && Game->MoveCard(Press.Card,Press.From,Press.Target);
        if (Moved) SeatCartridge(Press.Card);
        else Page=Press.StartPage;
        Glide={Press.Card,Moved?OtherId:FGuid{},Mouse-Press.Grab,
            FVector2f(Layout.Socket(FMath::Max(0,SocketIndex)).GetTopLeft()),Clock};
    }
    return FReply::Handled().ReleaseMouseCapture();
}

void USlatroHUDWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    if (Drag.Active()) Page=Drag.StartPage;
    Drag={};
    Super::NativeOnMouseCaptureLost(Event);
}

void USlatroHUDWidget::NativeOnFocusLost(const FFocusEvent& Event)
{
    CancelCardPress();
    Super::NativeOnFocusLost(Event);
}

void USlatroHUDWidget::ApplicationActive(bool bActive)
{
    if (!bActive) CancelCardPress();
}

void USlatroHUDWidget::NativeDestruct()
{
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
    CancelCardPress();
    Glide={};
    Super::NativeDestruct();
}
