// ESP32-S3 펌웨어 CI. ESP-IDF는 Jenkins 이미지에 설치되어 있다 (Pi5-JenkinsServer Dockerfile의 IDF_VERSION).
// kdrone* 함수는 Pi5-JenkinsServer의 vars/에 있다.
@Library('kdrone') _

pipeline {
    agent any
    options {
        disableConcurrentBuilds()
        buildDiscarder(logRotator(numToKeepStr: '20'))
        timeout(time: 15, unit: 'MINUTES')
    }
    stages {
        stage('Build Debug') {
            steps {
                kdroneNotify 'ESP32-Firmware', 'started'
                // Debug와 Release 출력을 모두 모아 경고를 기록한다. 여기서 한 번만 비운다.
                writeFile file: 'build.log', text: ''
                idfBuild('build-debug', 'sdkconfig.defaults')
            }
        }
        stage('Build Release') {
            steps {
                // sdkconfig.release를 공통 설정 위에 겹쳐 -O2, WARN 로그, 패닉 시 리부트로 빌드한다.
                idfBuild('build-release', 'sdkconfig.defaults;sdkconfig.release')
            }
        }
    }
    post {
        // ESP-IDF 자체(/opt/esp)의 경고는 우리가 고칠 수 없으니 뺀다.
        always  { kdroneWarnings excludes: ['/opt/esp/.*'] }
        success {
            archiveArtifacts artifacts: ['build-debug', 'build-release'].collect { dir ->
                "${dir}/*.bin,${dir}/*.elf,${dir}/bootloader/bootloader.bin," +
                "${dir}/partition_table/partition-table.bin,${dir}/flasher_args.json"
            }.join(','), fingerprint: true
        }
        cleanup { kdroneNotify 'ESP32-Firmware' }
    }
}

// 모드별로 빌드 폴더와 sdkconfig를 분리해 서로 섞이지 않게 한다.
// 작업 폴더는 빌드 사이에 남으므로 sdkconfig를 지워 매번 SDKCONFIG_DEFAULTS로부터 새로 만든다.
def idfBuild(String buildDir, String defaults) {
    kdroneSh """
        . "\$IDF_PATH/export.sh" > /dev/null
        rm -f ${buildDir}/sdkconfig
        idf.py -B ${buildDir} \\
            -D IDF_TARGET=esp32s3 \\
            -D SDKCONFIG=${buildDir}/sdkconfig \\
            -D 'SDKCONFIG_DEFAULTS=${defaults}' \\
            build
    """
}