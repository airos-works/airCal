#include "SegmentedControl.h"

#include <Button.h>
#include <ControlLook.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SegmentedControl"


namespace {

const float kRadius = 3.0f;

}	// namespace


SegmentedControl::SegmentedControl(const char* name,
	const std::vector<std::string>& labels, BMessage* message)
	:
	BView(name, B_WILL_DRAW | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
	BInvoker(message, nullptr),
	fLabels(labels),
	fTips(labels.size())
{
	SetLowUIColor(B_CONTROL_BACKGROUND_COLOR);
	SetHighUIColor(B_CONTROL_TEXT_COLOR);
}


void
SegmentedControl::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
	SetLowUIColor(B_CONTROL_BACKGROUND_COLOR);
	SetHighUIColor(B_CONTROL_TEXT_COLOR);
	if (Target() == nullptr)
		SetTarget(Window());
}


void
SegmentedControl::SetSelected(int32 index)
{
	if (index < 0 || index >= (int32)fLabels.size() || index == fSelected)
		return;
	fSelected = index;
	Invalidate();
}


void
SegmentedControl::SetLabelToolTip(int32 index, const std::string& tip)
{
	if (index >= 0 && index < (int32)fTips.size())
		fTips[index] = tip;
}


BSize
SegmentedControl::PreferredSize()
{
	BFont font;
	GetFont(&font);
	float widest = 0;
	for (const std::string& label : fLabels)
		widest = std::max(widest, font.StringWidth(label.c_str()));
	// a segment is as wide as a button around the widest label
	float padding = ceilf(be_control_look->DefaultLabelSpacing() * 1.75f);
	float segment = ceilf(widest) + 2 * padding;
	BButton probe("probe", B_TRANSLATE("Day"), nullptr);
	probe.SetFont(&font);
	float width, height;
	probe.GetPreferredSize(&width, &height);
	return BSize(segment * fLabels.size(), height);
}


BSize
SegmentedControl::MinSize()
{
	return PreferredSize();
}


BSize
SegmentedControl::MaxSize()
{
	return PreferredSize();
}


BRect
SegmentedControl::SegmentFrame(int32 index) const
{
	BRect bounds = Bounds();
	float width = (bounds.Width() + 1) / fLabels.size();
	BRect frame = bounds;
	frame.left = floorf(bounds.left + index * width);
	frame.right = index == (int32)fLabels.size() - 1 ? bounds.right
		: floorf(bounds.left + (index + 1) * width) - 1;
	return frame;
}


int32
SegmentedControl::SegmentAt(BPoint where) const
{
	if (!Bounds().Contains(where))
		return -1;
	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		BRect frame = SegmentFrame(i);
		if (where.x >= frame.left && where.x <= frame.right)
			return i;
	}
	return -1;
}


void
SegmentedControl::Draw(BRect update)
{
	rgb_color base = LowColor();
	rgb_color background = ViewColor();
	bool focused = IsFocus() && Window() != nullptr && Window()->IsActive();

	BRect inner = Bounds();
	be_control_look->DrawButtonFrame(this, inner, update, kRadius, base,
		background, focused ? BControlLook::B_FOCUSED : 0);

	int32 count = fLabels.size();
	for (int32 i = 0; i < count; i++) {
		BRect segment = SegmentFrame(i);
		segment.top = inner.top;
		segment.bottom = inner.bottom;
		if (i == 0)
			segment.left = inner.left;
		if (i == count - 1)
			segment.right = inner.right;
		else
			segment.right -= 1;	// room for the divider

		uint32 flags = 0;
		if (i == fSelected || i == fPressed)
			flags |= BControlLook::B_ACTIVATED;
		if (i == fHover && fPressed < 0)
			flags |= BControlLook::B_HOVER;
		uint32 borders = BControlLook::B_TOP_BORDER | BControlLook::B_BOTTOM_BORDER;
		if (i == 0)
			borders |= BControlLook::B_LEFT_BORDER;
		if (i == count - 1)
			borders |= BControlLook::B_RIGHT_BORDER;
		float left = i == 0 ? kRadius : 0;
		float right = i == count - 1 ? kRadius : 0;
		BRect fill = segment;
		be_control_look->DrawButtonBackground(this, fill, update, left, right,
			left, right, base, flags, borders);

		if (i < count - 1) {
			SetHighColor(tint_color(base, B_DARKEN_2_TINT));
			StrokeLine(BPoint(segment.right + 1, inner.top),
				BPoint(segment.right + 1, inner.bottom));
		}

		be_control_look->DrawLabel(this, fLabels[i].c_str(), fill, update,
			base, flags, BAlignment(B_ALIGN_CENTER, B_ALIGN_MIDDLE));

		if (focused && i == fSelected) {
			// the system's focus mark: a line under the label
			BFont font;
			GetFont(&font);
			font_height height;
			font.GetHeight(&height);
			float width = font.StringWidth(fLabels[i].c_str());
			float x = floorf(fill.left + (fill.Width() - width) / 2);
			float y = floorf(fill.top + (fill.Height() + height.ascent
				- height.descent) / 2) + 2;
			SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
			StrokeLine(BPoint(x, y), BPoint(x + width, y));
		}
	}
	SetHighUIColor(B_CONTROL_TEXT_COLOR);
}


void
SegmentedControl::Choose(int32 index)
{
	if (index < 0 || index >= (int32)fLabels.size() || index == fSelected)
		return;
	fSelected = index;
	Invalidate();
	if (Message() != nullptr) {
		BMessage message(*Message());
		message.AddInt32("index", index);
		Invoke(&message);
	}
}


void
SegmentedControl::MouseDown(BPoint where)
{
	fPressed = SegmentAt(where);
	if (fPressed >= 0) {
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		Invalidate();
	}
}


void
SegmentedControl::MouseUp(BPoint where)
{
	int32 pressed = fPressed;
	fPressed = -1;
	Invalidate();
	if (pressed >= 0 && SegmentAt(where) == pressed)
		Choose(pressed);
}


void
SegmentedControl::MouseMoved(BPoint where, uint32 transit, const BMessage* drag)
{
	int32 hover = transit == B_EXITED_VIEW || transit == B_OUTSIDE_VIEW
		? -1 : SegmentAt(where);
	if (hover == fHover)
		return;
	fHover = hover;
	Invalidate();
	if (hover >= 0 && !fTips[hover].empty())
		SetToolTip(fTips[hover].c_str());
	else
		SetToolTip((const char*)nullptr);
}


void
SegmentedControl::KeyDown(const char* bytes, int32 count)
{
	switch (bytes[0]) {
		case B_LEFT_ARROW:
		case B_UP_ARROW:
			Choose(fSelected - 1);
			break;
		case B_RIGHT_ARROW:
		case B_DOWN_ARROW:
			Choose(fSelected + 1);
			break;
		case B_HOME:
			Choose(0);
			break;
		case B_END:
			Choose(fLabels.size() - 1);
			break;
		default:
			BView::KeyDown(bytes, count);
	}
}


void
SegmentedControl::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	Invalidate();
}


void
SegmentedControl::WindowActivated(bool active)
{
	BView::WindowActivated(active);
	if (IsFocus())
		Invalidate();
}
