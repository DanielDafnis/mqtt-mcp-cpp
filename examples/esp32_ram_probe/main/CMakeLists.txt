# SPDX-License-Identifier: Apache-2.0
# "mqtt-mcp-cpp" is the repository's directory name; see idf_component.yml if your clone is named differently.
# ESP-IDF 6 split the "driver" component; GPIO is esp_driver_gpio there.
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    set(gpio_component esp_driver_gpio)
else()
    set(gpio_component driver)
endif()
idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES mqtt-mcp-cpp mqtt esp_wifi esp_netif esp_event esp_timer nvs_flash ${gpio_component}
)
