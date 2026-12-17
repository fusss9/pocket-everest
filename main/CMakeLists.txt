# [INPUT]: 触摸、峰顶 HUD、六轴、个人视角与方向校准、V17 姿态外推、Wi-Fi 六轴配对、联网天气、实时时钟、内嵌网格、云雾蒙版、双层云场、旗云与近脊留雪、四季曝光、PPA 异步换序、程序化内壁和两张材质
# [OUTPUT]: HiFi 珠峰组件。公开构建排除本机配对密钥。
# [POS]: 使用本目录的 HiFi 引脚表，无需上游工程
# [PROTOCOL]: Update this header on change, then check AGENTS.md
idf_component_register(SRCS "main.c" "clock.c" "summit_net.c" "imu_wifi.c" "display.c" "motion.c" "pose.c" "lead.c" "personal.c" "personal_draw.c" "mesh.c" "day.c" "summit_wind.c" "hud.c" "summit.c" "views.c" "level.c"
    EMBED_FILES "day_mesh.bin" "day_fog.bin" "day_banks.bin" "day_light.bin" "day_wind.bin" "day_plume.bin" "day_ledge.jpg"
    REQUIRES esp_driver_usb_serial_jtag esp_driver_gpio esp_driver_i2c esp_driver_spi esp_driver_jpeg esp_driver_ppa
             esp_lcd esp_lcd_co5300 esp_timer nvs_flash esp_http_client esp_wifi esp_event esp_netif mbedtls lwip esp_hw_support)
target_compile_definitions(${COMPONENT_LIB} PRIVATE CONFIG_BOARD_HIFI_S31=1 EVEREST_DAY=1 HIFI_DOUBLE_TE=1)
set_source_files_properties(mesh.c day.c summit_wind.c PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math")

target_compile_definitions(${COMPONENT_LIB} PRIVATE EVEREST_PUBLIC=1)
