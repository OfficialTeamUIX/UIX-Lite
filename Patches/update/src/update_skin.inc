#include "legacy_config.h"

#define SKIN_ROOT "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\"

typedef struct {
    DWORD vtable;
    const char* name;
    float tint[4][4];
} UpdateMaterial;

typedef struct {
    DWORD count;
    UpdateMaterial* entries[102];
} UpdateMaterialTable;

static LegacySpan read_skin_text(const char* path)
{
    HANDLE file;
    LegacySpan result = {0};
    if (open_live(&file, path, 0) < 0) return result;
    DWORD size = SetFilePointer_(file, 0, 0, 2);
    if (size <= 65536 && SetFilePointer_(file, 0, 0, 0) == 0) {
        char* buffer = ((void* (*)(DWORD))0x375be)(size + 1);
        if (buffer) {
            DWORD read = 0;
            if ((!size || ReadFile_(file, buffer, size, &read, 0)) && read == size) {
                buffer[size] = 0;
                result = (LegacySpan){buffer, size};
            } else
                ((void (*)(const void*))0x375b9)(buffer);
        }
    }
    NtClose_(file);
    return result;
}

static LegacySpan skin_ini_span(LegacySpan text)
{
    if (text.size >= 3 && (BYTE)text.text[0] == 0xef &&
        (BYTE)text.text[1] == 0xbb && (BYTE)text.text[2] == 0xbf) {
        text.text += 3;
        text.size -= 3;
    }
    return text;
}

static LegacySpan read_current_skin(void)
{
    LegacySpan config = read_skin_text(SKIN_ROOT "config.ini");
    if (!config.text) return config;
    LegacySpan skin = {0};
    unsigned insert_at;
    int section_exists;
    legacy_find(skin_ini_span(config), LEGACY_LITERAL("default"), LEGACY_LITERAL("CurrentSkin"),
                &skin, &insert_at, &section_exists);
    skin = legacy_trim(skin);

    /* The same FATX component is used for the directory and INI basename. */
    int valid = skin.size && skin.size <= 38 && skin.text[skin.size - 1] != '.';
    for (unsigned i = 0; valid && i < skin.size; ++i) {
        unsigned char ch = skin.text[i];
        if (ch < 32 || ch == '\\' || ch == '/' || ch == ':') valid = 0;
    }
    char path[sizeof(SKIN_ROOT "Skins\\") + 2 * 38 + sizeof("\\.ini")];
    unsigned length = sizeof(SKIN_ROOT "Skins\\") - 1;
    if (valid) {
        const char* prefix = SKIN_ROOT "Skins\\";
        for (unsigned i = 0; i < length; ++i) path[i] = prefix[i];
        for (unsigned i = 0; i < skin.size; ++i) path[length++] = skin.text[i];
        path[length++] = '\\';
        for (unsigned i = 0; i < skin.size; ++i) path[length++] = skin.text[i];
        for (unsigned i = 0; i < sizeof(".ini"); ++i) path[length + i] = ".ini"[i];
    }
    ((void (*)(const void*))0x375b9)(config.text);
    if (!valid) return (LegacySpan){0};
    LegacySpan text = read_skin_text(path);
    if (!text.text) {
        for (unsigned i = 0; i < sizeof(".xbx"); ++i) path[length + i] = ".xbx"[i];
        text = read_skin_text(path);
    }
    return text;
}

static UpdateMaterial* skin_material(UpdateMaterialTable* table, LegacySpan section)
{
    UpdateMaterial* fallback = 0;
    for (DWORD i = 0; i < table->count; ++i) {
        UpdateMaterial* material = table->entries[i];
        if (!material || !material->name) continue;
        LegacySpan name = {material->name, 0};
        while (name.text[name.size]) ++name.size;
        if (!legacy_equals(section, name)) continue;
        unsigned j = 0;
        while (j < section.size && section.text[j] == name.text[j]) ++j;
        if (j == section.size) return material;
        if (!fallback) fallback = material;
    }
    return fallback;
}

static int skin_rgba(LegacySpan text, DWORD* rgba)
{
    DWORD part[4] = {0};
    unsigned count = 0;
    for (;;) {
        text = legacy_trim(text);
        if (!text.size || count == 4) return 0;
        unsigned digits = 0;
        while (digits < text.size && text.text[digits] >= '0' && text.text[digits] <= '9') {
            part[count] = part[count] * 10 + text.text[digits++] - '0';
            if (part[count] > 255) return 0;
        }
        if (!digits) return 0;
        ++count;
        text = legacy_trim((LegacySpan){text.text + digits, text.size - digits});
        if (!text.size || *text.text == ';' || *text.text == '#') break;
        if (*text.text != ',') return 0;
        ++text.text;
        --text.size;
    }
    if (count < 3) return 0;
    *rgba = (part[3] << 24) | (part[0] << 16) | (part[1] << 8) | part[2];
    return 1;
}

static void apply_update_skin(UpdateMaterialTable* table, LegacySpan skin)
{
    UpdateMaterial* material = 0;
    LegacySpan text = skin_ini_span(skin);
    const char* position = text.text;
    const char* end = position + text.size;
    while (position < end) {
        LegacyLine line = legacy_line(&position, end);
        if (line.section.size) material = skin_material(table, line.section);
        if (!material || !line.key.size) continue;
        DWORD rgba;
        if (!skin_rgba(line.value, &rgba)) continue;
        /* The named materials use either four float tints or two packed ARGB colors. */
        switch (material->vtable) {
        case 0x16844: case 0x16850: case 0x1685c: case 0x1688c: case 0x168b0:
            if (legacy_equals(line.key, LEGACY_LITERAL("Color"))) {
                typedef void (__attribute__((thiscall)) *SetTint)(UpdateMaterial*, float, float, float, float);
                ((SetTint)0x318f4)(material, ((rgba >> 16) & 255) / 255.0f,
                                   ((rgba >> 8) & 255) / 255.0f, (rgba & 255) / 255.0f,
                                   (rgba >> 24) / 255.0f);
            }
            break;
        case 0x16868: case 0x16874: case 0x16880: case 0x16898: case 0x168a4:
            if (legacy_equals(line.key, LEGACY_LITERAL("ColorA")))
                *(DWORD*)((BYTE*)material + 0x54) = rgba;
            else if (legacy_equals(line.key, LEGACY_LITERAL("ColorB")))
                *(DWORD*)((BYTE*)material + 0x58) = rgba;
            break;
        }
    }
}

int __attribute__((thiscall)) patch_update_materials(UpdateMaterialTable* table)
{
    int result = ((int (__attribute__((thiscall)) *)(UpdateMaterialTable*))0x281c2)(table);
    if (result < 0 || !update_skin_enabled || table->count > 102) return result;
    LegacySpan skin = read_current_skin();
    if (skin.text) {
        apply_update_skin(table, skin);
        ((void (*)(const void*))0x375b9)(skin.text);
    }
    return result;
}
