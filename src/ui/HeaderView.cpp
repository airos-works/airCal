#include "HeaderView.h"

#include "Drawing.h"
#include "HintField.h"
#include "Messages.h"
#include "SegmentedControl.h"
#include "Theme.h"

#include <Bitmap.h>
#include <Button.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "HeaderView"


namespace {

const char* kModeNames[] = {B_TRANSLATE_MARK("Day"), B_TRANSLATE_MARK("Week"), B_TRANSLATE_MARK("Month"), B_TRANSLATE_MARK("Year"), B_TRANSLATE_MARK("Tasks")};
const char* kModes[] = {"day", "week", "month", "year", "tasks"};
const char* kModeTips[] = {B_TRANSLATE_MARK("Day (Command-1)"), B_TRANSLATE_MARK("Week (Command-2)"),
	B_TRANSLATE_MARK("Month (Command-3)"), B_TRANSLATE_MARK("Year (Command-4)"), B_TRANSLATE_MARK("Tasks (Command-5)")};

enum {
	kMsgHeaderMode = 'hdmd',
	kMsgHeaderSync = 'hdsy'
};

}	// namespace


enum Glyph { kGlyphNone, kGlyphSidebar, kGlyphPrevious, kGlyphNext,
	kGlyphSync, kGlyphPlus };


// A toolbar button whose glyph is drawn as vectors in Draw(), so that
// app_server renders it at the screen's full density (a bitmap icon would
// be drawn at the logical size and enlarged: soft at 150 or 175 percent).
// The button itself (frame, background, hover, pressed, focus) is the
// system's BButton.
class GlyphButton : public BButton {
public:
	GlyphButton(const char* name, Glyph glyph, const char* label,
		BMessage* message)
		:
		BButton(name, "", message),
		fGlyph(glyph),
		fText(label != nullptr ? label : "")
	{
		UpdateSize();
	}

	void SetGlyph(Glyph glyph) { fGlyph = glyph; Invalidate(); }
	void SetInk(rgb_color ink, bool custom)
	{
		fInk = ink;
		fCustomInk = custom;
		Invalidate();
	}
	void SetRotation(float degrees) { fRotation = degrees; Invalidate(); }
	void SetText(const char* text)
	{
		fText = text;
		Invalidate();
	}
	// as wide as the widest of these labels
	void ReserveWidthFor(const char* text)
	{
		fWidest = std::max(fWidest, StringWidth(text));
		UpdateSize();
	}

	void Draw(BRect update) override
	{
		BButton::Draw(update);	// frame and background, no label

		BRect bounds = Bounds();
		float glyph = GlyphSize();
		rgb_color ink = fCustomInk ? fInk : ui_color(B_CONTROL_TEXT_COLOR);
		if (!IsEnabled())
			ink = disable_color(ink, ViewColor());
		float spacing = be_control_look->DefaultLabelSpacing();
		float textWidth = fText.empty() ? 0 : StringWidth(fText.c_str());
		float content = fGlyph == kGlyphNone ? textWidth
			: glyph + (fText.empty() ? 0 : spacing + textWidth);
		float x = floorf(bounds.left + (bounds.Width() - content) / 2);
		if (fGlyph != kGlyphNone) {
			BRect box(x, floorf(bounds.top + (bounds.Height() - glyph) / 2),
				x + glyph, 0);
			box.bottom = box.top + glyph;
			DrawGlyph(box, ink);
			x += glyph + spacing;
		}
		if (!fText.empty()) {
			font_height height;
			GetFontHeight(&height);
			float baseline = floorf(bounds.top + (bounds.Height()
				+ height.ascent - height.descent) / 2 + 0.5f);
			SetHighColor(IsEnabled() ? ui_color(B_CONTROL_TEXT_COLOR)
				: disable_color(ui_color(B_CONTROL_TEXT_COLOR), ViewColor()));
			SetDrawingMode(B_OP_OVER);
			DrawString(fText.c_str(), BPoint(x, baseline));
		}
	}

private:
	float GlyphSize() const
	{
		return roundf(BControlLook::ComposeIconSize(16).Width() + 1);
	}

