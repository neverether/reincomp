// The flat JSON objects of the view protocol and of bunker-view.json:
// one object whose members are strings, numbers or booleans.
#pragma once
#include <glib.h>
#include <stdlib.h>
#include <string.h>

static inline const char *json_space(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

// P is at an opening quote. The text goes to OUT when it is given.
static inline const char *json_text(const char *p, GString *out) {
    for (++p; *p && *p != '"'; ++p) {
        gunichar c = (guchar)*p;
        if (*p != '\\') {
            if (out) g_string_append_c(out, *p);
            continue;
        }
        if (!*++p) return NULL;
        switch (*p) {
        case 'n': c = '\n'; break;
        case 't': c = '\t'; break;
        case 'r': c = '\r'; break;
        case 'b': c = '\b'; break;
        case 'f': c = '\f'; break;
        case 'u': {
            char hex[5] = {0};
            for (int i = 0; i < 4; ++i) {
                if (!g_ascii_isxdigit(p[1 + i])) return NULL;
                hex[i] = p[1 + i];
            }
            c = (gunichar)strtoul(hex, NULL, 16);
            p += 4;
            if (c >= 0xd800 && c < 0xdc00 && p[1] == '\\' && p[2] == 'u') {
                char low[5] = {0};
                memcpy(low, p + 3, 4);
                gunichar second = (gunichar)strtoul(low, NULL, 16);
                if (second >= 0xdc00 && second < 0xe000) {
                    c = 0x10000 + ((c - 0xd800) << 10) + (second - 0xdc00);
                    p += 6;
                }
            }
            if (out && g_unichar_validate(c) && c) g_string_append_unichar(out, c);
            continue;
        }
        default: c = (guchar)*p;
        }
        if (out) g_string_append_c(out, (char)c);
    }
    return *p == '"' ? p + 1 : NULL;
}

// Past one value of any kind, so that members this program does not know are skipped.
static inline const char *json_skip(const char *p) {
    p = json_space(p);
    if (*p == '"') return json_text(p, NULL);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        for (; *p; ++p) {
            if (*p == '"') {
                p = json_text(p, NULL);
                if (!p) return NULL;
                --p;
            } else if (*p == '{' || *p == '[') ++depth;
            else if ((*p == '}' || *p == ']') && !--depth) return p + 1;
        }
        return NULL;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') ++p;
    return p;
}

// Where the value of KEY starts in the object, or NULL.
static inline const char *json_member(const char *json, const char *key) {
    const char *p = json ? json_space(json) : "";
    if (*p != '{') return NULL;
    p = json_space(p + 1);
    while (*p == '"') {
        GString *name = g_string_new(NULL);
        p = json_text(p, name);
        const gboolean match = p && !strcmp(name->str, key);
        g_string_free(name, TRUE);
        if (!p) return NULL;
        p = json_space(p);
        if (*p != ':') return NULL;
        p = json_space(p + 1);
        if (match) return p;
        p = json_skip(p);
        if (!p) return NULL;
        p = json_space(p);
        if (*p != ',') return NULL;
        p = json_space(p + 1);
    }
    return NULL;
}

// A string member, or "" when it is absent or not a string. The caller frees it.
static inline char *json_string(const char *json, const char *key) {
    const char *p = json_member(json, key);
    GString *out = g_string_new(NULL);
    if (p && *p == '"' && !json_text(p, out)) g_string_truncate(out, 0);
    return g_string_free(out, FALSE);
}

// A number member; true and false count as 1 and 0.
static inline double json_number(const char *json, const char *key, double fallback) {
    const char *p = json_member(json, key);
    if (!p) return fallback;
    if (!strncmp(p, "true", 4)) return 1;
    if (!strncmp(p, "false", 5)) return 0;
    char *end = NULL;
    const double value = g_ascii_strtod(p, &end);
    return end == p ? fallback : value;
}

static inline void json_append(GString *out, const char *text) {
    g_string_append_c(out, '"');
    for (const guchar *p = (const guchar *)(text ? text : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') g_string_append_printf(out, "\\%c", *p);
        else if (*p < 32) g_string_append_printf(out, "\\u%04x", *p);
        else g_string_append_c(out, (char)*p);
    }
    g_string_append_c(out, '"');
}
