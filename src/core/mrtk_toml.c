/*------------------------------------------------------------------------------
 * mrtk_toml.c : TOML configuration file loader for MRTKLIB
 *
 * Copyright (C) 2026 H.SHIONO (MRTKLIB Project)
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Maps TOML semantic section.key paths → legacy sysopts[] option names,
 * then uses the existing str2opt() infrastructure to set values.
 *----------------------------------------------------------------------------*/
#include "mrtklib/mrtk_toml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mrtklib/mrtk_const.h"
#include "mrtklib/mrtk_trace.h"
#include "tomlc99/toml.h"

/* ── TOML path → legacy option name mapping ────────────────────────────────── */

typedef struct {
    const char* toml_section; /* e.g. "positioning" */
    const char* toml_key;     /* e.g. "mode" */
    const char* legacy_name;  /* e.g. "pos1-posmode" */
} toml_map_t;

/* Old TOML paths retired by the section-taxonomy refactor (#266) and later
 * renames. Each is still accepted for backward compatibility: loadopts_toml()
 * applies the value and emits a one-line deprecation warning pointing at the
 * new path. The new location wins when both are present. saveopts_toml() does
 * not consult this table, so a re-saved file always uses the new layout.
 * Record renames in [deprecated] in scripts/tools/config_options.toml (#286). */
typedef struct {
    const char* old_section;
    const char* old_key;
    const char* new_section;
    const char* new_key;
    const char* legacy_name;
} toml_alias_t;

#include "mrtk_toml_map.inc"

/* Sections owned by a specific app (not the positioning option table); their
 * keys must not be flagged as unknown. */
static const char* const toml_app_sections[] = {"cssr2rtcm3", "signal_remap", NULL};

/* ── Helper: navigate nested TOML tables ───────────────────────────────────── */

/**
 * @brief Navigate to a nested TOML table by dotted path.
 * @param[in] root  Root TOML table.
 * @param[in] path  Dotted path (e.g. "positioning.atmosphere").
 * @return Pointer to the nested table, or NULL if not found.
 */
