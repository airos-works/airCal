#include "Format.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <Catalog.h>
#include <StringFormat.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Format"


using aircal::Date;
using aircal::Instant;

namespace Format {

namespace {

bool sUse24Hour = false;

const char* kWeekdaysShort[] = {B_TRANSLATE_MARK("Sun"), B_TRANSLATE_MARK("Mon"), B_TRANSLATE_MARK("Tue"), B_TRANSLATE_MARK("Wed"), B_TRANSLATE_MARK("Thu"), B_TRANSLATE_MARK("Fri"), B_TRANSLATE_MARK("Sat")};
const char* kWeekdaysLong[] = {B_TRANSLATE_MARK("Sunday"), B_TRANSLATE_MARK("Monday"), B_TRANSLATE_MARK("Tuesday"), B_TRANSLATE_MARK("Wednesday"),
	B_TRANSLATE_MARK("Thursday"), B_TRANSLATE_MARK("Friday"), B_TRANSLATE_MARK("Saturday")};
const char* kMonthsShort[] = {B_TRANSLATE_MARK_CONTEXT("Jan", "Short month"), B_TRANSLATE_MARK_CONTEXT("Feb", "Short month"), B_TRANSLATE_MARK_CONTEXT("Mar", "Short month"), B_TRANSLATE_MARK_CONTEXT("Apr", "Short month"), B_TRANSLATE_MARK_CONTEXT("May", "Short month"), B_TRANSLATE_MARK_CONTEXT("Jun", "Short month"), B_TRANSLATE_MARK_CONTEXT("Jul", "Short month"),
	B_TRANSLATE_MARK_CONTEXT("Aug", "Short month"), B_TRANSLATE_MARK_CONTEXT("Sep", "Short month"), B_TRANSLATE_MARK_CONTEXT("Oct", "Short month"), B_TRANSLATE_MARK_CONTEXT("Nov", "Short month"), B_TRANSLATE_MARK_CONTEXT("Dec", "Short month")};
const char* kMonthsLong[] = {B_TRANSLATE_MARK("January"), B_TRANSLATE_MARK("February"), B_TRANSLATE_MARK("March"), B_TRANSLATE_MARK("April"), B_TRANSLATE_MARK("May"),
	B_TRANSLATE_MARK("June"), B_TRANSLATE_MARK("July"), B_TRANSLATE_MARK("August"), B_TRANSLATE_MARK("September"), B_TRANSLATE_MARK("October"), B_TRANSLATE_MARK("November"), B_TRANSLATE_MARK("December")};


std::string
Lower(const std::string& text)
{
	std::string result;
	for (char c : text)
		result += (char)tolower((unsigned char)c);
	return result;
}


std::string
Trim(const std::string& text)
{
	size_t begin = text.find_first_not_of(" \t,.");
	if (begin == std::string::npos)
		return "";
	size_t end = text.find_last_not_of(" \t,.");
	return text.substr(begin, end - begin + 1);
}

}	// namespace


void
SetUse24Hour(bool use24Hour)
{
	sUse24Hour = use24Hour;
}


bool
Use24Hour()
{
	return sUse24Hour;
}


std::string
Time(Instant t, bool compact)
{
	aircal::DateTime wall = aircal::ToWall(t);
	char buffer[32];
	if (sUse24Hour) {
		snprintf(buffer, sizeof(buffer), "%d:%02d", wall.hour, wall.minute);
		return buffer;
	}
	int hour = wall.hour % 12;
	if (hour == 0)
		hour = 12;
	const char* suffix = wall.hour < 12 ? "AM" : "PM";
	if (compact) {
		if (wall.minute == 0)
			snprintf(buffer, sizeof(buffer), "%d%s", hour, wall.hour < 12 ? "a" : "p");
		else
			snprintf(buffer, sizeof(buffer), "%d:%02d%s", hour, wall.minute,
				wall.hour < 12 ? "a" : "p");
		return buffer;
	}
	snprintf(buffer, sizeof(buffer), "%d:%02d %s", hour, wall.minute, suffix);
	return buffer;
}


std::string
Hour(int hour)
{
	char buffer[16];
	if (sUse24Hour) {
		snprintf(buffer, sizeof(buffer), "%02d:00", hour % 24);
		return buffer;
	}
	if (hour % 24 == 12)
		return B_TRANSLATE("Noon");
	int h = hour % 12;
	if (h == 0)
		h = 12;
	snprintf(buffer, sizeof(buffer), "%d %s", h, hour % 24 < 12 ? "AM" : "PM");
	return buffer;
}


std::string
TimeRange(Instant start, Instant end)
{
	if (end <= start)
		return Time(start);
	if (aircal::LocalDate(start) != aircal::LocalDate(end - 1))
		return Time(start) + " – " + DateShort(aircal::LocalDate(end)) + " "
			+ Time(end);
	return Time(start) + " – " + Time(end);
}


std::string WeekdayShort(int w) { return B_TRANSLATE_NOCOLLECT(kWeekdaysShort[((w % 7) + 7) % 7]); }
std::string WeekdayLong(int w) { return B_TRANSLATE_NOCOLLECT(kWeekdaysLong[((w % 7) + 7) % 7]); }
std::string WeekdayLetter(int w)
{
	// the first character, which may take several bytes in UTF-8
	std::string name = WeekdayShort(w);
	size_t length = 1;
	while (length < name.size() && (name[length] & 0xC0) == 0x80)
		length++;
	return name.substr(0, length);
}
std::string MonthShort(int m) { return B_TRANSLATE_NOCOLLECT_CONTEXT(kMonthsShort[(m + 11) % 12], "Short month"); }
std::string MonthLong(int m) { return B_TRANSLATE_NOCOLLECT(kMonthsLong[(m + 11) % 12]); }


std::string
DateShort(const Date& d)
{
	return MonthShort(d.month) + " " + std::to_string(d.day);
}


std::string
DateMedium(const Date& d)
{
	std::string text = WeekdayShort(d.Weekday()) + ", " + DateShort(d);
	if (d.year != aircal::Today().year)
		text += ", " + std::to_string(d.year);
	return text;
}


std::string
DateLong(const Date& d)
{
	return WeekdayLong(d.Weekday()) + ", " + MonthLong(d.month) + " "
		+ std::to_string(d.day) + ", " + std::to_string(d.year);
}


std::string
DateNumeric(const Date& d)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%d/%d/%d", d.month, d.day, d.year);
	return buffer;
}


