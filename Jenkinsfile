// ESP32-S3 펌웨어 CI
// ESP-IDF는 Jenkins 이미지에 설치되어 있습니다 (Pi5-JenkinsServer Dockerfile의 IDF_VERSION).
pipeline {
    agent any

    environment {
        SLACKBOT_URL = 'http://10.10.16.76:8080'
        PROJECT = 'ESP32-Firmware'   // 알림 제목에 보이는 이름
    }

    options {
        disableConcurrentBuilds()
        buildDiscarder(logRotator(numToKeepStr: '20'))
        timeout(time: 30, unit: 'MINUTES')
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
        // cleanup은 success보다 나중에 실행되므로 산출물 보관 실패까지 반영된 결과를 알립니다.
        cleanup {
            // currentBuild는 Groovy 값이라 환경 변수로 넘깁니다.
            // sh는 ''' 문자열로 써서 Groovy가 아닌 셸이 변수를 풀게 합니다. (토큰이 Groovy 문자열에 섞이지 않음)
            withEnv(["BUILD_STATUS=${currentBuild.currentResult}"]) {
                withCredentials([string(credentialsId: 'slackbot-notify-token', variable: 'NOTIFY_TOKEN')]) {
                    sh '''
                        jq -n --arg status "$BUILD_STATUS" --arg project "$PROJECT" --arg branch "${GIT_BRANCH:-}" \
                              --arg commit "${GIT_COMMIT:-}" --arg repo "${GIT_URL:-}" --arg url "$BUILD_URL" \
                              '{type:"build", status:($status|ascii_downcase), project:$project, branch:$branch, commit:$commit, repo:$repo, url:$url}' |
                        curl -fsS -X POST "$SLACKBOT_URL/notify" \
                             -H "Authorization: Bearer $NOTIFY_TOKEN" \
                             -H "Content-Type: application/json" \
                             --data-binary @- || echo "Slack 알림 전송 실패 (빌드 결과에는 영향 없음)"
                    '''
                }
            }
        }
    }
}

// 모드별로 빌드 폴더와 sdkconfig를 분리해 서로 섞이지 않게 합니다.
// 작업 폴더는 빌드 사이에 남으므로 sdkconfig를 지워 매번 SDKCONFIG_DEFAULTS로부터 새로 만듭니다.
def idfBuild(String buildDir, String defaults) {
    sh """
        set -e
        . "\$IDF_PATH/export.sh" > /dev/null
        rm -f ${buildDir}/sdkconfig

        idf.py -B ${buildDir} \\
            -D IDF_TARGET=esp32s3 \\
            -D SDKCONFIG=${buildDir}/sdkconfig \\
            -D 'SDKCONFIG_DEFAULTS=${defaults}' \\
            build
    """
}