static toml_table_t* navigate_table(toml_table_t* root, const char* path) {
    char buf[256];
    char *p, *tok;
    toml_table_t* tbl = root;

    if (!path || !*path) {
        return root;
    }

    strncpy(buf, path, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    for (tok = buf; (p = strchr(tok, '.')) != NULL; tok = p + 1) {
        *p = '\0';
        tbl = toml_table_in(tbl, tok);
        if (!tbl) {
            return NULL;
        }
    }
    /* last segment */
    if (*tok) {
        tbl = toml_table_in(tbl, tok);
    }
    return tbl;
}

/* ── Helper: unknown-key detection ─────────────────────────────────────────── */

/**
 * @brief Report whether a section.key pair is recognized by the loader.
 * @param[in] section  Dotted TOML section path.
 * @param[in] key      Leaf key name.
 * @return 1 if the key is in the mapping, an alias, or an app-owned section.
 */
static int is_known_key(const char* section, const char* key) {
    const toml_map_t* m;
    const toml_alias_t* a;
    const char* const* s;

    for (s = toml_app_sections; *s; s++) {
        if (!strcmp(section, *s)) {
            return 1;
        }
    }
    /* positioning.systems is a string-list key handled outside toml_mapping */
    if (!strcmp(section, "positioning") && !strcmp(key, "systems")) {
        return 1;
    }
    for (m = toml_mapping; m->toml_section; m++) {
        if (!strcmp(m->toml_section, section) && !strcmp(m->toml_key, key)) {
            return 1;
        }
    }
    for (a = toml_alias; a->old_section; a++) {
        if (!strcmp(a->old_section, section) && !strcmp(a->old_key, key)) {
            return 1;
        }
    }
    return 0;
}

/**
 * @brief Recursively walk a parsed TOML table and warn on unrecognized keys.
 *        Sub-tables extend the dotted section path; scalar/array leaves are
 *        checked against is_known_key(). Catches values silently dropped
 *        because their section.key is not in the mapping (typo or stale name).
 * @param[in] tab   TOML table to walk.
 * @param[in] path  Dotted section path accumulated so far ("" at the root).
 */
static void check_unknown_keys(toml_table_t* tab, const char* path) {
    int i, n = toml_table_nkval(tab) + toml_table_narr(tab) + toml_table_ntab(tab);
    char subpath[256];

    for (i = 0; i < n; i++) {
        const char* key = toml_key_in(tab, i);
        toml_table_t* sub;
        if (!key) {
            continue;
        }
        sub = toml_table_in(tab, key);
        if (sub) {
            if (*path) {
                snprintf(subpath, sizeof(subpath), "%s.%s", path, key);
            } else {
                snprintf(subpath, sizeof(subpath), "%s", key);
            }
            check_unknown_keys(sub, subpath);
        } else if (!is_known_key(path, key)) {
            fprintf(stderr, "TOML: unknown key [%s].%s (ignored)\n", *path ? path : "(root)", key);
        }
    }
}

/* ── Helper: read a TOML value as string for str2opt() ─────────────────────── */

/**
 * @brief Read a TOML key value and convert to string representation
 *        compatible with str2opt().
 * @param[in]  tbl   TOML table containing the key.
 * @param[in]  key   Key name within the table.
 * @param[out] buf   Buffer to receive the string value.
 * @param[in]  bufsz Size of buf.
 * @return 1 if key found and converted, 0 if not found.
 */
static int toml_val_to_str(toml_table_t* tbl, const char* key, char* buf, int bufsz) {
    toml_datum_t d;
    toml_array_t* arr;
    int i, n, len;
    char* p;

    /* Try string first */
    d = toml_string_in(tbl, key);
    if (d.ok) {
        strncpy(buf, d.u.s, bufsz - 1);
        buf[bufsz - 1] = '\0';
        free(d.u.s);
        return 1;
    }

    /* Try boolean */
    d = toml_bool_in(tbl, key);
    if (d.ok) {
        strncpy(buf, d.u.b ? "on" : "off", bufsz - 1);
        buf[bufsz - 1] = '\0';
        return 1;
    }

    /* Try integer */
    d = toml_int_in(tbl, key);
    if (d.ok) {
        snprintf(buf, bufsz, "%lld", (long long)d.u.i);
        return 1;
    }

    /* Try double */
    d = toml_double_in(tbl, key);
    if (d.ok) {
        snprintf(buf, bufsz, "%.15g", d.u.d);
        return 1;
    }

    /* Try array (comma-separated: numbers for SNR masks, strings for signals) */
    arr = toml_array_in(tbl, key);
    if (arr) {
        int rem;
        n = toml_array_nelem(arr);
        p = buf;
        for (i = 0; i < n; i++) {
            rem = (int)(bufsz - (p - buf));
            if (rem < 2) {
                break;
            }
            /* try string element first */
            d = toml_string_at(arr, i);
            if (d.ok) {
                if (i > 0) {
                    *p++ = ',';
                    rem--;
                }
                len = snprintf(p, rem, "%s", d.u.s);
                p += (len < rem) ? len : rem - 1;
                free(d.u.s);
                continue;
            }
            d = toml_double_at(arr, i);
            if (d.ok) {
                if (i > 0) {
                    *p++ = ',';
                    rem--;
                }
                len = snprintf(p, rem, "%.0f", d.u.d);
                p += (len < rem) ? len : rem - 1;
            } else {
                d = toml_int_at(arr, i);
                if (d.ok) {
                    if (i > 0) {
                        *p++ = ',';
                        rem--;
                    }
                    len = snprintf(p, rem, "%lld", (long long)d.u.i);
                    p += (len < rem) ? len : rem - 1;
                }
            }
        }
        *p = '\0';
        return 1;
    }

    return 0;
}

/* ── constellation name → bitmask conversion ──────────────────────────────── */

static int navsys_stricmp(const char* a, const char* b) {
    for (; *a && *b; a++, b++) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (ca != cb) return ca - cb;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int navsys_str2mask(const char* name) {
    static const struct {
        const char* str;
        int mask;
    } tbl[] = {
        {"GPS", SYS_GPS},  {"G", SYS_GPS},   {"SBAS", SYS_SBS},    {"S", SYS_SBS},      {"GLONASS", SYS_GLO},
        {"GLO", SYS_GLO},  {"R", SYS_GLO},   {"Galileo", SYS_GAL}, {"GAL", SYS_GAL},    {"E", SYS_GAL},
        {"QZSS", SYS_QZS}, {"QZS", SYS_QZS}, {"J", SYS_QZS},       {"BeiDou", SYS_CMP}, {"BDS", SYS_CMP},
        {"CMP", SYS_CMP},  {"C", SYS_CMP},   {"NavIC", SYS_IRN},   {"IRNSS", SYS_IRN},  {"IRN", SYS_IRN},
        {"I", SYS_IRN},
    };
    int i;
    for (i = 0; i < (int)(sizeof(tbl) / sizeof(tbl[0])); i++) {
        if (!navsys_stricmp(name, tbl[i].str)) return tbl[i].mask;
    }
    return 0;
}

/* ── loadopts_toml ─────────────────────────────────────────────────────────── */

extern int loadopts_toml(const char* file, opt_t* opts) {
    FILE* fp;
    toml_table_t* root;
    char errbuf[256];
    const toml_map_t* m;
    const toml_alias_t* a;
    toml_table_t* tbl;
    opt_t* opt;
    char valbuf[2048];
    int count = 0;

    trace(NULL, 3, "loadopts_toml: file=%s\n", file);

    if (!(fp = fopen(file, "r"))) {
        trace(NULL, 1, "loadopts_toml: file open error (%s)\n", file);
        return 0;
    }

    root = toml_parse_file(fp, errbuf, sizeof(errbuf));
    fclose(fp);

    if (!root) {
        trace(NULL, 1, "loadopts_toml: parse error (%s): %s\n", file, errbuf);
        fprintf(stderr, "TOML parse error in %s: %s\n", file, errbuf);
        return 0;
    }

    /* Walk the mapping table */
    for (m = toml_mapping; m->toml_section; m++) {
        /* Navigate to the TOML section */
        tbl = navigate_table(root, m->toml_section);
        if (!tbl) {
            continue;
        }

        /* Read the value */
        if (!toml_val_to_str(tbl, m->toml_key, valbuf, sizeof(valbuf))) {
            continue;
        }

        /* Find the legacy option and set it */
        opt = searchopt(m->legacy_name, opts);
        if (!opt) {
            trace(NULL, 2, "loadopts_toml: unknown legacy key %s\n", m->legacy_name);
            continue;
        }

        if (!str2opt(opt, valbuf)) {
            fprintf(stderr, "TOML: invalid value for %s.%s = %s (legacy: %s)\n", m->toml_section, m->toml_key, valbuf,
                    m->legacy_name);
            continue;
        }
        count++;
    }

    /* Accept retired section.key paths for backward compatibility, warning the
     * user to migrate. The new location (already read above) takes precedence.
     * Mirrors the main mapping loop's error handling: stay silent when this
     * opts table does not own the legacy option (e.g. the same file loaded
     * into rcvopts), and report an invalid value on a str2opt() failure. */
    for (a = toml_alias; a->old_section; a++) {
        toml_table_t* ntbl;
        tbl = navigate_table(root, a->old_section);
        if (!tbl || !toml_val_to_str(tbl, a->old_key, valbuf, sizeof(valbuf))) {
            continue; /* old key not present */
        }
        opt = searchopt(a->legacy_name, opts);
        if (!opt) {
            continue; /* legacy option not in this opts table */
        }
        ntbl = navigate_table(root, a->new_section);
        if (ntbl && toml_key_exists(ntbl, a->new_key)) {
            fprintf(stderr, "TOML: [%s].%s is deprecated and ignored; [%s].%s takes precedence\n", a->old_section,
                    a->old_key, a->new_section, a->new_key);
            continue;
        }
        fprintf(stderr, "TOML: [%s].%s is deprecated; move it to [%s].%s\n", a->old_section, a->old_key, a->new_section,
                a->new_key);
        if (!str2opt(opt, valbuf)) {
            fprintf(stderr, "TOML: invalid value for %s.%s = %s (legacy: %s)\n", a->old_section, a->old_key, valbuf,
                    a->legacy_name);
            continue;
        }
        count++;
    }

    /* Handle positioning.systems string list (overrides constellations) */
    {
        toml_table_t* pos_tbl = navigate_table(root, "positioning");
        if (pos_tbl) {
            toml_array_t* arr = toml_array_in(pos_tbl, "systems");
            if (arr) {
                int mask = 0, nelem = toml_array_nelem(arr);
                int k;
                for (k = 0; k < nelem; k++) {
                    toml_datum_t d = toml_string_at(arr, k);
                    if (d.ok) {
                        int sys = navsys_str2mask(d.u.s);
                        if (sys) {
                            mask |= sys;
                        } else {
                            fprintf(stderr, "TOML: unknown constellation '%s' in positioning.systems\n", d.u.s);
                        }
                        free(d.u.s);
                    }
                }
                {
                    opt = searchopt("pos1-navsys", opts);
                    if (opt) {
                        *(int*)opt->var = mask;
                    }
                }
            }
        }
    }

    /* Handle positioning.excluded_sats as string list (joins to space-separated) */
    {
        toml_table_t* pos_tbl = navigate_table(root, "positioning");
        if (pos_tbl) {
            toml_array_t* arr = toml_array_in(pos_tbl, "excluded_sats");
            if (arr) {
                opt = searchopt("pos1-exclsats", opts);
                if (opt) {
                    char* buf = (char*)opt->var;
                    int nelem = toml_array_nelem(arr), k, pos = 0;
                    buf[0] = '\0';
                    for (k = 0; k < nelem; k++) {
                        toml_datum_t d = toml_string_at(arr, k);
                        if (d.ok) {
                            if (pos > 0 && pos < 1023) {
                                buf[pos++] = ' ';
                            }
                            int len = (int)strlen(d.u.s);
                            if (pos + len < 1024) {
                                memcpy(buf + pos, d.u.s, len);
                                pos += len;
                            }
                            free(d.u.s);
                        }
                    }
                    buf[pos] = '\0';
                }
            }
        }
    }

    /* Warn on any key the loader does not recognize (typo, or a stale name with
     * no alias) so it does not silently fall back to a default. rtkrcv loads
     * the same file twice per logical load (once for rcvopts, once for
     * sysopts), which would print every warning twice; sweep once per file
     * fingerprint (path + mtime + size), so an edited file is re-checked on
     * reload but a back-to-back second pass is not. When the file cannot be
     * fingerprinted, fail open: sweeping twice beats losing the warnings. */
    {
        static char swept_path[MAXSTRPATH];
        static time_t swept_mtime;
        static off_t swept_size;
        struct stat st;
        if (stat(file, &st) != 0) {
            check_unknown_keys(root, "");
        } else if (strcmp(file, swept_path) != 0 || st.st_mtime != swept_mtime || st.st_size != swept_size) {
            check_unknown_keys(root, "");
            snprintf(swept_path, sizeof(swept_path), "%s", file);
            swept_mtime = st.st_mtime;
            swept_size = st.st_size;
        }
    }

    toml_free(root);

    trace(NULL, 3, "loadopts_toml: loaded %d options from %s\n", count, file);
    return 1;
}

/* ── saveopts_toml ─────────────────────────────────────────────────────────── */

extern int saveopts_toml(const char* file, const char* comment, const opt_t* opts) {
    FILE* fp;
    const toml_map_t *m, *k;
    opt_t* opt;
    char valbuf[2048];
    int nsec = 0, header;

    trace(NULL, 3, "saveopts_toml: file=%s\n", file);

    if (!(fp = fopen(file, "w"))) {
        trace(NULL, 1, "saveopts_toml: file open error (%s)\n", file);
        return 0;
    }

    fprintf(fp, "# MRTKLIB Configuration (TOML v1.0.0)\n");
    if (comment) {
        fprintf(fp, "# %s\n", comment);
    }
    fprintf(fp, "\n");

    /* One header per section: a section can appear at more than one place in
     * the mapping ([files] for sysopts and for the rtkrcv cmd_file_* keys), and
     * a table that holds both would otherwise get the header twice, which is
     * not valid TOML (#342). Keys go under the first place of their section. */
    for (m = toml_mapping; m->toml_section; m++) {
        for (k = toml_mapping; k < m && strcmp(k->toml_section, m->toml_section) != 0; k++) {
        }
        if (k < m) {
            continue; /* section already written */
        }
        header = 0;
        for (k = m; k->toml_section; k++) {
            if (strcmp(k->toml_section, m->toml_section) != 0 || !(opt = searchopt(k->legacy_name, (opt_t*)opts))) {
                continue;
            }
            if (!header) {
                if (nsec++ > 0) {
                    fprintf(fp, "\n");
                }
                fprintf(fp, "[%s]\n", m->toml_section);
                header = 1;
            }

            /* Value */
            opt2str(opt, valbuf);

            /* Format based on type */
            switch (opt->format) {
                case 0: /* int */
                    fprintf(fp, "%-24s = %s\n", k->toml_key, valbuf);
                    break;
                case 1: /* double */
                    fprintf(fp, "%-24s = %s\n", k->toml_key, valbuf);
                    break;
                case 2: /* string */
                    fprintf(fp, "%-24s = \"%s\"\n", k->toml_key, valbuf);
                    break;
                case 3: /* enum */
                    fprintf(fp, "%-24s = \"%s\"\n", k->toml_key, valbuf);
                    break;
            }
        }
    }

    fclose(fp);
    return 1;
}
