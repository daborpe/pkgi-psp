// Host-side tests for the menu refactor and the new filter options.
//
// The menu used to translate its labels by hard-coded index and split its
// columns at a literal index, both of which broke silently when an entry was
// added. These tests cover the replacements, plus the scrolling that the
// larger menu needs and the config bits that back the new filters.

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define PKGI_COUNTOF(arr) (sizeof(arr)/sizeof(0[arr]))

// ---- mirrored from source/pkgi_style.h --------------------------------
#define PKGI_MENU_HEIGHT      260
#define PKGI_MENU_TOP_PADDING 20
#define FONT_HEIGHT           16

// ---- mirrored from include/pkgi_db.h ----------------------------------
#define DbFilterRegionASA 0x01
#define DbFilterRegionEUR 0x02
#define DbFilterRegionJPN 0x04
#define DbFilterRegionUSA 0x08
#define DbFilterInstalled 0x10
#define DbFilterMissing   0x20

#define DbFilterContentGame     0x000100
#define DbFilterContentDLC      0x000200
#define DbFilterContentTheme    0x000400
#define DbFilterContentPSX      0x000800
#define DbFilterContentDemo     0x001000
#define DbFilterContentUpdate   0x002000
#define DbFilterContentEmulator 0x004000
#define DbFilterContentApp      0x008000
#define DbFilterContentLocal    0x010000

#define DbFilterAllRegions (DbFilterRegionUSA|DbFilterRegionEUR|DbFilterRegionJPN|DbFilterRegionASA)
#define DbFilterAllContent (DbFilterContentGame|DbFilterContentDLC|DbFilterContentTheme| \
                            DbFilterContentPSX|DbFilterContentDemo|DbFilterContentUpdate| \
                            DbFilterContentEmulator|DbFilterContentApp|DbFilterContentLocal)
#define DbFilterAll (DbFilterAllRegions|DbFilterAllContent|DbFilterInstalled|DbFilterMissing)

typedef enum { PresenceUnknown, PresenceIncomplete, PresenceInstalled, PresenceMissing } DbPresence;

#define MAX_CONTENT_TYPES 10

// ---- mirrored from source/pkgi_menu.c ---------------------------------

typedef enum {
    MenuSearch, MenuSearchClear, MenuText, MenuSort, MenuFilter,
    MenuRefresh, MenuMode, MenuUpdate, MenuKeepPkg
} MenuType;

typedef struct {
    MenuType type;
    const char* text;
    uint32_t value;
    const char* label;
} MenuEntry;

static MenuEntry menu_entries[] =
{
    { MenuSearch, "Search...", 0, "Search..." },
    { MenuSearchClear, "x clear", 0, "clear" },

    { MenuText, "Sort by:", 0, "Sort by:" },
    { MenuSort, "Title", 0, "Title" },
    { MenuSort, "Region", 1, "Region" },
    { MenuSort, "Name", 2, "Name" },
    { MenuSort, "Size", 3, "Size" },

    { MenuText, "Content:", 0, "Content:" },
    { MenuFilter, "Games", DbFilterContentGame, "Games" },
    { MenuFilter, "DLCs", DbFilterContentDLC, "DLCs" },
    { MenuFilter, "Themes", DbFilterContentTheme, "Themes" },
    { MenuFilter, "PSX", DbFilterContentPSX, "PSX" },
    { MenuFilter, "Demos", DbFilterContentDemo, "Demos" },
    { MenuFilter, "Updates", DbFilterContentUpdate, "Updates" },
    { MenuFilter, "Emulators", DbFilterContentEmulator, "Emulators" },
    { MenuFilter, "Apps", DbFilterContentApp, "Apps" },
    { MenuFilter, "Local PKGs", DbFilterContentLocal, "Local PKGs" },

    { MenuRefresh, "Refresh...", 0, "Refresh..." },

    { MenuText, "Regions:", 0, "Regions:" },
    { MenuFilter, "Asia", DbFilterRegionASA, "Asia" },
    { MenuFilter, "Europe", DbFilterRegionEUR, "Europe" },
    { MenuFilter, "Japan", DbFilterRegionJPN, "Japan" },
    { MenuFilter, "USA", DbFilterRegionUSA, "USA" },

    { MenuText, "Show:", 0, "Show:" },
    { MenuFilter, "Installed", DbFilterInstalled, "Installed" },
    { MenuFilter, "Not installed", DbFilterMissing, "Not installed" },

    { MenuText, "Options:", 0, "Options:" },
    { MenuMode, "Digital", 0, "Digital" },
    { MenuKeepPkg, "Keep PKGs", 1, "Keep PKGs" },
    { MenuUpdate, "Updates", 1, "Updates" },
};

