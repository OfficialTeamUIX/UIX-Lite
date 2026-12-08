#ifndef UIX_LEGACY_CONFIG_H
#define UIX_LEGACY_CONFIG_H

typedef struct {
    const char* text;
    unsigned size;
} LegacySpan;

typedef struct {
    LegacySpan section, key, value;
} LegacyLine;

static LegacySpan legacy_trim(LegacySpan text)
{
    while (text.size && (*text.text == ' ' || *text.text == '\t')) {
        ++text.text;
        --text.size;
    }
    while (text.size && (text.text[text.size - 1] == ' ' ||
                         text.text[text.size - 1] == '\t' ||
                         text.text[text.size - 1] == '\r')) --text.size;
    return text;
}

static int legacy_equals(LegacySpan left, LegacySpan right)
{
    if (left.size != right.size) return 0;
    for (unsigned i = 0; i < left.size; ++i) {
        unsigned char a = left.text[i], b = right.text[i];
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return 1;
}

#define LEGACY_LITERAL(value) ((LegacySpan){value, sizeof(value) - 1})

static LegacyLine legacy_line(const char** input, const char* end)
{
    const char* start = *input;
    const char* stop = start;
    while (stop != end && *stop != '\n') ++stop;
    *input = stop == end ? end : stop + 1;
    LegacyLine result = {0};
    LegacySpan line = legacy_trim((LegacySpan){start, (unsigned)(stop - start)});
    if (!line.size || *line.text == ';' || *line.text == '#') return result;
    if (*line.text == '[') {
        unsigned close = 1;
        while (close < line.size && line.text[close] != ']') ++close;
        if (close < line.size)
            result.section = legacy_trim((LegacySpan){line.text + 1, close - 1});
        return result;
    }
    unsigned separator = 0;
    while (separator < line.size && line.text[separator] != '=') ++separator;
    if (separator < line.size) {
        result.key = legacy_trim((LegacySpan){line.text, separator});
        const char* value = line.text + separator + 1;
        unsigned length = (unsigned)(stop - value);
        if (length && value[length - 1] == '\r') --length;
        result.value = (LegacySpan){value, length};
    }
    return result;
}

static int legacy_find(LegacySpan input, LegacySpan section, LegacySpan key,
                       LegacySpan* value, unsigned* insert_at, int* section_exists)
{
    const char* position = input.text;
    const char* end = position + input.size;
    int in_section = 0;
    *insert_at = input.size;
    *section_exists = 0;
    while (position < end) {
        const char* start = position;
        LegacyLine line = legacy_line(&position, end);
        if (line.section.size) {
            if (in_section) *insert_at = (unsigned)(start - input.text);
            in_section = legacy_equals(section, line.section);
            if (in_section) {
                *insert_at = input.size;
                *section_exists = 1;
            }
        }
        if (in_section && line.key.size && legacy_equals(key, line.key)) {
            *value = line.value;
            return 1;
        }
    }
    return 0;
}

static unsigned legacy_slot_count(LegacySpan value)
{
    value = legacy_trim(value);
    unsigned number = 0;
    for (unsigned i = 0; i < value.size; ++i) {
        if (value.text[i] < '0' || value.text[i] > '9' || number > 999)
            return 8;
        number = number * 10 + value.text[i] - '0';
    }
    return number ? number : 8;
}

static int legacy_key_allowed(LegacySpan section, LegacySpan key, unsigned slots)
{
    const char* names;
    if (legacy_equals(section, LEGACY_LITERAL("default")))
        names = "MainOrbStyle|ShowInsignia|LauncherOrbIcon|UseMainMenuAttract|UsetHcScreenSaver|UseListUnderlay|AutoLaunchMedia|CurrentSkin";
    else if (legacy_equals(section, LEGACY_LITERAL("MainMenu")))
        names = "MainMenuItems|Button1Text|Button1Action|Button2Text|Button2Action|Button3Text|Button3Action|Button4Text|Button4Action|ButtonYXAction|AdvancedMode";
    else if (legacy_equals(section, LEGACY_LITERAL("ShowInSettings")))
        names = "Memory|Music|XOnline|Launcher|Configuration|Reboot|Shutdown";
    else if (legacy_equals(section, LEGACY_LITERAL("FTP")))
        names = "Enabled|User|Pass|Port";
    else if (legacy_equals(section, LEGACY_LITERAL("QuickLaunch")))
        names = "QuickLaunchA|QuickLaunchB|QuickLaunchX|QuickLaunchY";
    else if (legacy_equals(section, LEGACY_LITERAL("LauncherMenu"))) {
        if (legacy_equals(key, LEGACY_LITERAL("MaxLauncherMenuItems"))) return 1;
        unsigned prefix = key.size > 5 &&
            legacy_equals((LegacySpan){key.text, 5}, LEGACY_LITERAL("Title")) ? 5 :
            key.size > 4 &&
            legacy_equals((LegacySpan){key.text, 4}, LEGACY_LITERAL("Path")) ? 4 : 0;
        if (!prefix || (key.size > prefix + 1 && key.text[prefix] == '0')) return 0;
        unsigned index = 0;
        for (unsigned i = prefix; i < key.size; ++i) {
            if (key.text[i] < '0' || key.text[i] > '9' || index >= slots) return 0;
            index = index * 10 + key.text[i] - '0';
        }
        return index < slots;
    } else return 0;

    while (*names) {
        const char* end = names;
        while (*end && *end != '|') ++end;
        if (legacy_equals(key, (LegacySpan){names, (unsigned)(end - names)})) return 1;
        names = *end ? end + 1 : end;
    }
    return 0;
}

/* Existing destination keys take precedence. The old Current Skin key
   supplies a fallback for CurrentSkin when the modern key is absent. */
static int legacy_merge(LegacySpan source, char* destination, unsigned capacity,
                        unsigned* size)
{
    if (*size > capacity || source.size > capacity) return 0;
    for (unsigned i = 0; i < source.size; ++i)
        if (!source.text[i]) return 0;
    for (unsigned i = 0; i < *size; ++i)
        if (!destination[i]) return 0;

    LegacySpan value = {0};
    unsigned at;
    int section_exists;
    LegacySpan launcher = LEGACY_LITERAL("LauncherMenu");
    LegacySpan count = LEGACY_LITERAL("MaxLauncherMenuItems");
    if (!legacy_find((LegacySpan){destination, *size}, launcher, count,
                     &value, &at, &section_exists))
        legacy_find(source, launcher, count, &value, &at, &section_exists);
    unsigned slots = legacy_slot_count(value);

    LegacySpan section = {0};
    const char* cursor = source.text;
    const char* end = cursor + source.size;
    while (cursor < end) {
        LegacyLine line = legacy_line(&cursor, end);
        if (line.section.size) section = line.section;
        LegacySpan target_section = section, target_key = line.key;
        int rename_skin = legacy_equals(section, LEGACY_LITERAL("Dashboard Settings")) &&
                          legacy_equals(line.key, LEGACY_LITERAL("Current Skin"));
        if (rename_skin) {
            target_section = LEGACY_LITERAL("default");
            target_key = LEGACY_LITERAL("CurrentSkin");
            if (!line.value.size || legacy_find(source, target_section, target_key, &value,
                                                &at, &section_exists)) continue;
        }
        if (!target_key.size || !legacy_key_allowed(target_section, target_key, slots) ||
            legacy_find((LegacySpan){destination, *size}, target_section, target_key, &value,
                        &at, &section_exists)) continue;

        unsigned newline = at && destination[at - 1] != '\n' ? 2 : 0;
        unsigned section_size = section_exists ? 0 : target_section.size + 4;
        unsigned addition = newline + section_size + target_key.size + line.value.size + 3;
        if (addition > capacity - *size) return 0;
        for (unsigned i = *size; i > at; --i)
            destination[i + addition - 1] = destination[i - 1];
        char* out = destination + at;
        if (newline) { *out++ = '\r'; *out++ = '\n'; }
        if (!section_exists) {
            *out++ = '[';
            for (unsigned i = 0; i < target_section.size; ++i) *out++ = target_section.text[i];
            *out++ = ']'; *out++ = '\r'; *out++ = '\n';
        }
        for (unsigned i = 0; i < target_key.size; ++i) *out++ = target_key.text[i];
        *out++ = '=';
        for (unsigned i = 0; i < line.value.size; ++i) *out++ = line.value.text[i];
        *out++ = '\r'; *out = '\n';
        *size += addition;
    }
    return 1;
}

#endif
