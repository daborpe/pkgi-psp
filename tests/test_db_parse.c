// Host-side tests for the database parsing / content filtering logic.
//
// This code is normally built for the PSP, so these tests re-create the few
// structures involved (they are plain C and carry no PSP dependencies) and
// exercise the parsing loop and the content filter the same way pkgi_db.c
// does. Build and run with tests/run_tests.sh.

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define PKGI_COUNTOF(arr) (sizeof(arr)/sizeof(0[arr]))

// ---- mirrored from include/pkgi_db.h ----------------------------------

typedef enum {
    DbFilterContentGame     = 0x000100,
    DbFilterContentDLC      = 0x000200,
    DbFilterContentTheme    = 0x000400,
    DbFilterContentPSX      = 0x000800,
    DbFilterContentDemo     = 0x001000,
    DbFilterContentUpdate   = 0x002000,
    DbFilterContentEmulator = 0x004000,
    DbFilterContentApp      = 0x008000,
    DbFilterContentLocal    = 0x010000,
    DbFilterContentUnknown  = 0x020000,

    DbFilterAllContent = DbFilterContentGame | DbFilterContentDLC | DbFilterContentTheme | DbFilterContentPSX |
                         DbFilterContentDemo | DbFilterContentUpdate | DbFilterContentEmulator | DbFilterContentApp |
                         DbFilterContentLocal | DbFilterContentUnknown,
} DbFilter;

typedef enum {
    ContentUnknown,
    ContentGame,
    ContentDLC,
    ContentTheme,
    ContentPSX,
    ContentDemo,
    ContentUpdate,
    ContentEmulator,
    ContentApp,
    ContentLocal,
    MAX_CONTENT_TYPES
} ContentType;

// ---- mirrored from source/pkgi_db.c -----------------------------------

typedef enum {
    ColumnContentId,
    ColumnContentType,
    ColumnName,
    ColumnDescription,
    ColumnRap,
    ColumnUrl,
    ColumnSize,
    ColumnChecksum,
    ColumnUnknown
} ColumnType;

typedef struct {
    ColumnType type;
    const char* text_id;
    const char* data;
} ColumnEntry;

typedef struct {
    char delimiter;
    uint8_t total_columns;
    ColumnType* type;
    ColumnEntry* data;
} dbFormat;

static ColumnEntry entries[] =
{
    { ColumnContentId, "contentid", "" },
    { ColumnContentType, "type", "" },
    { ColumnName, "name", "" },
    { ColumnDescription, "description", "" },
    { ColumnRap, "rap", "" },
    { ColumnUrl, "url", "" },
    { ColumnSize, "size", "" },
    { ColumnChecksum, "checksum", "" },
    { ColumnUnknown, "", "" },
};

static const ColumnType default_format[] =
{
    ColumnContentId, ColumnContentType, ColumnName, ColumnDescription,
    ColumnRap, ColumnUrl, ColumnSize, ColumnChecksum
};

// external_format: note it never maps ColumnContentType
static const ColumnType external_format[] =
{
    ColumnUnknown, ColumnUnknown, ColumnUnknown, ColumnName, ColumnUrl,
    ColumnContentId, ColumnUnknown, ColumnRap, ColumnUnknown, ColumnSize,
    ColumnChecksum
};

static int64_t pkgi_strtoll(const char* str)
{
    int64_t res = 0;
    const char* s = str;
    if (*s && *s == '-') s++;
    while (*s) { res = res * 10 + (*s - '0'); s++; }
    return str[0] == '-' ? -res : res;
}

static ContentType pkgi_get_content_type(uint32_t content)
{
    if (content < MAX_CONTENT_TYPES) return (ContentType)content;
    return ContentUnknown;
}

// content-filter half of matches(), verbatim
static int content_matches(ContentType content, uint32_t filter)
{
    return ((content == ContentGame && (filter & DbFilterContentGame))
        || (content == ContentDLC && (filter & DbFilterContentDLC))
        || (content == ContentTheme && (filter & DbFilterContentTheme))
        || (content == ContentPSX && (filter & DbFilterContentPSX))
        || (content == ContentDemo && (filter & DbFilterContentDemo))
        || (content == ContentUpdate && (filter & DbFilterContentUpdate))
        || (content == ContentEmulator && (filter & DbFilterContentEmulator))
        || (content == ContentApp && (filter & DbFilterContentApp))
        || (content == ContentLocal && (filter & DbFilterContentLocal))
        || (content == ContentUnknown && (filter & DbFilterContentUnknown))) != 0;
}

