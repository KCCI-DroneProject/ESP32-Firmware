// ESP-IDF는 Jenkins 이미지에 설치되어 있다 (Pi5-JenkinsServer Dockerfile의 IDF_VERSION).
// 단계 구성, 빌드 시점, 알림은 Pi5-JenkinsServer의 vars/kdronePipeline.groovy가 정한다.
@Library('kdrone') _

// 모드별로 빌드 폴더와 sdkconfig를 분리한다. 빌드 폴더를 매번 지우므로 sdkconfig는 SDKCONFIG_DEFAULTS로부터 새로 만들어진다.
def idfBuild(String buildDir, String defaults) {
    return """
        . "\$IDF_PATH/export.sh" > /dev/null
        idf.py -B ${buildDir} \\
            -D IDF_TARGET=esp32s3 \\
            -D SDKCONFIG=${buildDir}/sdkconfig \\
            -D 'SDKCONFIG_DEFAULTS=${defaults}' \\
            build
    """
}

kdronePipeline(
    project: 'ESP32-Firmware',
    clean: ['build-debug', 'build-release'],
    debug: idfBuild('build-debug', 'sdkconfig.defaults'),
    // sdkconfig.release를 공통 설정 위에 겹쳐 -O2, WARN 로그, 패닉 시 리부트로 빌드한다.
    release: idfBuild('build-release', 'sdkconfig.defaults;sdkconfig.release'),
    artifacts: ['build-debug', 'build-release'].collect { dir ->
        "${dir}/*.bin,${dir}/*.elf,${dir}/bootloader/bootloader.bin," +
        "${dir}/partition_table/partition-table.bin,${dir}/flasher_args.json"
    }.join(','),
    // ESP-IDF 자체(/opt/esp)의 경고는 우리가 고칠 수 없으니 뺀다.
    warningExcludes: ['/opt/esp/.*']
)