# 김동건의 컴퓨터비전 포트폴리오

선문대학교 스마트정보통신공학과, 2027년 2월 졸업 예정, [English](README.md)

## 대표 프로젝트

| [Stereo Vision 기반 PCB 3D 검사](projects/stereo-inspection/README.md) | [YOLO 기반 PCB 부품 검출](projects/yolo-components/README.md) |
| :--- | :--- |
| [![좌우 카메라 영상과 깊이맵, 부품별 측정 결과](projects/stereo-inspection/assets/inspection-preview.jpg)](projects/stereo-inspection/README.md) | [![YOLO로 아두이노 기판의 부품 위치와 이름을 표시한 화면](projects/yolo-components/assets/detection-example.png)](projects/yolo-components/README.md) |
| 두 카메라로 Relay Shield 기판을 촬영하고 부품 높이를 복원해 들뜸과 기울기를 검사했습니다. | 기판 사진 73장을 직접 라벨링해 부품 9종을 검출하도록 YOLO를 학습시키고, MFC 카메라 화면에 검출 결과를 표시했습니다. |
| **보정 결과** 좌우 영상의 수직 정렬 오차가 0.9831에서 0.1172로 줄었습니다. | **검출 결과** 같은 촬영 세션에서 학습 58장과 평가 15장을 분리했으며, 평가 영상의 mAP50은 0.959였습니다. |
| [검사 시연](https://youtu.be/ZK0_FKGwFLk), [스테레오 매칭 코드](projects/stereo-inspection/src/StereoMatching.cpp), [지그 설계 파일](projects/stereo-inspection/hardware/) | [검출 시연](projects/yolo-components/assets/videos/component-detection.mp4), [MFC 검출 코드](projects/yolo-components/src/YoloDlg.cpp), [평가 코드](projects/yolo-components/evaluation/evaluate.py) |

## 주요 프로젝트

두 학기 동안 PCB 검사장비를 만들었습니다. 기구를 직접 설계하고 부품을 3D 프린터로 제작했으며, 장비 제어와 영상 검사부터 결과를 조회하는 웹페이지까지 구현했습니다.

- [Relay Shield 3D 검사장비](projects/stereo-inspection/README.md#my-role)에서는 스테레오 카메라와 LED의 위치와 각도를 조절할 기구를 제작하고 모터와 리니어 액추에이터를 연동했습니다. MFC에서 시리얼 명령으로 모터와 LED 밝기를 제어하고, 스테레오 영상으로 부품의 3D 형상과 기판 대비 높이를 복원했습니다. 검사 결과와 이미지는 Flask를 통해 MySQL에 저장하고, 웹페이지에서 조회하고 비교하거나 수정할 수 있도록 했습니다.
- [YOLO 기판 부품 검출](projects/yolo-components/README.md) — 부품 라벨링, Darknet 학습, OpenCV DNN 추론
- [OpenCM485 검사 및 분류 장비](projects/opencm-inspection/README.md#my-role)에서는 카메라와 조명을 고정할 지그 및 분류 기구를 제작했습니다. MFC와 아두이노 간 시리얼 통신으로 초음파 센서 값을 읽어 컨베이어를 정지시키고 분류통 모터를 구동했습니다. 촬영한 보드를 기준 영상에 정합해 스크래치를 검사하고 결과를 MySQL에 저장했습니다.
- [레이저 삼각측량 3D 스캐너](projects/laser-scanner/README.md) — 레이저 중심선 추출, 점군 복원과 높이 측정
- [CNN 특징 표현과 잡음 강건성](projects/cnn-analysis/README.md) — 같은 잡음 테스트셋에서 증강 전후 정확도 비교
- [TurtleBot3 자율주행](projects/turtlebot-navigation/README.md) — 지도 작성, 위치 추정과 목표점 주행

## 기타 프로젝트

[영상처리](projects/image-processing/README.md), [렌즈 왜곡 보정](projects/radial-distortion/README.md), [바코드 인식](projects/barcode/README.md), [금융 시계열](projects/financial-timeseries/README.md), [자전거 수요 분류](projects/bike-demand/README.md), [커피와 KBO 데이터 분석](projects/data-analysis-exercises/README.md)

[소스 공개 범위](docs/SOURCE_RELEASE_STATUS.md), [출처와 기여](docs/ATTRIBUTION.md), [재현 환경](docs/REPRODUCIBILITY.md)
