# 第三方来源与使用边界

- 地形数据来自 [Mapzen Terrain Tiles](https://registry.opendata.aws/terrain-tiles/)，项目截取珠峰区域并生成网格、积雪与光照资源。[数据署名说明](https://github.com/tilezen/joerd/blob/master/docs/attribution.md)
  
  Global GMTED2010 and SRTM terrain data courtesy of the U.S. Geological Survey.
- 天气数据由 [Open-Meteo](https://open-meteo.com/) 提供，依据 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 使用。板端解析并格式化海拔对应的天气模型结果。免费接口仅限非商业用途，另见[服务条款](https://open-meteo.com/en/terms)。项目授权不包括第三方商业服务。
- 界面字形使用 Adobe Source Han Sans CN Medium 1.000。Copyright © 2014 Adobe Systems Incorporated. All Rights Reserved. 该字体文件的内嵌许可为 [Apache License 2.0](docs/Apache-2.0.txt)。本仓库仅包含由 labels.cjs 光栅化、裁切与量化的字条，不含字体文件。其他版本以各自的字体许可为准。
- 构建时由 ESP-IDF 组件管理器读取 dependencies.lock 获取依赖。[ESP-IDF](https://github.com/espressif/esp-idf)、[CO5300 驱动](https://components.espressif.com/components/espressif/esp_lcd_co5300)、[cmake_utilities](https://components.espressif.com/components/espressif/cmake_utilities) 及其依赖分别遵循各自许可。[cJSON 许可](docs/cJSON-license.txt)。分发编译产物时还需保留实际链接组件要求的声明。
