#pragma once

#define UPDATE_CONFIG_LIMIT 16384
#define UPDATE_CHANNEL_MAX 20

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

static int update_channel_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

static int update_channel_name(const char* begin, const char* end, char* name)
{
    unsigned n = 0;
    for (; begin < end; ++begin)
    {
        char c = *begin;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (n == UPDATE_CHANNEL_MAX || (!update_channel_char(c) &&
            (!n || (c != '-' && (c != '.' || begin + 1 == end || begin[1] == '.')))))
            return 0;
        name[n++] = c;
    }
    name[n] = 0;
    return n != 0 && !update_text_is(name, name + n, "both");
}

static void update_channel_join(char* out, const char* prefix, const char* channel, const char* suffix)
{
    while (*prefix) *out++ = *prefix++;
    while (*channel) *out++ = *channel++;
    while (*suffix) *out++ = *suffix++;
    *out = 0;
}

// 0 = stable (default), 1 = another valid channel, -1 = invalid or ambiguous.
static int update_channel_setting(const char* ini, char* name)
{
	int inUpdates = 0, seen = 0;
	update_channel_join(name, "", "stable", "");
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
		if (!update_channel_name(value, end, name)) return -1;
	}
	const char* end = name;
	while (*end) ++end;
	return !update_text_is(name, end, "stable");
}
