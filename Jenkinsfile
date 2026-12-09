// ESP32-S3 펌웨어 CI
// Jenkins 에이전트에 Docker가 있어야 합니다 (Docker Pipeline 플러그인 필요).
// ESP-IDF 툴체인은 Espressif 공식 이미지를 사용하므로 에이전트에 따로 설치할 필요가 없습니다.
pipeline {
    agent {
        docker {
            // 로컬 개발 환경과 같은 버전으로 맞춥니다.
            image 'espressif/idf:v5.5.6'
            // Jenkins는 호스트 UID로 컨테이너를 실행하므로 쓰기 가능한 HOME을 지정합니다.
            args '-e HOME=/tmp'
        }
    }

    options {
        disableConcurrentBuilds()
        buildDiscarder(logRotator(numToKeepStr: '20'))
    }

    stages {
        stage('Build Debug') {
            steps {
                idfBuild('build-debug', 'sdkconfig.defaults')
            }
        }
        stage('Build Release') {
            steps {
                // sdkconfig.release를 공통 설정 위에 겹쳐 -O2, WARN 로그, 패닉 시 리부트로 빌드합니다.
                idfBuild('build-release', 'sdkconfig.defaults;sdkconfig.release')
            }
        }
    }

    post {
        success {
            archiveArtifacts artifacts: ['build-debug', 'build-release'].collect { dir ->
                "${dir}/*.bin,${dir}/*.elf,${dir}/bootloader/bootloader.bin," +
                "${dir}/partition_table/partition-table.bin,${dir}/flasher_args.json"
            }.join(','), fingerprint: true
        }
    }
}

// 모드별로 빌드 폴더와 sdkconfig를 분리해 서로 섞이지 않게 합니다.
// sdkconfig는 커밋하지 않으므로 매번 SDKCONFIG_DEFAULTS로부터 새로 생성됩니다.
def idfBuild(String buildDir, String defaults) {
    sh """
        set -e
        # Jenkins가 이미지 entrypoint를 건너뛰므로 ESP-IDF 환경을 직접 활성화합니다.
        . "\$IDF_PATH/export.sh" > /dev/null
        git config --global --add safe.directory '*'

        idf.py -B ${buildDir} \\
            -D IDF_TARGET=esp32s3 \\
            -D SDKCONFIG=${buildDir}/sdkconfig \\
            -D 'SDKCONFIG_DEFAULTS=${defaults}' \\
            build
    """
}
