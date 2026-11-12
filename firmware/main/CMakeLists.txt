# SPDX-License-Identifier: LGPL-3.0-or-later
set(ODID_SOURCE_DIR "$ENV{ODID_SOURCE_DIR}")
if(NOT EXISTS "${ODID_SOURCE_DIR}/opendroneid.c")
    message(FATAL_ERROR "ODID_SOURCE_DIR must point to pinned opendroneid-core-c/libopendroneid")
endif()
idf_component_register(SRCS "receiver.c" "rid_frames.c"
    "${ODID_SOURCE_DIR}/opendroneid.c" "${ODID_SOURCE_DIR}/wifi.c"
    INCLUDE_DIRS "." "${ODID_SOURCE_DIR}"
    REQUIRES bt nvs_flash esp_wifi esp_event esp_timer)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ODID_DISABLE_PRINTF)
