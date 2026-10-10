#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_START_PAGE = 1,
    SCREEN_ID_MAIN = 2,
    SCREEN_ID_WRITE_PAGE = 3,
    SCREEN_ID_READ_PAGE = 4,
    _SCREEN_ID_LAST = 4
};

typedef struct _objects_t {
    lv_obj_t *start_page;
    lv_obj_t *main;
    lv_obj_t *write_page;
    lv_obj_t *read_page;
    lv_obj_t *obj0;
    lv_obj_t *write;
    lv_obj_t *set;
    lv_obj_t *obj1;
    lv_obj_t *write_page_id_label;
    lv_obj_t *write_page_status_label;
    lv_obj_t *obj2;
    lv_obj_t *read_page_id_label;
    lv_obj_t *obj3;
    lv_obj_t *read_page_status_label;
    lv_obj_t *obj4;
} objects_t;

extern objects_t objects;

void create_screen_start_page();
void tick_screen_start_page();

void create_screen_main();
void tick_screen_main();

void create_screen_write_page();
void tick_screen_write_page();

void create_screen_read_page();
void tick_screen_read_page();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

// Groups

typedef struct _groups_t {
    lv_group_t *group1;
} groups_t;

extern groups_t groups;

void ui_create_groups();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/