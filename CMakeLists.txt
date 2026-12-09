cmake_minimum_required(VERSION 3.16)

# ESP-IDF가 이 디렉터리를 컴포넌트로 읽을 때에는 등록 설정만 처리합니다.
# 의존성 탐색 단계와 실제 컴포넌트 빌드 단계 모두 COMPONENT_DIR을 제공합니다.
if(DEFINED COMPONENT_DIR)
    idf_component_register(
        SRCS
            "app_main.cpp"
            "Src/managers/KCameraManager.cpp"
            "Src/tasks/KCameraTask.cpp"
            "Src/tasks/KNetworkTask.cpp"
            "Src/managers/KNetworkManager.cpp"
        INCLUDE_DIRS
            "Inc"
            "Inc/managers"
            "Inc/tasks"
        REQUIRES
            espressif__esp32-camera
            freertos
            esp_event
            esp_netif
            esp_wifi
            lwip
        PRIV_REQUIRES
            nvs_flash
            esp_timer
            esp_driver_gpio
    )

    # C 소스에는 영향을 주지 않고 이 컴포넌트의 C++ 소스에만 C++17을 적용합니다.
    target_compile_options(${COMPONENT_LIB} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:-std=c++17>"
    )
    return()
endif()

# 프로젝트 루트를 애플리케이션 컴포넌트로도 등록하여 CMake 파일을 하나로 유지합니다.
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}")
include("$ENV{IDF_PATH}/tools/cmake/project.cmake")
project(esp32_cam_capture)