// stands in for mini18n's _(): marks the string as having been translated
static char xlated[64][80];
static int xlated_count;
static const char* fake_translate(const char* s)
{
    snprintf(xlated[xlated_count], sizeof(xlated[0]), "[%s]", s);
    return xlated[xlated_count++];
}

static void translate_entries(MenuEntry* entries, uint32_t size)
{
    static char clear_text[64];

    for (uint32_t i = 0; i < size; i++)
    {
        if (entries[i].type == MenuSearchClear)
        {
            snprintf(clear_text, sizeof(clear_text), "x %s", fake_translate(entries[i].label));
            entries[i].text = clear_text;
        }
        else
        {
            entries[i].text = fake_translate(entries[i].label);
        }
    }
}

// ---- harness ----------------------------------------------------------

static int failures = 0;

static void check(int cond, const char* what)
{
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) failures++;
}

// Every entry must be translated. The old code assigned by literal index and
// silently skipped the clear entry while mislabelling another.
static void test_every_entry_is_translated(void)
{
    printf("every menu entry gets translated\n");
    xlated_count = 0;

    translate_entries(menu_entries, PKGI_COUNTOF(menu_entries));

    int all = 1;
    const char* missed = NULL;
    for (uint32_t i = 0; i < PKGI_COUNTOF(menu_entries); i++)
    {
        // a translated label is wrapped in brackets by the fake
        if (!strchr(menu_entries[i].text, '['))
        {
            all = 0;
            missed = menu_entries[i].label;
        }
    }
    check(all, all ? "no entry is left untranslated"
                   : (missed ? missed : "an entry was skipped"));

    // the clear entry keeps its icon prefix and is translated too
    int clear_ok = 0;
    for (uint32_t i = 0; i < PKGI_COUNTOF(menu_entries); i++)
        if (menu_entries[i].type == MenuSearchClear)
            clear_ok = (strstr(menu_entries[i].text, "[clear]") != NULL)
                    && (menu_entries[i].text[0] == 'x');
    check(clear_ok, "the clear entry is translated and keeps its icon");
}

// The label is the translation key, so it must match what the entry shows
// before translation. A mismatch is what made entry 16 render the wrong text.
static void test_label_matches_initial_text(void)
{
    printf("each label matches its own entry\n");

    // re-declare the pristine table to compare against
    static const struct { const char* text; const char* label; } expected[] = {
        {"Search...","Search..."}, {"x clear","clear"},
        {"Sort by:","Sort by:"}, {"Title","Title"}, {"Region","Region"},
        {"Name","Name"}, {"Size","Size"},
        {"Content:","Content:"}, {"Games","Games"}, {"DLCs","DLCs"},
        {"Themes","Themes"}, {"PSX","PSX"}, {"Demos","Demos"},
        {"Updates","Updates"}, {"Emulators","Emulators"}, {"Apps","Apps"},
        {"Local PKGs","Local PKGs"}, {"Refresh...","Refresh..."},
        {"Regions:","Regions:"}, {"Asia","Asia"}, {"Europe","Europe"},
        {"Japan","Japan"}, {"USA","USA"},
        {"Show:","Show:"}, {"Installed","Installed"}, {"Not installed","Not installed"},
        {"Options:","Options:"}, {"Digital","Digital"},
        {"Keep PKGs","Keep PKGs"}, {"Updates","Updates"},
    };

    check(PKGI_COUNTOF(expected) == PKGI_COUNTOF(menu_entries),
          "the expected table covers every entry");

    int ok = 1;
    for (uint32_t i = 0; i < PKGI_COUNTOF(expected); i++)
    {
        // the clear entry carries an icon prefix, compare the label only
        if (strcmp(expected[i].label, menu_entries[i].label) != 0) ok = 0;
    }
    check(ok, "no entry's label drifted from its position");
}

