#pragma once

#define UPDATE_CONFIG_LIMIT 16384

static int update_text_is(const char* begin, const char* end, const char* expected)
{
	while (begin < end && *expected)
	{
		char c = *begin++;
		if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
		if (c != *expected++) return 0;
	}
	return begin == end && !*expected;
}

// 0 = stable (default), 1 = testing, -1 = invalid or ambiguous.
static int update_channel_setting(const char* ini)
{
	int channel = 0, inUpdates = 0, seen = 0;
	while (*ini)
	{
		const char* line = ini;
		while (*ini && *ini != '\n') ini++;
		const char* end = ini;
		if (*ini) ini++;
		while (line < end && (*line == ' ' || *line == '\t')) line++;
		while (end > line && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) end--;
		if (line == end) continue;
		if (*line == '[')
		{
			inUpdates = update_text_is(line, end, "[updates]");
			continue;
		}
		if (!inUpdates || *line == ';' || *line == '#') continue;
		const char* equals = line;
		while (equals < end && *equals != '=') equals++;
		if (equals == end) continue;
		const char* keyEnd = equals;
		while (keyEnd > line && (keyEnd[-1] == ' ' || keyEnd[-1] == '\t')) keyEnd--;
		if (!update_text_is(line, keyEnd, "channel")) continue;
		if (seen++) return -1;
		const char* value = equals + 1;
		while (value < end && (*value == ' ' || *value == '\t')) value++;
		if (update_text_is(value, end, "testing")) channel = 1;
		else if (!update_text_is(value, end, "stable")) return -1;
	}
	return channel;
}
