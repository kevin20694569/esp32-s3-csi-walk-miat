# 不依賴 ESP-IDF，硬體操作都經由 hal.h。
idf_component_register(SRC_DIRS "controller" "actions"
                       INCLUDE_DIRS "include" "controller")