	void UpdateSize()
	{
		// a button's height; square when it is only a glyph
		BButton probe("probe", B_TRANSLATE("Today"), nullptr);
		float width, height;
		probe.GetPreferredSize(&width, &height);
		float spacing = be_control_look->DefaultLabelSpacing();
		float textWidth = std::max(fWidest,
			fText.empty() ? 0.0f : be_plain_font->StringWidth(fText.c_str()));
		float content = fGlyph == kGlyphNone ? textWidth
			: GlyphSize() + (textWidth > 0 ? spacing + textWidth : 0);
		float wanted = textWidth > 0 ? ceilf(content + 4 * spacing)
			: height;
		SetExplicitMinSize(BSize(wanted, height));
		SetExplicitPreferredSize(BSize(wanted, height));
		SetExplicitMaxSize(BSize(wanted, height));
	}

	void DrawGlyph(BRect box, rgb_color ink)
	{
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		SetHighColor(ink);
		SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
		float s = box.Width();
		float pen = std::max(1.0f, roundf(s / 11 * 2) / 2);	// 1.5 at 16
		SetPenSize(pen);
		BPoint c((box.left + box.right) / 2, (box.top + box.bottom) / 2);
		switch (fGlyph) {
			case kGlyphSidebar:
			{
				// a window with a sidebar pane: outline, divider, pane
				BRect frame(c.x - s * 0.44f, c.y - s * 0.34f,
					c.x + s * 0.44f, c.y + s * 0.34f);
				SetPenSize(std::max(1.0f, pen * 0.8f));
				StrokeRoundRect(frame, s * 0.1f, s * 0.1f);
				float divider = frame.left + frame.Width() * 0.36f;
				StrokeLine(BPoint(divider, frame.top), BPoint(divider,
					frame.bottom));
				rgb_color pane = ink;
				pane.alpha = 70;
				SetHighColor(pane);
				FillRect(BRect(frame.left + 1, frame.top + 1, divider - 1,
					frame.bottom - 1));
				break;
			}
			case kGlyphPrevious:
			case kGlyphNext:
			{
				float w = s * 0.2f, h = s * 0.36f;
				float dir = fGlyph == kGlyphPrevious ? -1 : 1;
				BPoint points[3] = {
					BPoint(c.x - dir * w, c.y - h),
					BPoint(c.x + dir * w, c.y),
					BPoint(c.x - dir * w, c.y + h)};
				StrokePolygon(points, 3, false);
				break;
			}
			case kGlyphPlus:
			{
				float r = s * 0.36f;
				StrokeLine(BPoint(c.x - r, c.y), BPoint(c.x + r, c.y));
				StrokeLine(BPoint(c.x, c.y - r), BPoint(c.x, c.y + r));
				break;
			}
			case kGlyphSync:
			{
				// a circular arrow: a 280 degree arc and a solid head
				float r = s * 0.37f;
				float start = 70 + fRotation;	// degrees, counterclockwise
				float span = 280;
				StrokeArc(c, r, r, start, span);
				float end = (start + span) * M_PI / 180;
				BPoint tip(c.x + r * cosf(end), c.y - r * sinf(end));
				// tangent in the direction of travel (counterclockwise)
				BPoint t(-sinf(end), -cosf(end));
				BPoint n(cosf(end), -sinf(end));
				float head = s * 0.34f;
				BPoint a(tip.x + t.x * head * 0.65f, tip.y + t.y * head * 0.65f);
				BPoint back(tip.x - t.x * head * 0.35f, tip.y - t.y * head * 0.35f);
				BPoint b(back.x + n.x * head * 0.5f, back.y + n.y * head * 0.5f);
				BPoint d(back.x - n.x * head * 0.5f, back.y - n.y * head * 0.5f);
				FillTriangle(a, b, d);
				break;
			}
			case kGlyphNone:
				break;
		}
		PopState();
	}