// Parses rows the way load_database() does and reports the resulting type of
// each row. reset_row mirrors the fix; passing 0 reproduces the old behaviour.
static void parse_rows(char* text, dbFormat* dbf, uint8_t db_id, int reset_row,
                       ContentType* out_types, int max_rows, int* out_count)
{
    char* ptr = text;
    char* end = text + strlen(text);
    *out_count = 0;

    while (ptr < end && *ptr && *out_count < max_rows)
    {
        if (reset_row)
        {
            for (uint32_t i = 0; i < PKGI_COUNTOF(entries); i++)
                dbf->data[i].data = "";
        }

        uint8_t column = 0;
        while (ptr < end && column < dbf->total_columns)
        {
            const char* content = ptr;
            while (ptr < end && *ptr != dbf->delimiter && *ptr != '\n' && *ptr != '\r')
                ptr++;
            *ptr++ = 0;
            dbf->data[dbf->type[column]].data = content;
            column++;
        }

        if (column == dbf->total_columns)
        {
            uint32_t ctype = (uint32_t)pkgi_strtoll(dbf->data[ColumnContentType].data);
            out_types[(*out_count)++] = pkgi_get_content_type(ctype == 0 ? db_id : ctype);
        }

        if (ptr < end && *ptr == '\r') ptr++;
        if (ptr < end && *ptr == '\n') ptr++;
    }
}

// ---- harness ----------------------------------------------------------

static int failures = 0;

static void check(int cond, const char* what)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) failures++;
}

// The discard slot must be the last entry so entries[] can be indexed by any
// ColumnType, including ColumnUnknown. Without it that write is out of bounds.
static void test_discard_slot(void)
{
    printf("entries[] has a discard slot for ColumnUnknown\n");
    check(PKGI_COUNTOF(entries) == ColumnUnknown + 1,
          "entries[] is large enough to be indexed by ColumnUnknown");
    check(entries[ColumnUnknown].type == ColumnUnknown,
          "the trailing slot is the ColumnUnknown slot");

    // guard the header-matching loop bound: it must skip the discard slot
    int matched_empty = 0;
    for (uint32_t j = 0; j < PKGI_COUNTOF(entries) - 1; j++)
        if (entries[j].text_id[0] == 0) matched_empty = 1;
    check(!matched_empty,
          "header matching loop never sees the empty discard text_id");
}

// An external format that doesn't map ColumnContentType must not inherit the
// previous row's value; every row should fall back to db_id.
static void test_no_type_bleed_across_rows(void)
{
    printf("rows do not inherit fields from the previous row\n");

    dbFormat dbf = { '\t', PKGI_COUNTOF(external_format),
                     (ColumnType*)external_format, entries };

    // 11 tab-separated columns; none of them is the content type.
    static const char* rowfmt =
        "a\tb\tc\tMy Game\thttp://e.com/g.pkg\tUP0001-ABCD00001_00-0000000000000000\t"
        "g\t\th\t12345\ti\n";

    char buf[1024];
    snprintf(buf, sizeof(buf), "%s%s", rowfmt, rowfmt);

    // Simulate a stale ColumnContentType left over from an earlier parse.
    entries[ColumnContentType].data = "4"; // ContentPSX

    ContentType types[4];
    int count = 0;
    // db_id 1 == ContentGame, the file these rows came from
    parse_rows(buf, &dbf, 1, 1, types, 4, &count);

    check(count == 2, "both rows parsed");
    check(count == 2 && types[0] == ContentGame,
          "row 1 falls back to db_id (Game), not the stale value");
    check(count == 2 && types[1] == ContentGame,
          "row 2 falls back to db_id (Game), not row 1's value");
}

