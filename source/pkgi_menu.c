#include <mini18n.h>
#include "pkgi_menu.h"
#include "pkgi_config.h"
#include "pkgi_style.h"
#include "pkgi.h"

static int menu_search_clear;

static Config   menu_config;
static uint32_t menu_selected;
static int      menu_allow_refresh;

static MenuResult menu_result;

static int32_t menu_width;
static int32_t menu_delta;
static int32_t pkgi_menu_width = 0;
static uint32_t menu_scroll;   // first entry drawn, for scrolling

typedef enum {
    MenuSearch,
    MenuSearchClear,
    MenuText,
    MenuSort,
    MenuFilter,
    MenuRefresh,
    MenuMode,
    MenuUpdate,
    MenuKeepPkg
} MenuType;

typedef struct {
    MenuType type;
    const char* text;
    uint32_t value;
    const char* label;   // translation key, also the untranslated text
} MenuEntry;

static MenuEntry menu_entries[] =
{
    { MenuSearch, "Search...", 0, "Search..." },
    { MenuSearchClear, PKGI_UTF8_CLEAR " clear", 0, "clear" },

    { MenuText, "Sort by:", 0, "Sort by:" },
    { MenuSort, "Title", SortByTitle, "Title" },
    { MenuSort, "Region", SortByRegion, "Region" },
    { MenuSort, "Name", SortByName, "Name" },
    { MenuSort, "Size", SortBySize, "Size" },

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

static MenuEntry format_entries[] = 
{
    { MenuMode, "Digital", 0, "Digital" },
    { MenuMode, "ISO", 1, "ISO" },
    { MenuMode, "CSO", 2, "CSO" }
};

int pkgi_menu_is_open(void)
{
    return menu_width != 0;
}

MenuResult pkgi_menu_result()
{
    return menu_result;
}

void pkgi_menu_get(Config* config)
{
    *config = menu_config;
}

static void translate_entries(MenuEntry* entries, uint32_t size)
{
    static char clear_text[64];

    for (uint32_t i = 0; i < size; i++)
    {
        if (entries[i].type == MenuSearchClear)
        {
            pkgi_snprintf(clear_text, sizeof(clear_text), PKGI_UTF8_CLEAR " %s", _(entries[i].label));
            entries[i].text = clear_text;
        }
        else
        {
            entries[i].text = _(entries[i].label);
        }
    }
}

static void set_max_width(const MenuEntry* entries, int size)
{
    for (int j, i = 0; i < size; i++)
    {
        if ((j = pkgi_text_width(entries[i].text) + PKGI_MENU_LEFT_PADDING*2) > pkgi_menu_width)
            pkgi_menu_width = j;
    }
}

void pkgi_menu_start(int search_clear, const Config* config)
{
    menu_search_clear = search_clear;
    menu_width = 1;
    menu_delta = 1;
    menu_config = *config;
    menu_allow_refresh = config->allow_refresh;

    menu_scroll = 0;

    translate_entries(menu_entries, PKGI_COUNTOF(menu_entries));
    translate_entries(format_entries, PKGI_COUNTOF(format_entries));

    if (pkgi_menu_width)
        return;

    pkgi_menu_width = PKGI_MENU_WIDTH;
    set_max_width(menu_entries, PKGI_COUNTOF(menu_entries));
}

int pkgi_do_menu(pkgi_input* input)
{
    if (menu_delta != 0)
    {
        menu_width += menu_delta * (int32_t)(input->delta * PKGI_ANIMATION_SPEED/ 3000);

        if (menu_delta < 0 && menu_width <= 0)
        {
            menu_width = 0;
            menu_delta = 0;
            return 0;
        }
        else if (menu_delta > 0 && menu_width >= pkgi_menu_width)
        {
            menu_width = pkgi_menu_width;
            menu_delta = 0;
        }
    }

    if (menu_width != 0)
    {
        pkgi_draw_fill_rect_z(PKGI_SCREEN_WIDTH - (menu_width + PKGI_MAIN_HMARGIN), PKGI_MAIN_VMARGIN, PKGI_MENU_Z, menu_width, PKGI_MENU_HEIGHT, PKGI_COLOR_MENU_BACKGROUND);
        pkgi_draw_rect_z(PKGI_SCREEN_WIDTH - (menu_width + PKGI_MAIN_HMARGIN), PKGI_MAIN_VMARGIN, PKGI_MENU_Z, menu_width, PKGI_MENU_HEIGHT, PKGI_COLOR_MENU_BORDER);
    }

    if (input->active & PKGI_BUTTON_UP)
    {
        do {
            if (menu_selected == 0)
            {
                menu_selected = PKGI_COUNTOF(menu_entries) - 1;
            }
            else
            {
                menu_selected--;
            }
        } while (menu_entries[menu_selected].type == MenuText
            || (menu_entries[menu_selected].type == MenuSearchClear && !menu_search_clear)
            || (menu_entries[menu_selected].type == MenuRefresh && !menu_allow_refresh));
    }

    if (input->active & PKGI_BUTTON_DOWN)
    {
        do {
            if (menu_selected == PKGI_COUNTOF(menu_entries) - 1)
            {
                menu_selected = 0;
            }
            else
            {
                menu_selected++;
            }
        } while (menu_entries[menu_selected].type == MenuText
            || (menu_entries[menu_selected].type == MenuSearchClear && !menu_search_clear)
            || (menu_entries[menu_selected].type == MenuRefresh && !menu_allow_refresh));
    }

    if (input->pressed & pkgi_cancel_button())
    {
        menu_result = MenuResultCancel;
        menu_delta = -1;
        return 1;
    }
    else if (input->pressed & PKGI_BUTTON_T)
    {
        menu_result = MenuResultAccept;
        menu_delta = -1;
        return 1;
    }
    else if (input->pressed & pkgi_ok_button())
    {
        MenuType type = menu_entries[menu_selected].type;
        if (type == MenuSearch)
        {
            menu_result = MenuResultSearch;
            menu_delta = -1;
            return 1;
        }
        if (type == MenuSearchClear)
        {
            menu_selected--;
            menu_result = MenuResultSearchClear;
            menu_delta = -1;
            return 1;
        }
        else if (type == MenuRefresh)
        {
            menu_result = MenuResultRefresh;
            menu_delta = -1;
            return 1;
        }
        else if (type == MenuSort)
        {
            DbSort value = (DbSort)menu_entries[menu_selected].value;
            if (menu_config.sort == value)
            {
                menu_config.order = menu_config.order == SortAscending ? SortDescending : SortAscending;
            }
            else
            {
                menu_config.sort = value;
            }
        }
        else if (type == MenuFilter)
        {
            menu_config.filter ^= menu_entries[menu_selected].value;
        }
        else if (type == MenuMode)
        {
            menu_config.install_mode_iso++;
            if (menu_config.install_mode_iso == PKGI_COUNTOF(format_entries))
                menu_config.install_mode_iso = 0;
        }
        else if (type == MenuKeepPkg)
        {
            menu_config.keep_pkg ^= menu_entries[menu_selected].value;
        }
        else if (type == MenuUpdate)
        {
            menu_config.version_check ^= menu_entries[menu_selected].value;
        }
    }

    if (menu_width != pkgi_menu_width)
    {
        return 1;
    }

    int font_height = pkgi_text_height("M");
    // one row short of the exact fit, headings take half a row of spacing
    uint32_t visible_rows = (PKGI_MENU_HEIGHT - PKGI_MENU_TOP_PADDING*2) / font_height - 1;

    if (menu_selected < menu_scroll)
    {
        menu_scroll = menu_selected;
    }
    else if (menu_selected >= menu_scroll + visible_rows)
    {
        menu_scroll = menu_selected - visible_rows + 1;
    }

    int y = PKGI_MENU_TOP_PADDING;
    for (uint32_t i = menu_scroll; i < PKGI_COUNTOF(menu_entries); i++)
    {
        const MenuEntry* entry = menu_entries + i;

        if (y + font_height > PKGI_MENU_HEIGHT - PKGI_MENU_TOP_PADDING)
        {
            break;
        }

        MenuType type = entry->type;
        if (type == MenuSearchClear && !menu_search_clear)
        {
            continue;
        }
        else if (type == MenuRefresh && !menu_allow_refresh)
        {
            continue;
        }

        // breathing room above each heading, but not at the top of the view
        if (type == MenuText && i > menu_scroll)
        {
            y += font_height / 2;

            if (y + font_height > PKGI_MENU_HEIGHT - PKGI_MENU_TOP_PADDING)
            {
                break;
            }
        }

        int x = PKGI_SCREEN_WIDTH - (pkgi_menu_width + PKGI_MAIN_HMARGIN) + PKGI_MENU_LEFT_PADDING;

        char text[64];
        if (type == MenuSearch || type == MenuSearchClear || type == MenuText || type == MenuRefresh)
        {
            pkgi_strncpy(text, sizeof(text), entry->text);
        }
        else if (type == MenuSort)
        {
            if (menu_config.sort == (DbSort)entry->value)
            {
                pkgi_snprintf(text, sizeof(text), "%s %s",
                    menu_config.order == SortAscending ? PKGI_UTF8_SORT_ASC : PKGI_UTF8_SORT_DESC,
                    entry->text);
            }
            else
            {
                x += pkgi_text_width(PKGI_UTF8_SORT_ASC " ");
                pkgi_strncpy(text, sizeof(text), entry->text);
            }
        }
        else if (type == MenuFilter)
        {
            pkgi_snprintf(text, sizeof(text), "%s %s",
                menu_config.filter & entry->value ? PKGI_UTF8_CHECK_ON : PKGI_UTF8_CHECK_OFF,
                entry->text);
        }
        else if (type == MenuMode)
        {
            pkgi_snprintf(text, sizeof(text), PKGI_UTF8_CLEAR " %s", format_entries[menu_config.install_mode_iso].text);
        }
        else if (type == MenuKeepPkg)
        {
            pkgi_snprintf(text, sizeof(text), "%s %s",
                menu_config.keep_pkg == entry->value ? PKGI_UTF8_CHECK_ON : PKGI_UTF8_CHECK_OFF, entry->text);            
        }
        else if (type == MenuUpdate)
        {
            pkgi_snprintf(text, sizeof(text), "%s %s",
                menu_config.version_check == entry->value ? PKGI_UTF8_CHECK_ON : PKGI_UTF8_CHECK_OFF, entry->text);            
        }
        
        if (menu_selected == i)
        {
            pkgi_draw_fill_rect_z(PKGI_SCREEN_WIDTH - (pkgi_menu_width + PKGI_MAIN_HMARGIN/2), y, PKGI_MENU_Z, pkgi_menu_width - PKGI_MAIN_HMARGIN, font_height, PKGI_COLOR(20, 20, 20));
        }
        pkgi_draw_text_z(x, y, PKGI_MENU_TEXT_Z, PKGI_COLOR_TEXT_MENU, text);

        y += font_height;
    }

    return 1;
}
