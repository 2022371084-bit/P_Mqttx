cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# ⚠️ Quita el modo minimal build (esto desactiva la exclusión de SPIFFS)
# idf_build_set_property(MINIMAL_BUILD ON)

project(mqttx)

# Crear imagen SPIFFS desde la carpeta "spiffs" hacia la partición "storage"
spiffs_create_partition_image(storage spiffs FLASH_IN_PROJECT)
