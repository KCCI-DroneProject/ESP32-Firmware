// ESP32-S3 펌웨어 CI
// ESP-IDF는 Jenkins 이미지에 설치되어 있습니다 (Pi5-JenkinsServer Dockerfile의 IDF_VERSION).
pipeline {
    agent any

    environment {
        SLACKBOT_URL = 'http://10.10.16.76:8080'   // Pi5 주소. 컨테이너 안이라 localhost는 안 된다.
        PROJECT = 'ESP32-Firmware'                 // /gem add로 추가한 이름
    }

    options {
        disableConcurrentBuilds()
        buildDiscarder(logRotator(numToKeepStr: '20'))
        timeout(time: 15, unit: 'MINUTES')
    }

    stages {
        stage('Build Debug') {
            steps {
                // Debug와 Release 출력을 모두 모아 경고를 기록한다. 여기서 한 번만 비운다.
                writeFile file: 'build.log', text: ''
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
        always {
            // ESP-IDF 자체(/opt/esp)의 경고는 우리가 고칠 수 없으니 뺀다.
            recordIssues tools: [gcc(pattern: 'build.log')], filters: [excludeFile('/opt/esp/.*')]
        }
        success {
            archiveArtifacts artifacts: ['build-debug', 'build-release'].collect { dir ->
                "${dir}/*.bin,${dir}/*.elf,${dir}/bootloader/bootloader.bin," +
                "${dir}/partition_table/partition-table.bin,${dir}/flasher_args.json"
            }.join(','), fingerprint: true
        }
        // cleanup은 success보다 나중에 실행되므로 산출물 보관 실패까지 반영된 결과를 알립니다.
        cleanup {
            // currentBuild는 Groovy 값이라 환경 변수로 넘깁니다.
            withEnv(["BUILD_STATUS=${currentBuild.currentResult}"]) {
                withCredentials([string(credentialsId: 'slackbot-notify-token', variable: 'NOTIFY_TOKEN')]) {
                    sh '''#!/bin/bash
                        message=""
                        if [ "$BUILD_STATUS" = FAILURE ] && [ -f build.log ]; then
                            # 오류 줄과 바로 아래 설명만 뽑는다. 없으면 로그 끝부분을 보낸다.
                            # 작업 폴더 경로를 지워야 봇이 저장소 기준 경로로 GitHub 링크를 건다.
                            errors=$(grep -E -A 3 'error:|CMake Error|undefined reference|multiple definition' build.log || tail -n 20 build.log)
                            errors=$(printf '%s' "${errors//"$WORKSPACE/"/}" | head -c 3500 | iconv -c -f UTF-8 -t UTF-8)
                            message=$(printf '```\\n%s\\n```' "$errors")
                        fi

                        jq -n --arg status "$BUILD_STATUS" --arg project "$PROJECT" --arg branch "${GIT_BRANCH#origin/}" \
                              --arg commit "$GIT_COMMIT" --arg repo "$GIT_URL" --arg last "${GIT_PREVIOUS_SUCCESSFUL_COMMIT:-}" \
                              --arg url "$BUILD_URL" --arg message "$message" \
                              '{type:"build", status:($status|ascii_downcase), project:$project, branch:$branch, commit:$commit, repo:$repo, last_success_commit:$last, url:$url, message:$message}' |
                        curl -fsS -m 10 -X POST "$SLACKBOT_URL/notify" \
                             -H "Authorization: Bearer $NOTIFY_TOKEN" \
                             -H "Content-Type: application/json" \
                             --data-binary @- || echo "Slack 알림 전송 실패 (빌드 결과에는 영향 없음)"

                        # 다음 빌드가 체크아웃에서 실패했을 때 이번 오류를 다시 보내지 않게 지운다.
                        rm -f build.log
                    '''
                }
            }
        }
    }
}

// 모드별로 빌드 폴더와 sdkconfig를 분리해 서로 섞이지 않게 합니다.
// 작업 폴더는 빌드 사이에 남으므로 sdkconfig를 지워 매번 SDKCONFIG_DEFAULTS로부터 새로 만듭니다.
// 출력은 build.log에 이어 붙입니다. 실패하면 다음 스테이지는 돌지 않으므로 Slack에 가는 오류는
// 실패한 빌드의 것뿐입니다.
def idfBuild(String buildDir, String defaults) {
    sh """#!/bin/bash
        # pipefail이 없으면 빌드가 실패해도 tee 때문에 성공으로 끝난다.
        set -eo pipefail
        . "\$IDF_PATH/export.sh" > /dev/null
        rm -f ${buildDir}/sdkconfig

        idf.py -B ${buildDir} \\
            -D IDF_TARGET=esp32s3 \\
            -D SDKCONFIG=${buildDir}/sdkconfig \\
            -D 'SDKCONFIG_DEFAULTS=${defaults}' \\
            build 2>&1 | tee -a build.log
    """
}