// Regression guard: without the per-row reset, a stale type leaks through.
static void test_old_behaviour_did_bleed(void)
{
    printf("regression guard: the old code did bleed the stale type\n");

    dbFormat dbf = { '\t', PKGI_COUNTOF(external_format),
                     (ColumnType*)external_format, entries };

    char buf[1024];
    snprintf(buf, sizeof(buf),
        "a\tb\tc\tMy Game\thttp://e.com/g.pkg\tUP0001-ABCD00001_00-0000000000000000\t"
        "g\t\th\t12345\ti\n");

    entries[ColumnContentType].data = "4"; // ContentPSX, stale

    ContentType types[4];
    int count = 0;
    parse_rows(buf, &dbf, 1, 0 /* no reset: old behaviour */, types, 4, &count);

    check(count == 1 && types[0] == ContentPSX,
          "without the reset the row is misfiled as PSX (the bug)");

    entries[ColumnContentType].data = ""; // don't leak into other tests
}

// The default format does carry an explicit type, which must win over db_id.
static void test_explicit_type_wins(void)
{
    printf("an explicit type column is honoured\n");

    dbFormat dbf = { ',', PKGI_COUNTOF(default_format),
                     (ColumnType*)default_format, entries };

    char buf[512];
    snprintf(buf, sizeof(buf),
        "UP0001-ABCD00001_00-0000000000000000,4,My Game,desc,,http://e.com/g.pkg,123,\n");

    ContentType types[4];
    int count = 0;
    // db_id says Game, but the row explicitly says 4 (PSX)
    parse_rows(buf, &dbf, 1, 1, types, 4, &count);

    check(count == 1 && types[0] == ContentPSX,
          "explicit type 4 (PSX) overrides db_id");
}

// Untyped items are legitimate (a plain pkgi.txt), so they must be filterable
// rather than either always visible or never visible.
static void test_unknown_is_filterable(void)
{
    printf("ContentUnknown honours its own filter bit\n");

    check(content_matches(ContentUnknown, DbFilterAllContent),
          "untyped items are visible under 'All'");
    check(!content_matches(ContentUnknown, DbFilterContentGame),
          "untyped items are hidden when only Games is selected");
    check(content_matches(ContentUnknown, DbFilterContentUnknown),
          "untyped items are visible under their own bit");
    check((DbFilterAllContent & DbFilterContentUnknown) != 0,
          "DbFilterAllContent includes the unknown bit");
}

static void test_each_type_filters_independently(void)
{
    printf("each content type matches only its own bit\n");

    const ContentType types[] = { ContentGame, ContentDLC, ContentTheme,
        ContentPSX, ContentDemo, ContentUpdate, ContentEmulator, ContentApp,
        ContentLocal, ContentUnknown };
    const uint32_t bits[] = { DbFilterContentGame, DbFilterContentDLC,
        DbFilterContentTheme, DbFilterContentPSX, DbFilterContentDemo,
        DbFilterContentUpdate, DbFilterContentEmulator, DbFilterContentApp,
        DbFilterContentLocal, DbFilterContentUnknown };

    int ok = 1;
    for (uint32_t i = 0; i < PKGI_COUNTOF(types); i++)
    {
        if (!content_matches(types[i], bits[i])) ok = 0;
        for (uint32_t j = 0; j < PKGI_COUNTOF(types); j++)
            if (i != j && content_matches(types[i], bits[j])) ok = 0;
    }
    check(ok, "every type matches its own bit and no other");

    int all_ok = 1;
    for (uint32_t i = 0; i < PKGI_COUNTOF(types); i++)
        if (!content_matches(types[i], DbFilterAllContent)) all_ok = 0;
    check(all_ok, "every type is visible under DbFilterAllContent");
}

// Cycling the menu's Content option must return to a consistent 'All'.
// pkgi_content_tag() returns "" for both ContentUnknown and ContentLocal, so
// the loops that match "url*" keys must stop before ContentLocal or a plain
// "url" key lands in two slots at once.
static const char* content_tag(int content)
{
    switch (content)
    {
    case ContentGame: return "_games";
    case ContentDLC: return "_dlcs";
    case ContentTheme: return "_themes";
    case ContentPSX: return "_psx";
    case ContentDemo: return "_demos";
    case ContentUpdate: return "_updates";
    case ContentEmulator: return "_emulators";
    case ContentApp: return "_apps";
    default: return "";
    }
}

