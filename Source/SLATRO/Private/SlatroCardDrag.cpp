#include "SlatroHUDWidget.h"
#include "SlatroAudioFXSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"

using ETray=ESlatroCardContainer;

bool FSlatroCardDrag::FStamp::Matches(const FJokerCardInstance& Item) const
{
    if (Id!=Item.InstanceUid || Upgrades!=Item.UpgradeCount || Cursed!=Item.bIsCursed ||
        Abilities.Num()!=Item.Abilities.Num()) return false;
    for (int32 I=0;I<Abilities.Num();++I)
    {
        const auto& A=Abilities[I];
        const auto& B=Item.Abilities[I];
        if (A.JokerId!=B.JokerId || A.Level!=B.Level || A.StoredMult!=B.StoredMult || A.Learned!=B.Learned)
            return false;
    }
    return true;
}

bool USlatroHUDWidget::CanDragCard() const
{
    return Game && !Game->bAtMenu && !Game->Busy() && Game->CanManage() && !bQuitAfterWrite &&
        !bSwapping && !bSettings && Modal.IsNone();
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
        const FSlatroBayLayout Layout{Game->CardCapacity(TrayContainer())};
        if (Game->CardAt({TrayContainer(),Layout.At(FMath::Clamp(Page,0,Layout.Pages()-1),Mouse)}))
            return NativeOnMouseButtonDown(Geo,Event);
    }
    return Super::NativeOnMouseButtonDoubleClick(Geo,Event);
}

void USlatroHUDWidget::BeginCardPress(int32 Order,const FGeometry& Geo,const FPointerEvent& Event)
{
    Hint={};
    Glide={};
    Drag.Session=FGuid::NewGuid();
    Drag.From={TrayContainer(),Game->CardSlot(TrayContainer(),Order)};
    Drag.Card=Game->CardAt(Drag.From)->InstanceUid;
    Drag.Target=Drag.From;
    Drag.User=Event.GetUserIndex();
    Drag.Pointer=Event.GetPointerIndex();
    Drag.Phase=Game->Phase;
    Drag.Capacity=Game->MaxBagSlots;
    Drag.StartPage=Drag.From.Index/FSlatroBayLayout::PerPage;
    Page=Drag.StartPage;
    Drag.Size=Geo.GetLocalSize();
    Drag.Scale=Geo.GetAccumulatedLayoutTransform().GetScale();
    Drag.Press=FVector2f(Geo.AbsoluteToLocal(Event.GetScreenSpacePosition()));
    const FSlatroBayLayout Layout{Game->CardCapacity(TrayContainer())};
    Drag.Grab=Mouse-Layout.Socket(Drag.From.Index).GetTopLeft2f();
    Drag.Width=Layout.Pitch()-14.f;
    Drag.Slots=Game->BaySlots;
    Drag.StoredSlots=Game->StashSlots;
    Drag.StashCapacity=Game->MaxStashSlots;
    Drag.EquippedCount=Game->ActiveBag.Num();
    for (const auto* List:{&Game->ActiveBag,&Game->StorageStash})
        for (const auto& C:*List) Drag.Order.Add({C.InstanceUid,C.UpgradeCount,C.bIsCursed,C.Abilities});
}

bool USlatroHUDWidget::DragValid(const FGeometry& Geo) const
{
    if (!Drag.Active() || !CanDragCard() || Drag.Phase!=Game->Phase || Game->MaxBagSlots!=Drag.Capacity ||
        Game->MaxStashSlots!=Drag.StashCapacity || Drag.Target.Container!=TrayContainer() ||
        Drag.Size!=FVector2f(Geo.GetLocalSize()) || Drag.Scale!=Geo.GetAccumulatedLayoutTransform().GetScale() ||
        Game->BaySlots!=Drag.Slots || Game->StashSlots!=Drag.StoredSlots || Game->ActiveBag.Num()!=Drag.EquippedCount ||
        Drag.EquippedCount+Game->StorageStash.Num()!=Drag.Order.Num()) return false;
    int32 I=0;
    for (const auto* List:{&Game->ActiveBag,&Game->StorageStash})
        for (const auto& C:*List) if (!Drag.Order[I++].Matches(C)) return false;
    return true;
}

