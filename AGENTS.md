# SLATRO 작업 지침

- 이 프로젝트에서 요청받은 작업만 진행한다. 다른 프로젝트는 사용자가 함께 요청한 경우에만 열람한다.
- 변경을 완료할 때마다 관련 검증을 실행하고 이번 작업의 변경 사항만 커밋한 뒤 GitHub의 `origin`에 푸시한다. 기본 브랜치는 `main`이다.
- 푸시한 브랜치의 원격 커밋과 로컬 커밋이 일치하는지 확인한다. 실패하면 로컬 커밋을 보존하고 원인을 알린다. 강제 푸시는 하지 않는다.
- 개인 저장 데이터, 비밀 정보, SDK, 빌드 결과물, 캐시와 자동 캡처는 커밋에서 제외한다.
- `Config/DefaultEngine.ini`를 커밋할 때는 스테이징된 파일에 Android 파일 서버의 `SecurityToken` 값이 없는지 확인한다. 새로 복제한 환경에서는 `git config --local filter.slatro-ue-config.clean "sed '/^SecurityToken=/d'"`로 이 저장소의 필터를 설정한다.