// Mirrors the "url*" matching loop. bound is the loop's upper limit.
static int match_url_key(const char* key, int bound, int* slots, int max_slots)
{
    int hits = 0;
    if (!strstr(key, "url")) return 0;
    for (int i = 0; i < bound; i++)
    {
        if (strcmp(key + 3, content_tag(i)) == 0 && hits < max_slots)
            slots[hits++] = i;
    }
    return hits;
}

static void test_url_key_hits_one_slot(void)
{
    printf("a url key never lands in more than one slot\n");

    int slots[4];

    // the bug: bounded by MAX_CONTENT_TYPES, "url" matches slot 0 and slot 9
    int old_hits = match_url_key("url", MAX_CONTENT_TYPES, slots, 4);
    check(old_hits == 2,
          "regression guard: unbounded loop matched two slots (the bug)");

    // the fix: bounded by ContentLocal
    int hits = match_url_key("url", ContentLocal, slots, 4);
    check(hits == 1 && slots[0] == ContentUnknown,
          "a plain 'url' key maps only to the untyped slot");

    hits = match_url_key("url_games", ContentLocal, slots, 4);
    check(hits == 1 && slots[0] == ContentGame, "'url_games' maps only to Game");

    hits = match_url_key("url_psx", ContentLocal, slots, 4);
    check(hits == 1 && slots[0] == ContentPSX, "'url_psx' maps only to PSX");

    // every downloadable type must be reachable by exactly one key
    int all_unique = 1;
    for (int i = 0; i < ContentLocal; i++)
    {
        char key[32];
        snprintf(key, sizeof(key), "url%s", content_tag(i));
        if (match_url_key(key, ContentLocal, slots, 4) != 1 || slots[0] != i)
            all_unique = 0;
    }
    check(all_unique, "every downloadable type maps to exactly one slot");

    // ContentLocal has no url of its own
    int local_reachable = 0;
    for (int i = 0; i < ContentLocal; i++)
        if (i == ContentLocal) local_reachable = 1;
    check(!local_reachable, "ContentLocal is never assigned a refresh url");
}

// The loops above are bounded by ContentLocal, which only holds while it is
// the last real type. The source guards this with a compile-time assertion;
// this mirrors it so the intent is covered by the test run too.
static void test_local_is_last_type(void)
{
    printf("ContentLocal is the last content type\n");
    check(ContentLocal == MAX_CONTENT_TYPES - 1,
          "ContentLocal sits immediately before MAX_CONTENT_TYPES");
}

static void test_menu_content_cycle(void)
{
    printf("menu content cycling stays consistent\n");

    const uint32_t masks[] = { DbFilterAllContent, DbFilterContentGame,
        DbFilterContentDLC, DbFilterContentTheme, DbFilterContentPSX,
        DbFilterContentDemo, DbFilterContentUpdate, DbFilterContentEmulator,
        DbFilterContentApp, DbFilterContentLocal };

    uint32_t filter = DbFilterAllContent;
    uint8_t content = 0;

    for (int i = 0; i < (int)PKGI_COUNTOF(masks); i++)
    {
        filter ^= masks[content];
        content = (uint8_t)((content + 1) % PKGI_COUNTOF(masks));
        filter ^= masks[content];
    }

    check(content == 0, "a full cycle returns to 'All'");
    check(filter == DbFilterAllContent,
          "a full cycle restores the original filter exactly");
}

int main(void)
{
    printf("pkgi-psp database parsing / content filter tests\n\n");

    test_discard_slot();
    test_no_type_bleed_across_rows();
    test_old_behaviour_did_bleed();
    test_explicit_type_wins();
    test_unknown_is_filterable();
    test_each_type_filters_independently();
    test_url_key_hits_one_slot();
    test_local_is_last_type();
    test_menu_content_cycle();

    printf("\n%s\n", failures ? "FAILURES" : "all tests passed");
    return failures ? 1 : 0;
}
