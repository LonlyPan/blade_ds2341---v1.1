set(UI_DIR ./ui)
file(GLOB_RECURSE UI_SRCS ${UI_DIR}/*.c ${UI_DIR}/*.cpp) 

idf_component_register(SRCS "hello_world_main.cpp" "bsp.c" "ds2431.c" ${UI_SRCS}
                       PRIV_REQUIRES spi_flash
                       INCLUDE_DIRS "" ${UI_DIR})

add_compile_definitions (LV_LVGL_H_INCLUDE_SIMPLE)