	Glyph fGlyph;
	std::string fText;
	float fWidest = 0;
	rgb_color fInk = {0, 0, 0, 255};
	bool fCustomInk = false;
	float fRotation = 0;
};


namespace {

GlyphButton*
ToolButton(const char* name, Glyph glyph, const char* label, uint32 what,
	const char* tip)
{
	GlyphButton* button = new GlyphButton(name, glyph, label,
		what != 0 ? new BMessage(what) : nullptr);
	button->SetToolTip(tip);
	return button;
}

}	// namespace


HeaderView::HeaderView()
	:
	BGroupView("header", B_VERTICAL, 0)
{
	SetFlags(Flags() | B_PULSE_NEEDED);
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fSidebarButton = ToolButton("sidebar", kGlyphSidebar, nullptr, kMsgToggleSidebar,
		B_TRANSLATE("Show or hide the sidebar (Option-Command-S)"));
	fSidebarButton->SetFlat(true);

	fTitle = new BStringView("title", "");
	BFont title(be_bold_font);
	title.SetSize(ceilf(be_plain_font->Size() * 1.5f));
	fTitle->SetFont(&title);
	fTitle->SetTruncation(B_TRUNCATE_END);
	fTitle->SetExplicitMinSize(BSize(be_plain_font->StringWidth(B_TRANSLATE("December")),
		B_SIZE_UNSET));
	fTitle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fPrevious = ToolButton("previous", kGlyphPrevious, nullptr, kMsgGoPrevious,
		B_TRANSLATE("Previous (Command-Left arrow)"));
	fToday = new BButton("today", B_TRANSLATE("Today"), new BMessage(kMsgGoToday));
	fToday->SetToolTip(
		B_TRANSLATE("Go to today (Command-T)"));
	fNext = ToolButton("next", kGlyphNext, nullptr, kMsgGoNext,
		B_TRANSLATE("Next (Command-Right arrow)"));

	std::vector<std::string> names;
	for (const char* name : kModeNames)
		names.push_back(B_TRANSLATE_NOCOLLECT(name));
	fModes = new SegmentedControl("view", names, new BMessage(kMsgHeaderMode));
	for (int i = 0; i < 5; i++)
		fModes->SetLabelToolTip(i, B_TRANSLATE_NOCOLLECT(kModeTips[i]));

	fSync = ToolButton("sync", kGlyphSync, nullptr, kMsgHeaderSync,
		B_TRANSLATE("Sync now (Command-R)"));
	fSync->SetFlat(true);

	fSearch = new HintField("search", B_TRANSLATE("Search"), new BMessage(kMsgSearchChanged),
		new BMessage(kMsgSearchChanged), HintField::kSearch);
	float em = be_plain_font->StringWidth("M");
	fSearch->SetExplicitMinSize(BSize(ceilf(em * 7), B_SIZE_UNSET));
	fSearch->SetExplicitPreferredSize(BSize(ceilf(em * 11), B_SIZE_UNSET));
	fSearch->SetExplicitMaxSize(BSize(ceilf(em * 16), B_SIZE_UNSET));

	fAdd = ToolButton("new", kGlyphPlus, B_TRANSLATE("New event"), kMsgNewEvent,
		B_TRANSLATE("New event (Command-N)"));
	// as wide as its longest label, so switching views does not move it
	fAdd->ReserveWidthFor(B_TRANSLATE("New task"));

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_HALF_ITEM_INSETS, B_USE_SMALL_INSETS,
				B_USE_WINDOW_INSETS, B_USE_SMALL_INSETS)
			.Add(fSidebarButton)
			.AddStrut(be_control_look->DefaultItemSpacing() / 2)
			.Add(fTitle, 1.0f)
			.AddGroup(B_HORIZONTAL, 0)
				.Add(fPrevious)
				.Add(fToday)
				.Add(fNext)
			.End()
			.AddStrut(be_control_look->DefaultItemSpacing())
			.Add(fModes)
			.AddStrut(be_control_look->DefaultItemSpacing())
			.Add(fSync)
			.Add(fSearch)
			.Add(fAdd)
		.End()
		.Add(new BSeparatorView(B_HORIZONTAL, B_PLAIN_BORDER));

	UpdateIcons();
}


