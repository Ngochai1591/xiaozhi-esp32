# Runs before components' CMakeLists, so esp_ipa sees the extra image tunings.
# Guition JC4880P443: its OV02C10 camera is not in esp_cam_sensor, so the board ships its own tuning.
if(CONFIG_BOARD_TYPE_GUITION_JC4880P443)
    if(CONFIG_ESP32P4_SELECTS_REV_LESS_V3)
        idf_build_set_property(ESP_IPA_JSON_CONFIG_FILE_PATH "${CMAKE_CURRENT_LIST_DIR}/boards/guition/jc4880p443/ipa/ov02c10_p4_eco4.json" APPEND)
    else()
        idf_build_set_property(ESP_IPA_JSON_CONFIG_FILE_PATH "${CMAKE_CURRENT_LIST_DIR}/boards/guition/jc4880p443/ipa/ov02c10_p4_eco5.json" APPEND)
    endif()
endif()