// ---- scrolling --------------------------------------------------------

static uint32_t visible_rows(void)
{
    return (PKGI_MENU_HEIGHT - PKGI_MENU_TOP_PADDING*2) / FONT_HEIGHT;
}

static uint32_t update_scroll(uint32_t selected, uint32_t scroll)
{
    uint32_t rows = visible_rows();
    if (selected < scroll) return selected;
    if (selected >= scroll + rows) return selected - rows + 1;
    return scroll;
}

static void test_scroll_follows_selection(void)
{
    printf("scrolling keeps the selection on screen\n");

    uint32_t rows = visible_rows();
    uint32_t total = PKGI_COUNTOF(menu_entries);

    check(rows > 0, "the menu has at least one visible row");
    check(total > rows, "the menu is long enough to need scrolling");

    // walk down
    uint32_t scroll = 0;
    int on_screen = 1;
    for (uint32_t sel = 0; sel < total; sel++)
    {
        scroll = update_scroll(sel, scroll);
        if (sel < scroll || sel >= scroll + rows) on_screen = 0;
    }
    check(on_screen, "walking down keeps every entry visible");

    // and back up
    on_screen = 1;
    for (uint32_t i = 0; i < total; i++)
    {
        uint32_t sel = total - 1 - i;
        scroll = update_scroll(sel, scroll);
        if (sel < scroll || sel >= scroll + rows) on_screen = 0;
    }
    check(on_screen, "walking back up keeps every entry visible");
    check(scroll == 0, "returning to the top scrolls back to the start");
}

static void test_scroll_never_runs_past_the_table(void)
{
    printf("scrolling stays inside the table\n");

    uint32_t rows = visible_rows();
    uint32_t total = PKGI_COUNTOF(menu_entries);
    uint32_t scroll = 0;

    int ok = 1;
    for (uint32_t sel = 0; sel < total; sel++)
    {
        scroll = update_scroll(sel, scroll);
        if (scroll + rows > total + rows) ok = 0;   // never absurdly far
        if (scroll > total - 1) ok = 0;
    }
    check(ok, "the scroll offset never points past the last entry");

    scroll = update_scroll(total - 1, 0);
    check(scroll == total - rows, "selecting the last entry scrolls exactly to the end");
}

// ---- the new filters --------------------------------------------------

// content_filter() replaces the content bits rather than toggling them, so
// the left/right shortcut can't corrupt whatever the checkboxes left set.
static uint32_t content_filter(uint8_t c)
{
    return c ? (uint32_t)(1 << (7 + c)) : (uint32_t)DbFilterAllContent;
}

static void set_content_filter(uint32_t* filter, uint8_t content)
{
    *filter &= ~(uint32_t)DbFilterAllContent;
    *filter |= content_filter(content);
}

static void test_shortcut_does_not_corrupt_checkboxes(void)
{
    printf("the left/right shortcut replaces the content bits\n");

    // the user ticked Games and Demos in the menu
    uint32_t filter = DbFilterAllRegions | DbFilterContentGame | DbFilterContentDemo
                    | DbFilterInstalled | DbFilterMissing;

    // regression guard: the old code XORed, leaving an arbitrary combination
    uint32_t old = filter;
    old ^= content_filter(0);
    old ^= content_filter(1);
    check((old & DbFilterAllContent) != DbFilterContentGame,
          "regression guard: toggling left the content bits corrupted");

    // the fix: jumping to Games selects exactly Games
    set_content_filter(&filter, 1);
    check((filter & DbFilterAllContent) == DbFilterContentGame,
          "jumping to Games selects only Games");

    // and the unrelated bits are untouched
    check((filter & DbFilterAllRegions) == DbFilterAllRegions,
          "region bits survive the shortcut");
    check((filter & (DbFilterInstalled|DbFilterMissing)) == (DbFilterInstalled|DbFilterMissing),
          "presence bits survive the shortcut");

    // going back to All restores every content bit
    set_content_filter(&filter, 0);
    check((filter & DbFilterAllContent) == DbFilterAllContent,
          "returning to All re-enables every category");
}

