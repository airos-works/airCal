#include "Theme.h"

#include <dlfcn.h>

#include <algorithm>
#include <cmath>

namespace Theme {

namespace {

bool sDark = false;
rgb_color sDocument;
rgb_color sDocumentText;
rgb_color sPanel;
rgb_color sPanelText;
rgb_color sControl;
rgb_color sHighlight;
rgb_color sMark;
rgb_color sFailure;


rgb_color
Make(int r, int g, int b, int a = 255)
{
	rgb_color color;
	color.red = (uint8)r;
	color.green = (uint8)g;
	color.blue = (uint8)b;
	color.alpha = (uint8)a;
	return color;
}

}	// namespace


float
Luminance(rgb_color c)
{
	return (0.2126f * c.red + 0.7152f * c.green + 0.0722f * c.blue) / 255.0f;
}


static float
Linear(uint8 value)
{
	float c = value / 255.0f;
	return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}


// WCAG contrast ratio, 1 to 21.
float
Contrast(rgb_color a, rgb_color b)
{
	float la = 0.2126f * Linear(a.red) + 0.7152f * Linear(a.green)
		+ 0.0722f * Linear(a.blue);
	float lb = 0.2126f * Linear(b.red) + 0.7152f * Linear(b.green)
		+ 0.0722f * Linear(b.blue);
	if (la < lb)
		std::swap(la, lb);
	return (la + 0.05f) / (lb + 0.05f);
}


rgb_color
Mix(rgb_color a, rgb_color b, float amount)
{
	if (amount < 0)
		amount = 0;
	if (amount > 1)
		amount = 1;
	return Make((int)(a.red + (b.red - a.red) * amount + 0.5f),
		(int)(a.green + (b.green - a.green) * amount + 0.5f),
		(int)(a.blue + (b.blue - a.blue) * amount + 0.5f), 255);
}


rgb_color
WithAlpha(rgb_color color, uint8 alpha)
{
	color.alpha = alpha;
	return color;
}


void
Refresh()
{
	sDocument = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	sDocumentText = ui_color(B_DOCUMENT_TEXT_COLOR);
	sPanel = ui_color(B_PANEL_BACKGROUND_COLOR);
	sPanelText = ui_color(B_PANEL_TEXT_COLOR);
	sControl = ui_color(B_CONTROL_BACKGROUND_COLOR);
	sHighlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	sMark = ui_color(B_CONTROL_MARK_COLOR);
	sFailure = ui_color(B_FAILURE_COLOR);

	// air/OS's switch: ui_dark_mode() where the system has it (looked up at
	// run time so the binary also runs on systems without it), otherwise
	// the palette tells.
	typedef bool (*DarkModeFunction)();
	static DarkModeFunction darkMode = (DarkModeFunction)dlsym(RTLD_DEFAULT,
		"_Z12ui_dark_modev");
	bool paletteDark = Luminance(sDocument) < 0.45f;
	sDark = darkMode != nullptr ? (darkMode() || paletteDark) : paletteDark;
	// A dark switch with a light custom document color still reads as the
	// palette says; trust the actual colors for contrast.
	if (darkMode != nullptr && darkMode() && !paletteDark)
		sDark = Luminance(sPanel) < 0.45f;
}


bool
IsDark()
{
	return sDark;
}


rgb_color
Background()
{
	return sDocument;
}


rgb_color
Sidebar()
{
	return sPanel;
}


rgb_color
Header()
{
	return sPanel;
}


rgb_color
Text()
{
	return sDocumentText;
}


rgb_color
SecondaryText()
{
	return Mix(sDocument, sDocumentText, 0.68f);
}


rgb_color
TertiaryText()
{
	return Mix(sDocument, sDocumentText, 0.5f);
}


rgb_color
GridLine()
{
	return Mix(sDocument, sDocumentText, sDark ? 0.12f : 0.1f);
}


rgb_color
GridLineStrong()
{
	return Mix(sDocument, sDocumentText, sDark ? 0.2f : 0.18f);
}


rgb_color
HalfHourLine()
{
	return Mix(sDocument, sDocumentText, sDark ? 0.06f : 0.05f);
}


rgb_color
Weekend()
{
	return Mix(sDocument, sDocumentText, 0.025f);
}


rgb_color
OtherMonth()
{
	return Mix(sDocument, sPanel, 0.5f);
}


rgb_color
Selection()
{
	return sDark ? Mix(Background(), Accent(), 0.16f)
		: Mix(Background(), Accent(), 0.08f);
}


rgb_color
Hover()
{
	return Mix(sDocument, sDocumentText, 0.05f);
}


rgb_color
Accent()
{
	// Light: dark mark on light paper; dark: light mark on dark paper. Keep
	// at least 3:1 against the document (meaningful marks and large text).
	rgb_color accent = sMark;
	for (int i = 0; i < 6 && Contrast(accent, sDocument) < 3.0f; i++)
		accent = Mix(accent, sDocumentText, 0.25f);
	return accent;
}


rgb_color
AccentText()
{
	rgb_color accent = Accent();
	rgb_color white = Make(255, 255, 255);
	rgb_color black = Make(0, 0, 0);
	return Contrast(white, accent) >= Contrast(black, accent) ? white : black;
}


rgb_color
Control()
{
	return sDark ? Mix(sPanel, Make(255, 255, 255), 0.08f)
		: Mix(sPanel, Make(0, 0, 0), 0.06f);
}


rgb_color
ControlSelected()
{
	return sDark ? Mix(sPanel, Make(255, 255, 255), 0.28f) : Make(255, 255, 255);
}


rgb_color
Separator()
{
	return sDark ? Mix(sPanel, Make(0, 0, 0), 0.35f)
		: Mix(sPanel, Make(0, 0, 0), 0.14f);
}


rgb_color
Failure()
{
	rgb_color failure = sFailure;
	for (int i = 0; i < 6 && Contrast(failure, sDocument) < 3.0f; i++)
		failure = Mix(failure, sDocumentText, 0.25f);
	return failure;
}


rgb_color
Highlight()
{
	return sHighlight;
}


rgb_color
FromHex(uint32_t color)
{
	return Make((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff);
}


rgb_color
EventFill(uint32_t hex, bool selected)
{
	rgb_color color = FromHex(hex);
	if (selected)
		return sDark ? Mix(color, Make(0, 0, 0), 0.1f) : color;
	return sDark ? Mix(Background(), color, 0.32f) : Mix(Background(), color, 0.17f);
}


rgb_color
EventBar(uint32_t hex)
{
	rgb_color color = FromHex(hex);
	return sDark ? Mix(color, Make(255, 255, 255), 0.1f) : color;
}


rgb_color
EventText(uint32_t hex, bool selected)
{
	rgb_color color = FromHex(hex);
	if (selected)
		return Luminance(color) > 0.7f ? Make(20, 20, 20) : Make(255, 255, 255);
	if (sDark)
		return Mix(color, Make(255, 255, 255), 0.62f);
	// Darken until readable on the light fill.
	rgb_color text = Mix(color, Make(0, 0, 0), 0.45f);
	return text;
}


rgb_color
AllDayFill(uint32_t hex, bool selected)
{
	rgb_color color = FromHex(hex);
	if (selected)
		return sDark ? Mix(color, Make(255, 255, 255), 0.1f)
			: Mix(color, Make(0, 0, 0), 0.12f);
	return sDark ? Mix(Background(), color, 0.55f) : Mix(Background(), color, 0.28f);
}


rgb_color
AllDayText(uint32_t hex, bool selected)
{
	if (selected)
		return Make(255, 255, 255);
	return EventText(hex, false);
}


rgb_color
Priority(int priority)
{
	switch (priority) {
		case 4: return sDark ? Make(255, 99, 90) : Make(209, 52, 56);
		case 3: return sDark ? Make(255, 170, 70) : Make(235, 137, 0);
		case 2: return sDark ? Make(110, 160, 255) : Make(36, 111, 224);
		case 1: return SecondaryText();
		default: return TertiaryText();
	}
}

}	// namespace Theme
