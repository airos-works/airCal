// Touch versions of airCal's dialog windows: in air/OS Mobile the editors,
// sign-in sheets and pickers keep their desktop controls, made finger-sized,
// with pop-up menus opened as Mobile Kit action sheets.
#include "EventEditor.h"

#include "App.h"
#include "MainWindow.h"

#include <Button.h>
#include <CheckBox.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MobileKit.h>
#include <SpaceLayoutItem.h>
#include <TextControl.h>
#include <TextView.h>

#include <cmath>
#include <Window.h>

#include <String.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>

namespace mk = BMobileKit;

namespace DialogKit {

namespace {

const uint32 kMsgMenuSheetChoice = 'mnsc';


void
ForEachView(BView* view, const std::function<void(BView*)>& visit)
{
	if (view == NULL)
		return;
	visit(view);
	for (int32 i = 0; i < view->CountChildren(); i++)
		ForEachView(view->ChildAt(i), visit);
}


void
ForEachView(BWindow* window, const std::function<void(BView*)>& visit)
{
	for (int32 i = 0; i < window->CountChildren(); i++)
		ForEachView(window->ChildAt(i), visit);
}


BMenuField*
FieldOfMenu(BWindow* window, BMenu* menu)
{
	BMenuField* found = NULL;
	ForEachView(window, [&](BView* view) {
		auto* field = dynamic_cast<BMenuField*>(view);
		if (found == NULL && field != NULL && field->Menu() == menu)
			found = field;
	});
	return found;
}


// A tap on a menu field opens its choices as an action sheet instead of the
// small desktop pop-up menu (a common filter of the window: it sees the
// press before the field or its menu bar does).
class MenuFieldTap : public BMessageFilter {
public:
	MenuFieldTap() : BMessageFilter(B_MOUSE_DOWN) {}

	filter_result Filter(BMessage*, BHandler** target) override
	{
		if (!MobileEditor() || target == NULL)
			return B_DISPATCH_MESSAGE;
		BView* view = dynamic_cast<BView*>(*target);
		BMenuField* field = NULL;
		for (int depth = 0; view != NULL && depth < 3 && field == NULL; depth++) {
			field = dynamic_cast<BMenuField*>(view);
			view = view->Parent();
		}
		if (field == NULL || !field->IsEnabled())
			return B_DISPATCH_MESSAGE;
		const char* title = field->Label();
		OpenMenuSheet(field->Window(), field->Menu(),
			title != NULL && title[0] != '\0' ? title : NULL);
		return B_SKIP_MESSAGE;
	}
};


// The window side of a menu sheet: invokes the chosen item as if it had been
// picked from the menu (it is marked, and its message goes to its target).
class MenuSheetChoice : public BMessageFilter {
public:
	MenuSheetChoice() : BMessageFilter(kMsgMenuSheetChoice) {}

	filter_result Filter(BMessage* message, BHandler**) override
	{
		BMenu* menu = NULL;
		BWindow* window = dynamic_cast<BWindow*>(Looper());
		if (window == NULL || message->FindPointer("menu", (void**)&menu) != B_OK
			|| FieldOfMenu(window, menu) == NULL)
			return B_SKIP_MESSAGE;
		BMenuItem* item = menu->ItemAt(message->GetInt32("item", -1));
		if (item != NULL && item->IsEnabled()
			&& strcmp(item->Label(), message->GetString("label", "")) == 0) {
			if (menu->IsRadioMode())
				item->SetMarked(true);
			// BMenuItem::Invoke() is protected; BInvoker's is public and virtual.
			static_cast<BInvoker*>(item)->Invoke();
		}
		return B_SKIP_MESSAGE;
	}
};


bool
HasFilter(BList* filters, uint32 what)
{
	for (int32 i = 0; filters != NULL && i < filters->CountItems(); i++) {
		auto* filter = static_cast<BMessageFilter*>(filters->ItemAt(i));
		if (filter->FiltersAnyCommand() == false && filter->Command() == what)
			return true;
	}
	return false;
}

}	// namespace


void
OpenMenuSheet(BWindow* window, BMenu* menu, const char* title)
{
	if (window == NULL || menu == NULL)
		return;
	if (!HasFilter(window->CommonFilterList(), kMsgMenuSheetChoice))
		window->AddCommonFilter(new MenuSheetChoice());
	// Without a label, the menu's name ("alert") says what is chosen.
	BString name(title != NULL ? title : menu->Name() != NULL ? menu->Name() : "");
	name.RemoveLast(":");
	if (name.Length() > 0)
		name.SetByteAt(0, toupper(name.ByteAt(0)));
	auto* sheet = new mk::ActionSheet(window, name.String());
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Label() == NULL || item->Label()[0] == '\0' || !item->IsEnabled()
			|| item->Submenu() != NULL)
			continue;
		BMessage choice(kMsgMenuSheetChoice);
		choice.AddPointer("menu", menu);
		choice.AddInt32("item", i);
		choice.AddString("label", item->Label());
		// The sheet has no check marks: name the current choice.
		BString label(item->Label());
		if (item->IsMarked())
			label.Prepend("✓  ");
		sheet->AddAction(label.String(), choice);
	}
	sheet->Open();
}


void
MobilizeControls(BWindow* window)
{
	if (window == NULL)
		return;
	float target = mk::TargetSize();
	// The kit's way (TouchTarget): a minimum, and a maximum that allows it.
	auto atLeast = [](auto* view, float width, float height) {
		BSize minimum = view->MinSize();
		view->SetExplicitMinSize(BSize(std::max(minimum.width, width),
			std::max(minimum.height, height)));
		BSize maximum = view->MaxSize();
		view->SetExplicitMaxSize(BSize(std::max(maximum.width, width),
			std::max(maximum.height, height)));
	};
	if (!HasFilter(window->CommonFilterList(), B_MOUSE_DOWN))
		window->AddCommonFilter(new MenuFieldTap());
	ForEachView(window, [&](BView* view) {
		if (auto* field = dynamic_cast<BMenuField*>(view)) {
			atLeast(field, 0, target * 0.8f);
			if (field->Label() != NULL && field->Label()[0] != '\0')
				atLeast(field->CreateMenuBarLayoutItem(), 0, target * 0.8f);
		} else if (auto* text = dynamic_cast<BTextControl*>(view)) {
			// Taller, with the line in the middle of the field.
			float natural = text->MinSize().height;
			float height = ceilf(target * 0.8f);
			if (natural < height && text->TextView()->Parent() == text) {
				float left, top, right, bottom;
				text->TextView()->GetInsets(&left, &top, &right, &bottom);
				float pad = floorf((height - natural) / 2);
				text->TextView()->SetInsets(left, top + pad, right, bottom + pad);
			}
			atLeast(text, 0, height);
			if (text->Label() != NULL && text->Label()[0] != '\0')
				atLeast(text->CreateTextViewLayoutItem(), 0, height);
		} else if (auto* button = dynamic_cast<BButton*>(view)) {
			atLeast(button, target * 2, target);
		} else if (auto* check = dynamic_cast<BCheckBox*>(view)) {
			atLeast(check, 0, target * 0.8f);
		}
	});
}


void
MobilizeWindow(BWindow* window)
{
	if (window == NULL)
		return;
	window->SetFlags(window->Flags() & ~(B_NOT_RESIZABLE | B_NOT_ZOOMABLE
		| B_NOT_H_RESIZABLE | B_NOT_V_RESIZABLE));
	MobilizeControls(window);
	// Keep the form at the top when the shell makes the window as tall as
	// the screen.
	window->SetSizeLimits(0, 32768, 0, 32768);
}

}	// namespace DialogKit