void USlatroHUDWidget::TrackCard(const FGeometry& Geo,const FPointerEvent& Event)
{
    if (!DragValid(Geo)) { CancelCardPress(); return; }
    MoveMouse(Geo,Event);
    const FVector2f Local=Geo.AbsoluteToLocal(Event.GetScreenSpacePosition());
    if (!Drag.bMoving && (Local-Drag.Press).SizeSquared()<FMath::Square(FSlatroCardDrag::Distance)) return;
    Drag.bMoving=true;
    const FSlatroBayLayout Layout{Game->CardCapacity(TrayContainer())};
    Drag.Target.Index=Layout.At(Page,Mouse);
    const double Now=FPlatformTime::Seconds();
    const bool OverPage=Layout.Pages()>1 && FSlateRect(1460,205,1500,255).ContainsPoint(Mouse);
    if (!OverPage) { Drag.PageHover=-1; Drag.bPageLatched=false; }
    else if (Drag.PageHover<0 && !Drag.bPageLatched) Drag.PageHover=Now;

    // All sockets, their gaps and the page control are one continuous region.
    // Convert the buffer from Slate units to cabinet coordinates at this DPI.
    const float Pad=FSlatroCardDrag::Buffer/FMath::Max(.001f,CabinetScale(Drag.Size));
    const bool Inside=FSlateRect(786-Pad,159-Pad,1500+Pad,305+Pad).ContainsPoint(Mouse);
    const bool OverBag=FSlateRect(558,161,762,233).ContainsPoint(Mouse);
    const bool OverStash=FSlateRect(558,246,762,296).ContainsPoint(Mouse);
    const bool AutoOpen=!bStash && !Drag.bOpenedStash && !OverBag && !Inside;
    const bool Change=AutoOpen || (bStash?OverBag:OverStash);
    if (!Change) Drag.SwitchAt=-1;
    else if (Drag.SwitchAt<0) Drag.SwitchAt=Now+FSlatroCardDrag::TabDelay;
}

void USlatroHUDWidget::AdvanceDrag(double Now)
{
    if (!Drag.bMoving) return;
    if (Drag.SwitchAt>=0 && Now>=Drag.SwitchAt)
    {
        // Both pages share this HUD and its captured pointer. Act("stash")
        // would cancel that capture and reset the session.
        bStash=!bStash;
        if (bStash) Drag.bOpenedStash=true;
        Page=Drag.From.Container==TrayContainer()?Drag.StartPage:0;
        Drag.Target={TrayContainer(),INDEX_NONE};
        Drag.SwitchAt=Drag.PageHover=-1;
        Drag.bPageLatched=false;
    }
    else if (Drag.PageHover>=0 && Now-Drag.PageHover>=FSlatroCardDrag::PageDelay)
    {
        Page=(Page+1)%FSlatroBayLayout{Game->CardCapacity(TrayContainer())}.Pages();
        Drag.PageHover=-1;
        Drag.bPageLatched=true;
        Drag.Target.Index=INDEX_NONE;
    }
}

void USlatroHUDWidget::CancelCardPress(bool bReturn)
{
    if (!Drag.Active()) return;
    const int32 User=Drag.User;
    const uint32 Pointer=Drag.Pointer;
    bStash=Drag.From.Container==ETray::Stash;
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
    const FSlatroBayLayout Layout{Game->CardCapacity(TrayContainer())};
    const int32 SocketIndex=Layout.At(Page,Mouse);
    if (!Press.bMoving)
    {
        if (SocketIndex==Press.From.Index) Act("card",Game->CardOrder(Press.From));
    }
    else
    {
        const auto* Other=Game->CardAt(Press.Target);
        const FGuid OtherId=Other?Other->InstanceUid:FGuid{};
        const bool Moved=SocketIndex==Press.Target.Index && Game->MoveCard(Press.Card,Press.From,Press.Target);
        const bool Cross=Moved && Press.From.Container!=Press.Target.Container;
        const FVector2f Start=Mouse-Press.Grab;
        if (!Moved)
        {
            bStash=Press.From.Container==ETray::Stash;
            Page=Press.StartPage;
        }
        else if (Cross || bStash)
        {
            // After a transfer stay on the page containing the changed storage socket.
            bStash=true;
            Page=(Press.From.Container==ETray::Stash?Press.From.Index:Press.Target.Index)/FSlatroBayLayout::PerPage;
            FX->Play(ESlatroSfx::Nudge,.32f);
        }
        else SeatCartridge(Press.Card);
        Glide={Press.Card,Moved?OtherId:FGuid{},Start,
            Cross?Start:Layout.Socket(FMath::Max(0,SocketIndex)).GetTopLeft2f(),Clock,
            Press.From,Moved?Press.Target:Press.From};
    }
    return FReply::Handled().ReleaseMouseCapture();
}

void USlatroHUDWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    if (Drag.Active()) { bStash=Drag.From.Container==ETray::Stash; Page=Drag.StartPage; }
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
    if (KeywordSearch) { KeywordSearch->RemoveFromParent(); KeywordSearch=nullptr; }
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
    CancelCardPress();
    Glide={};
    Super::NativeDestruct();
}
