cmake_minimum_required(VERSION 3.19)

# SDK가 부트로더 프로젝트를 구성할 때에도 이 파일을 포함합니다.
if(BOOTLOADER_BUILD)
    function(Configure_bootloader_sources)
        idf_component_get_property(bootloaderMainLib main COMPONENT_LIB)
        target_sources(${bootloaderMainLib} PRIVATE
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/K-Drone/Bootloader/Src/KBootloaderHooks.cpp"
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/K-Drone/Bootloader/Src/KPartitionTable.cpp"
        )
        target_include_directories(${bootloaderMainLib} PRIVATE
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/K-Drone/Bootloader/Inc"
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/K-Drone/System/Inc"
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/K-Drone/Utils/Inc"
        )
    endfunction()

    # SDK의 main 컴포넌트 생성이 끝난 뒤 사용자 부트로더 소스를 추가합니다.
    cmake_language(DEFER CALL Configure_bootloader_sources)
    return()
endif()

# 이 루트 디렉터리를 앱 컴포넌트로 읽는 단계입니다.
if(DEFINED COMPONENT_DIR)
    idf_component_register(
        SRCS "K-Drone/App/Src/KMain.cpp"
        INCLUDE_DIRS
            "K-Drone/System/Inc"
            "K-Drone/Utils/Inc"
        PRIV_REQUIRES esp_driver_gpio
    )
    return()
endif()

# 앱 프로젝트 진입점입니다. 소스 등록도 이 파일에서 처리합니다.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}")
get_filename_component(projectComponentName "${CMAKE_CURRENT_LIST_DIR}" NAME)
set(COMPONENTS "${projectComponentName}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(EXTRA_CMAKE_ARGS
    "-DCMAKE_PROJECT_bootloader_INCLUDE=${CMAKE_CURRENT_LIST_FILE}" APPEND)
project(tokay_bootloader_step1)
