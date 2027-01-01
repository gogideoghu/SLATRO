# SLATRO 그림 제작 및 적용 목록

## 1차 수정안의 원본과 재현 방법

- `design/ue-25d-v1`의 수정안은 `29fd7c3`에서 쓰던 심볼, 카드, 공용 그림의 PNG와 스프라이트 시트, 해당 UE 텍스처 및 배경·릴 재질을 사용한다. 같은 CSV에서 생성된 DT_Jokers의 IconBounds도 그 원본에 맞춘다. 이 브랜치에서는 체크인된 PNG가 기준이다. 새로 추가된 그림은 이전 후보와 호환되도록 보관한다. 아래의 전면 재제작 스크립트는 다른 그림을 출력하므로 이 버전의 빌드에는 실행하지 않는다.
- 드럼은 릴 전용 카메라로 그린다. 오른쪽 레버는 `SlatroCabinet.h`의 치수와 `SlatroCabinetBake.cpp`의 `BakeSlatroLever`가 정의한다. 에디터를 빌드한 뒤 `UnrealEditor-Cmd.exe <프로젝트 절대 경로>/SLATRO.uproject -run=SlatroBake -Lever3D -nullrhi -unattended`로 기존 M_Enamel을 사용해 받침·축·손잡이만 생성할 수 있다. `-Cabinet3D`는 이전 후보의 전체 외피용이다.
- `SlatroCheck`는 그림과 임포트 픽셀, 카트리지 146종의 알파 경계, 메시와 재질을 확인한다. `ScoreProof`와 `LeverProof`에서 레버 포커스, 동작 중 손잡이와 축의 정렬, 속도별 복귀를 검사한다.

## 이전 후보의 원본

[Emblems.mjs](../Scripts/Emblems.mjs)에 그림별 도형, 픽셀 팔레트, 음영과 출력 절차가 들어 있다. SLATRO용으로 직접 설계한 도안이며 외부 그림, 아이콘 팩, 글꼴 윤곽이나 게임 화면을 입력으로 사용하지 않는다. 추가 라이선스나 설치할 패키지가 없다. 기존 폰트와 효과음의 출처 및 사용 조건은 그대로 유지한다. [레몬 제작 기록](Source/Lemon.md)과 [초기 카트리지 제작 기록](Cartridges60.md)은 이전 버전 자료다.

짙은 남색 외곽선과 하단 그림자를 두고 왼쪽 위에서 빛을 받는 면을 밝게 그린다. 금속, 에나멜, 유리에 서로 다른 명암을 적용한다. 개별 도안은 64×64 그리드에 맞추고 투명 여백을 남긴다. 작은 화면에서 구분할 수 있도록 색과 함께 주 물체의 형태, 방향, 부품을 달리한다. 예를 들어 전력 축전기는 잔량 창이 있는 통으로, 방전 코어는 파열된 코어를 뚫고 나온 번개로 표현한다.

이 캐비닛의 프레임, 점수창, 기판, 광원과 버튼 표면은 [Cabinet.mjs](../Scripts/Cabinet.mjs)에 좌표와 재질로 정의했다. Art/Cabinet.png는 1920×1080의 투명 외장 레이어다. 화면에서 바깥 테두리와 현재 보이는 조립부만 잘라 사용한다. 동작하는 레버, 정산 숫자, 릴의 렌더 타깃과 입력 영역은 기존 시스템이 관리한다. 보드 장식에 사진을 사용하지 않았다.

## 적용 목록

|그림|수량|원본과 적용 위치|
|---|---:|---|
|카트리지|146|JokerSVG, DT_Jokers의 TextureName과 알파 경계. 베이·창고·상점·보상·툴팁·도감|
|릴 심볼|7|SymSVG, DT_Symbols. 3D 릴·슬롯 편집·WILD 선택·기계 제어|
|보스|21|BossSVG, DT_Blinds의 보스 행. 지도 예고와 전투|
|이벤트 시설|19|EventSVG, DT_EventStations의 TextureName. 기존 7곳과 확장 12곳|
|티켓|5|TicketSVG, DT_Tickets. 상점과 보유 티켓|
|칩과 로고|2|UISVG, 메뉴·상태 표시·연출|
|기어|8|PanelSVG, 칸 0–7. 동기화·역회전·가속·감속·클러치·복제·발전·공진|
|강화와 특수 슬롯|7|칸 8–14. 포일·멀트·유리·골드·폴리·홀로·WILD|
|경로|6|칸 15–20. 전투·엘리트·상점·작업장·이벤트·보스|
|바우처|3|칸 21–23. 고급 윤활유·황금 엔진·VIP 멤버십|
|등급|4|칸 24–27. 일반·고급·희귀·전설. 기존 등급색과 접점 수 유지|
|상태와 조작|8|칸 28–35. 전력·열·너지·창고·설정·도감·티켓 자리·레버|
|실행 아이콘|1|SLATRO.png와 Build/Windows/Application.ico. 16·24·32·48·64·128·256px|

도감과 툴팁은 각 키워드가 참조하는 그림을 재사용한다. 빈 연결점과 차단·해제·우회 상태는 그 위에 표시하는 글자와 프레임으로 구분한다. 장착 수, 정산 값, 선택 표시와 방향 화살표는 화면에서 그린다.

## 재현과 검사

1. 프로젝트 루트에서 Node.js 22.2 이상으로 `node Scripts/Emblems.mjs`를 실행한다. SVG와 PNG는 같은 픽셀 데이터의 출력물이다. 수정할 때는 스크립트의 도안을 편집한다. 카탈로그의 ID, 채워진 면적, 투명 여백, 중복과 유사 도안을 검사한다.
2. 같은 위치에서 `node Scripts/Cabinet.mjs`로 외장 레이어를 만든다. 개별 그림 200개는 Art/Textures에 512×512 RGBA로 내보낸다. PanelAtlas.png는 왼쪽 위에서 행 순서로 36칸을 채운다. SpriteAtlas.png는 기존 36개 참조용 배열을 보존한다. 둘 다 1536×1536이며 한 칸은 256×256이다.
3. 에디터에서 같은 파일을 편집 중이지 않은지 확인한 뒤 `Scripts\Build.cmd artwork`를 실행한다. SlatroBake의 `-Artwork` 옵션으로 개별 그림과 두 아틀라스, 외장을 Content/SLATRO/Textures에 가져오고 DT_Jokers와 DT_EventStations를 갱신한다. 릴은 최근접 필터, 나머지는 선형 필터를 쓰며 UI 압축과 알파를 유지한다.
4. Face.hlsl이나 Felt.hlsl을 수정했다면 `Scripts\Build.cmd ui`로 SlatroBake의 `-OnlyMaterials` 옵션을 실행한다. 릴 표면과 일반·보스·무한 배경을 다시 만든다. 배경의 조명은 기존 모션 설정을 따른다.
5. `Scripts\Build.cmd check`는 SlatroCheck에서 크기, 카탈로그와 불러온 원본 픽셀을 검사한다. `Scripts\Build.cmd package`로 Windows Shipping을 만들고 실제 해상도에서 레버, 티켓, 작은 칸, 강화 표식, 회로와 숫자의 가독성을 점검한다.