HeaderView::~HeaderView()
{
}


void
HeaderView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fModes->SetTarget(this);
	fSync->SetTarget(this);
	fSearch->SetTarget(BMessenger(this));
}


void
HeaderView::UpdateIcons()
{
	// the glyphs take the control text color as they draw; only sync has
	// one of its own (failure, when a sign-in needs attention)
	for (GlyphButton* button : {fSidebarButton, fPrevious, fNext, fAdd})
		button->Invalidate();
	UpdateSyncIcon();
}


void
HeaderView::UpdateSyncIcon()
{
	bool failed = fSyncError && !fSyncRunning;
	fSync->SetInk(Theme::Failure(), failed);
	fSync->SetRotation(fSyncRunning ? fSyncAngle : 0);
}


void
HeaderView::ColorsChanged()
{
	UpdateIcons();
	Invalidate();
}


void
HeaderView::SetTitle(const std::string& bold, const std::string& light)
{
	std::string text = bold;
	if (!light.empty())
		text += " " + light;
	fTitle->SetText(text.c_str());
}


void
HeaderView::SetMode(const std::string& mode)
{
	fMode = mode;
	for (int i = 0; i < 5; i++) {
		if (mode == kModes[i])
			fModes->SetSelected(i);
	}
	// Tasks have no dates to page through.
	bool dated = mode != "tasks";
	for (BButton* button : {(BButton*)fPrevious, fToday, (BButton*)fNext}) {
		if (dated && button->IsHidden(this))
			button->Show();
		else if (!dated && !button->IsHidden(this))
			button->Hide();
	}
	fAdd->SetText(dated ? B_TRANSLATE("New event") : B_TRANSLATE("New task"));
	fAdd->SetMessage(new BMessage(dated ? kMsgNewEvent : kMsgNewTask));
	fAdd->SetToolTip(dated ? B_TRANSLATE("New event (Command-N)")
		: B_TRANSLATE("New task (Shift-Command-N)"));
}


void
HeaderView::SetSync(bool running, bool error, const std::string& tip)
{
	bool changed = running != fSyncRunning || error != fSyncError;
	fSyncRunning = running;
	fSyncError = error;
	std::string text = tip;
	if (text.empty())
		text = B_TRANSLATE("Sync now (Command-R)");
	else if (!running && !error)
		text += B_TRANSLATE("\nClick to sync now (Command-R).");
	else if (error && !running)
		text += B_TRANSLATE("\nClick to open Accounts.");
	fSync->SetToolTip(text.c_str());
	if (Window() != nullptr)
		Window()->SetPulseRate(running ? 50000 : 500000);
	if (changed)
		UpdateSyncIcon();
}


void
HeaderView::FocusSearch()
{
	fSearch->MakeFocus(true);
	fSearch->SelectAll();
}


void
HeaderView::ClearSearch()
{
	fSearch->SetText("");
}


void
HeaderView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSearchChanged:
		{
			BMessage forward(kMsgSearchChanged);
			forward.AddString("text", fSearch->Text());
			Window()->PostMessage(&forward);
			return;
		}
		case kMsgHeaderMode:
		{
			int32 index = message->GetInt32("index", -1);
			if (index < 0 || index >= 5)
				return;
			BMessage forward(kMsgSetView);
			forward.AddString("view", kModes[index]);
			Window()->PostMessage(&forward);
			return;
		}
		case kMsgHeaderSync:
			Window()->PostMessage(fSyncError && !fSyncRunning ? kMsgShowAccounts
				: kMsgSyncNow);
			return;
	}
	BGroupView::MessageReceived(message);
}


void
HeaderView::Pulse()
{
	if (!fSyncRunning)
		return;
	fSyncAngle -= 18;
	if (fSyncAngle < -360)
		fSyncAngle += 360;
	UpdateSyncIcon();
}