std::string
RelativeDay(const Date& d)
{
	Date today = aircal::Today();
	int64_t delta = d.DayNumber() - today.DayNumber();
	if (delta == 0)
		return B_TRANSLATE("Today");
	if (delta == 1)
		return B_TRANSLATE("Tomorrow");
	if (delta == -1)
		return B_TRANSLATE("Yesterday");
	return DateMedium(d);
}


std::string
Fill(const char* text, std::initializer_list<std::string> values)
{
	std::string result;
	for (const char* p = text; *p != '\0'; p++) {
		if (p[0] == '%' && p[1] >= '1' && p[1] <= '9'
			&& (size_t)(p[1] - '1') < values.size()) {
			result += *(values.begin() + (p[1] - '1'));
			p++;
		} else
			result += *p;
	}
	return result;
}


std::string
Plural(const char* pattern, int64_t count)
{
	BString text;
	BStringFormat format(pattern);
	if (format.InitCheck() != B_OK || format.Format(text, count) != B_OK)
		return std::to_string(count);
	return text.String();
}


std::string
Duration(int minutes)
{
	if (minutes < 60)
		return Fill(B_TRANSLATE_COMMENT("%1 min", "duration in minutes"),
			{std::to_string(minutes)});
	if (minutes % 1440 == 0)
		return Plural(B_TRANSLATE("{0, plural, one{# day} other{# days}}"), minutes / 1440);
	if (minutes % 60 == 0)
		return Fill(B_TRANSLATE_COMMENT("%1 hr", "duration in hours"),
			{std::to_string(minutes / 60)});
	return Fill(B_TRANSLATE_COMMENT("%1 hr %2 min", "duration in hours and minutes"),
		{std::to_string(minutes / 60), std::to_string(minutes % 60)});
}


std::string
AlarmText(int minutes)
{
	if (minutes < 0)
		return B_TRANSLATE("None");
	if (minutes == 0)
		return B_TRANSLATE("At time of event");
	if (minutes % 10080 == 0)
		return Plural(B_TRANSLATE("{0, plural, one{# week before} other{# weeks before}}"),
			minutes / 10080);
	if (minutes % 1440 == 0)
		return Plural(B_TRANSLATE("{0, plural, one{# day before} other{# days before}}"),
			minutes / 1440);
	if (minutes % 60 == 0)
		return Plural(B_TRANSLATE("{0, plural, one{# hour before} other{# hours before}}"),
			minutes / 60);
	return Plural(B_TRANSLATE("{0, plural, one{# minute before} other{# minutes before}}"),
		minutes);
}


