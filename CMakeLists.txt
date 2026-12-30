cmake_minimum_required(VERSION 3.16)

# ESP-IDF가 이 디렉터리를 컴포넌트로 읽을 때에는 등록 설정만 처리합니다.
# 의존성 탐색 단계와 실제 컴포넌트 빌드 단계 모두 COMPONENT_DIR을 제공합니다.
if(DEFINED COMPONENT_DIR)
    idf_component_register(
        # K_COMMAND로 등록하는 파일은 직접 참조하는 곳이 없어, 이 옵션이 없으면 링크에서 빠집니다.
        WHOLE_ARCHIVE
        SRCS
            "K-Drone/KMain.cpp"
            "K-Drone/App/Src/KApp.cpp"
            "K-Drone/Commands/Src/KNetCmd.cpp"
            "K-Drone/Commands/Src/KSysCmd.cpp"
            "K-Drone/Drivers/Src/KLightSensor.cpp"
            "K-Drone/Drivers/Src/KIrControl.cpp"
            "K-Drone/Managers/Src/KCameraManager.cpp"
            "K-Drone/Tasks/Src/KTask.cpp"
            "K-Drone/Tasks/Src/KCameraTask.cpp"
            "K-Drone/Tasks/Src/KNetworkTask.cpp"
            "K-Drone/Utils/Src/KCmd.cpp"
            "K-Drone/Managers/Src/KNetworkManager.cpp"
        INCLUDE_DIRS
            "K-Drone/App/Inc"
            "K-Drone/Drivers/Inc"
            "K-Drone/Managers/Inc"
            "K-Drone/System/Inc"
            "K-Drone/Tasks/Inc"
            "K-Drone/Utils/Inc"
        REQUIRES
            espressif__esp32-camera
            freertos
            esp_event
            esp_netif
            esp_wifi
            lwip
            esp_driver_i2c
            esp_pm
        PRIV_REQUIRES
            nvs_flash
            esp_timer
            esp_driver_gpio
    )

    # C 소스에는 영향을 주지 않고 이 컴포넌트의 C++ 소스에만 C++20을 적용합니다.
    target_compile_options(${COMPONENT_LIB} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:-std=c++20>"
    )
    # C++ 표준 헤더와 <unistd.h>는 각 파일에서 include하지 않고 여기에 모아 미리 컴파일합니다(PCH).
    target_precompile_headers(${COMPONENT_LIB} PRIVATE
        <algorithm>
        <array>
        <atomic>
        <cctype>
        <cerrno>
        <charconv>
        <cinttypes>
        <cstdarg>
        <cstddef>
        <cstdint>
        <cstdio>
        <cstring>
        <optional>
        <string_view>
        <type_traits>
        <unistd.h>
    )
    # esp32-camera 2.1.9의 수신 일시 정지/재개 함수는 private HAL에 있습니다.
    # TODO: 카메라 컴포넌트 갱신 시 cam_stop/cam_start 동작을 다시 확인합니다.
    idf_component_get_property(camera_component_dir espressif__esp32-camera COMPONENT_DIR)
    target_include_directories(${COMPONENT_LIB} PRIVATE
        "${camera_component_dir}/driver/private_include"
    )
    return()
endif()

# 프로젝트 루트를 애플리케이션 컴포넌트로도 등록하여 CMake 파일을 하나로 유지합니다.
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}")

# ESP-IDF 환경 없이(예: CMake Tools + MinGW) configure하면 원인을 바로 알 수 있도록 막습니다.
if(NOT DEFINED ENV{IDF_PATH})
    message(FATAL_ERROR
        "IDF_PATH가 설정되지 않았습니다. 이 프로젝트는 ESP-IDF 전용입니다.\n"
        "  - VS Code: ESP-IDF 확장의 Build 버튼 사용 (CMake Tools 사용 금지)\n"
        "  - 터미널: ESP-IDF PowerShell에서 'idf.py build'")
endif()

include("$ENV{IDF_PATH}/tools/cmake/project.cmake")
project(esp32_cam_capture)
