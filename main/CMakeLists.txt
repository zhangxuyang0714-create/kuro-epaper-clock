idf_component_register(SRCS "main.c" "kuro_app.c"
                       INCLUDE_DIRS "."
                       REQUIRES board_bsp power_manager time_service gfx_1bit kuro_assets ui settings maintenance)