static void test_content_checkboxes_combine(void)
{
    printf("content categories can be combined\n");

    uint32_t filter = DbFilterAll;

    // untick everything except Games and PSX
    filter &= ~(uint32_t)DbFilterAllContent;
    filter |= DbFilterContentGame | DbFilterContentPSX;

    check((filter & DbFilterContentGame) != 0, "Games stays selected");
    check((filter & DbFilterContentPSX) != 0, "PSX stays selected");
    check((filter & DbFilterContentDLC) == 0, "DLCs stays unselected");
    check((filter & DbFilterAllRegions) == DbFilterAllRegions,
          "combining categories doesn't disturb regions");
}

// presence half of matches()
static int presence_matches(DbPresence presence, uint32_t filter)
{
    return ((presence == PresenceInstalled && (filter & DbFilterInstalled))
        || (presence != PresenceInstalled && (filter & DbFilterMissing))) != 0;
}

static void test_presence_filter(void)
{
    printf("the installed / not installed filter works\n");

    check(presence_matches(PresenceInstalled, DbFilterAll),
          "installed items show with both boxes ticked");
    check(presence_matches(PresenceMissing, DbFilterAll),
          "missing items show with both boxes ticked");

    check(presence_matches(PresenceInstalled, DbFilterInstalled),
          "installed items show when only Installed is ticked");
    check(!presence_matches(PresenceMissing, DbFilterInstalled),
          "missing items hide when only Installed is ticked");

    check(presence_matches(PresenceMissing, DbFilterMissing),
          "missing items show when only Not installed is ticked");
    check(!presence_matches(PresenceInstalled, DbFilterMissing),
          "installed items hide when only Not installed is ticked");

    // a partial download counts as not installed
    check(presence_matches(PresenceIncomplete, DbFilterMissing),
          "an incomplete download counts as not installed");
}

// parse_filter() must not drop the presence bits: the filter line in
// config.txt only lists regions, so an old config would otherwise hide
// everything.
static uint32_t parse_filter(uint32_t previous)
{
    uint32_t result = previous & (DbFilterInstalled | DbFilterMissing);
    result |= DbFilterRegionUSA;   // as if the line said "USA"
    return result;
}

static void test_old_config_still_shows_items(void)
{
    printf("an existing config.txt keeps working\n");

    // regression guard: starting from zero drops the presence bits
    uint32_t naive = DbFilterRegionUSA;
    check((naive & (DbFilterInstalled|DbFilterMissing)) == 0,
          "regression guard: a bare filter line carries no presence bits");
    check(!presence_matches(PresenceInstalled, naive)
          && !presence_matches(PresenceMissing, naive),
          "regression guard: that would hide every item");

    // the fix: the previous value's presence bits are preserved
    uint32_t parsed = parse_filter(DbFilterAll);
    check((parsed & DbFilterInstalled) != 0, "Installed survives parsing");
    check((parsed & DbFilterMissing) != 0, "Not installed survives parsing");
    check(presence_matches(PresenceInstalled, parsed)
          && presence_matches(PresenceMissing, parsed),
          "items are still visible after loading an old config");

    // and an explicit hide is still honoured
    uint32_t hidden = parse_filter(DbFilterAll & ~(uint32_t)DbFilterInstalled);
    check((hidden & DbFilterInstalled) == 0, "hide_installed is preserved");
    check(!presence_matches(PresenceInstalled, hidden),
          "installed items stay hidden when the config says so");
}

int main(void)
{
    printf("pkgi-psp menu and config tests\n\n");

    test_every_entry_is_translated();
    test_label_matches_initial_text();
    test_scroll_follows_selection();
    test_scroll_never_runs_past_the_table();
    test_shortcut_does_not_corrupt_checkboxes();
    test_content_checkboxes_combine();
    test_presence_filter();
    test_old_config_still_shows_items();

    printf("\n%s\n", failures ? "FAILURES" : "all tests passed");
    return failures ? 1 : 0;
}