bool
ParseTime(const std::string& input, int& hour, int& minute)
{
	std::string text = Lower(Trim(input));
	if (text.empty())
		return false;
	if (text == "noon") {
		hour = 12;
		minute = 0;
		return true;
	}
	if (text == "midnight") {
		hour = 0;
		minute = 0;
		return true;
	}
	size_t pos = 0;
	auto number = [&](int& out) {
		size_t start = pos;
		while (pos < text.size() && isdigit((unsigned char)text[pos]))
			pos++;
		if (pos == start || pos - start > 4)
			return false;
		out = atoi(text.substr(start, pos - start).c_str());
		return true;
	};
	int h = 0, m = 0;
	if (!number(h))
		return false;
	size_t digits = pos;
	if (pos < text.size() && (text[pos] == ':' || text[pos] == '.')) {
		pos++;
		if (!number(m))
			return false;
	} else if (digits >= 3) {
		// "930", "1530"
		m = h % 100;
		h /= 100;
	}
	while (pos < text.size() && text[pos] == ' ')
		pos++;
	std::string suffix = text.substr(pos);
	if (suffix == "a" || suffix == "am" || suffix == "a.m") {
		if (h < 1 || h > 12)
			return false;
		h = h % 12;
	} else if (suffix == "p" || suffix == "pm" || suffix == "p.m") {
		if (h < 1 || h > 12)
			return false;
		h = h % 12 + 12;
	} else if (!suffix.empty())
		return false;
	if (h > 23 || m > 59)
		return false;
	hour = h;
	minute = m;
	return true;
}


bool
ParseDate(const std::string& input, Date& out)
{
	std::string text = Lower(Trim(input));
	if (text.empty())
		return false;
	Date today = aircal::Today();
	if (text == "today") {
		out = today;
		return true;
	}
	if (text == "tomorrow" || text == "tmrw") {
		out = today.AddDays(1);
		return true;
	}
	if (text == "yesterday") {
		out = today.AddDays(-1);
		return true;
	}
	if (Date::FromIso(text, out))
		return true;
	// Weekday names: the next such day (today counts).
	for (int w = 0; w < 7; w++) {
		std::string name = Lower(kWeekdaysLong[w]);
		if (text == name || text == name.substr(0, 3)
			|| (text.size() >= 3 && name.compare(0, text.size(), text) == 0)) {
			int delta = (w - today.Weekday() + 7) % 7;
			out = today.AddDays(delta);
			return true;
		}
	}
	// Tokens: numbers and month names.
	std::vector<std::string> tokens;
	std::string current;
	for (char c : text) {
		if (isalnum((unsigned char)c))
			current += c;
		else {
			if (!current.empty())
				tokens.push_back(current);
			current.clear();
		}
	}
	if (!current.empty())
		tokens.push_back(current);
	int month = 0, day = 0, year = 0;
	std::vector<int> numbers;
	bool slashes = text.find('/') != std::string::npos;
	for (auto& token : tokens) {
		bool isNumber = isdigit((unsigned char)token[0]);
		if (isNumber) {
			numbers.push_back(atoi(token.c_str()));	// "3rd" -> 3
			continue;
		}
		if (token.size() >= 3) {
			for (int m = 0; m < 12; m++) {
				std::string name = Lower(kMonthsLong[m]);
				if (name.compare(0, token.size(), token) == 0
					|| token == Lower(kMonthsShort[m])) {
					month = m + 1;
					break;
				}
			}
			// Weekday names in "Tue, Nov 3" are ignored.
		}
	}
	if (month != 0) {
		if (numbers.empty())
			return false;
		day = numbers[0];
		if (numbers.size() > 1)
			year = numbers[1];
	} else if (slashes && numbers.size() >= 2) {
		month = numbers[0];
		day = numbers[1];
		if (numbers.size() > 2)
			year = numbers[2];
	} else
		return false;
	if (year != 0 && year < 100)
		year += 2000;
	bool explicitYear = year != 0;
	if (year == 0)
		year = today.year;
	Date date(year, month, day);
	if (!date.IsValid())
		return false;
	// "Jan 5" typed in December means next January.
	if (!explicitYear && date.DayNumber() < today.DayNumber() - 60)
		date = Date(year + 1, month, day);
	if (!date.IsValid())
		return false;
	out = date;
	return true;
}

}	// namespace Format
